#include "ui/SettingsWindow.h"

#include "common/Utf8.h"
#include "common/Win32Helpers.h"
#include "dsp/DspPresets.h"

#include <CommCtrl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ts3ve {

namespace {

constexpr const wchar_t* kWindowClassName = L"TS3VoiceEnhancerStudioWindow";
constexpr UINT_PTR kMeterTimerId = 101;
constexpr UINT kMeterIntervalMs = 50; // 20 Hz relaxed atomic meter polling
constexpr UINT kIdUserList = 1005;

constexpr int kWinLogicalW = 900;
constexpr int kWinLogicalH = 622;

// Dark studio palette harmonized with TeamSpeak 3's modern charcoal theme.
constexpr COLORREF kBgWindow     = RGB(25, 28, 34);     // #191C22
constexpr COLORREF kBgCard       = RGB(34, 38, 47);     // #22262F
constexpr COLORREF kBgSubCard    = RGB(28, 32, 39);     // #1C2027
constexpr COLORREF kBgControl    = RGB(44, 49, 61);     // #2C313D
constexpr COLORREF kBgHover      = RGB(54, 61, 76);     // #363D4C
constexpr COLORREF kBgSelected   = RGB(36, 56, 94);     // #24385E
constexpr COLORREF kBgMeterTrack = RGB(22, 25, 31);     // #16191F

constexpr COLORREF kBorderSubtle = RGB(52, 58, 72);     // #343A48
constexpr COLORREF kBorderActive = RGB(79, 140, 255);   // #4F8CFF

constexpr COLORREF kTextPrimary  = RGB(238, 242, 247);  // #EEF2F7
constexpr COLORREF kTextSecond   = RGB(154, 166, 184);  // #9AA6B8
constexpr COLORREF kTextMuted    = RGB(108, 119, 136);  // #6C7788

constexpr COLORREF kAccentBlue   = RGB(79, 140, 255);   // #4F8CFF
constexpr COLORREF kAccentBlueHi = RGB(106, 159, 255);  // #6A9FFF

constexpr COLORREF kGreen        = RGB(34, 197, 94);    // #22C55E
constexpr COLORREF kGreenBg      = RGB(19, 48, 36);     // #133024
constexpr COLORREF kCyan         = RGB(56, 189, 248);   // #38BDF8
constexpr COLORREF kCyanBg       = RGB(19, 43, 59);     // #132B3B
constexpr COLORREF kAmber        = RGB(245, 158, 11);   // #F59E0B
constexpr COLORREF kAmberBg      = RGB(56, 41, 18);     // #382912
constexpr COLORREF kSlate        = RGB(123, 135, 152);  // #7B8798
constexpr COLORREF kSlateBg      = RGB(41, 46, 56);     // #292E38

constexpr COLORREF kMeterIn      = RGB(79, 140, 255);
constexpr COLORREF kMeterOut     = RGB(34, 197, 94);
constexpr COLORREF kMeterNr      = RGB(6, 182, 212);
constexpr COLORREF kMeterGr      = RGB(245, 158, 11);

constexpr const wchar_t* kPresetShortNames[6] = {
    L"Natural",
    L"Clarity",
    L"Anti-Boom",
    L"Whisper",
    L"Studio",
    L"Broadcast",
};

constexpr const wchar_t* kStageNames[8] = {
    L"HPF",
    L"Denoise",
    L"Gate",
    L"LPF",
    L"De-Esser",
    L"Auto-Lvl",
    L"Comp",
    L"Limiter",
};

inline std::uint32_t ToBgrx(COLORREF c) noexcept {
    return 0xFF000000u
        | (static_cast<std::uint32_t>(GetRValue(c)) << 16)
        | (static_cast<std::uint32_t>(GetGValue(c)) << 8)
        | static_cast<std::uint32_t>(GetBValue(c));
}

inline std::uint32_t BlendPixel(std::uint32_t dst, COLORREF src, float a) noexcept {
    const float alpha = std::clamp(a, 0.0f, 1.0f);
    const float inv = 1.0f - alpha;
    const float dr = static_cast<float>((dst >> 16) & 0xFFu);
    const float dg = static_cast<float>((dst >> 8) & 0xFFu);
    const float db = static_cast<float>(dst & 0xFFu);

    const auto r = static_cast<std::uint32_t>(std::lround(dr * inv + static_cast<float>(GetRValue(src)) * alpha));
    const auto g = static_cast<std::uint32_t>(std::lround(dg * inv + static_cast<float>(GetGValue(src)) * alpha));
    const auto b = static_cast<std::uint32_t>(std::lround(db * inv + static_cast<float>(GetBValue(src)) * alpha));
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

inline float SdRoundBox(float px, float py, float halfW, float halfH, float r) noexcept {
    const float qx = std::abs(px) - halfW + r;
    const float qy = std::abs(py) - halfH + r;
    const float outX = std::max(qx, 0.0f);
    const float outY = std::max(qy, 0.0f);
    return std::sqrt(outX * outX + outY * outY) + std::min(std::max(qx, qy), 0.0f) - r;
}

float DbToMeterRatio(float db) noexcept {
    constexpr float kFloor = -60.0f;
    return std::clamp((db - kFloor) / (0.0f - kFloor), 0.0f, 1.0f);
}

std::wstring FormatFrames(std::uint64_t frames) {
    wchar_t buf[64];
    if (frames >= 1000000ull) {
        std::swprintf(buf, 64, L"%.2fM frames", static_cast<double>(frames) / 1000000.0);
    } else if (frames >= 1000ull) {
        std::swprintf(buf, 64, L"%.1fK frames", static_cast<double>(frames) / 1000.0);
    } else {
        std::swprintf(buf, 64, L"%llu frames", static_cast<unsigned long long>(frames));
    }
    return buf;
}

std::wstring FormatAge(std::uint64_t nowTickMs, std::uint64_t lastTickMs) {
    if (lastTickMs == 0 || nowTickMs < lastTickMs) {
        return L"never";
    }
    const std::uint64_t diff = nowTickMs - lastTickMs;
    wchar_t buf[48];
    if (diff < 1000ull) {
        std::swprintf(buf, 48, L"%llu ms ago", static_cast<unsigned long long>(diff));
    } else if (diff < 60000ull) {
        std::swprintf(buf, 48, L"%.1f s ago", static_cast<double>(diff) / 1000.0);
    } else {
        std::swprintf(buf, 48, L"%llu min ago", static_cast<unsigned long long>(diff / 60000ull));
    }
    return buf;
}

bool PtInRectSimple(const RECT& rc, POINT pt) noexcept {
    return pt.x >= rc.left && pt.x < rc.right && pt.y >= rc.top && pt.y < rc.bottom;
}

} // namespace

SettingsWindow::SettingsWindow(ClientRegistry& registry)
    : registry_(registry) {
    // 3 approachable macro controls for Simple View (default).
    simpleSliders_ = {
        { static_cast<HitId>(static_cast<int>(HitId::SimpleSliderFirst) + 0),
          L"Noise Reduction", L"Suppresses steady fan, AC, hum & mic hiss",
          0.0f, 100.0f, 1.0f, 0, L"%", false, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::SimpleSliderFirst) + 1),
          L"Voice Clarity", L"Lifts speech presence & intelligibility (3.2 kHz)",
          -4.0f, 8.0f, 0.1f, 1, L"dB", true, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::SimpleSliderFirst) + 2),
          L"Target Loudness", L"Balances quiet whispers and loud speakers",
          -30.0f, -10.0f, 0.5f, 1, L"dBFS", false, false, false },
    };

    // 14 studio DSP sliders for Advanced View (2 balanced columns of 7).
    advSliders_ = {
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 0),
          L"Input Trim",   L"", -12.0f, 12.0f, 0.1f, 1, L"dB", true, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 1),
          L"High-Pass",    L"", 40.0f, 180.0f, 1.0f, 0, L"Hz", false, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 2),
          L"Warmth 130Hz", L"", -4.0f, 6.0f, 0.1f, 1, L"dB", true, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 3),
          L"De-Mud 280Hz", L"", -8.0f, 4.0f, 0.1f, 1, L"dB", true, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 4),
          L"Clarity 3.2k", L"", -4.0f, 8.0f, 0.1f, 1, L"dB", true, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 5),
          L"Low-Pass",     L"", 4000.0f, 18000.0f, 100.0f, 1, L"kHz", false, true, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 6),
          L"Denoise",      L"", 0.0f, 100.0f, 1.0f, 0, L"%", false, false, false },

        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 7),
          L"Gate Thresh",  L"", -70.0f, -25.0f, 1.0f, 0, L"dBFS", false, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 8),
          L"Gate Depth",   L"", -36.0f, 0.0f, 1.0f, 0, L"dB", false, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 9),
          L"De-Ess Thr",   L"", -45.0f, -10.0f, 1.0f, 0, L"dBFS", false, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 10),
          L"Target RMS",   L"", -30.0f, -10.0f, 0.5f, 1, L"dBFS", false, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 11),
          L"Comp Thresh",  L"", -40.0f, -4.0f, 1.0f, 0, L"dBFS", false, false, false },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 12),
          L"Comp Ratio",   L"", 1.0f, 10.0f, 0.1f, 1, L":1", false, false, true },
        { static_cast<HitId>(static_cast<int>(HitId::AdvSliderFirst) + 13),
          L"Limiter Ceil", L"", -6.0f, -0.3f, 0.1f, 1, L"dBFS", false, false, false },
    };
}

SettingsWindow::~SettingsWindow() {
    Destroy();
}

void SettingsWindow::SetThreadCallbacks(std::function<std::string()> takeFocusUidCb,
                                        std::function<void()> onRefreshDispatchedCb) {
    takeFocusUidCb_ = std::move(takeFocusUidCb);
    onRefreshDispatchedCb_ = std::move(onRefreshDispatchedCb);
}

bool SettingsWindow::Create(HINSTANCE instance) {
    if (hwnd_) {
        return true;
    }
    instance_ = instance;

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    listBgBrush_ = CreateSolidBrush(kBgCard);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &SettingsWindow::WindowProc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;
    wc.hbrBackground = nullptr; // All painting handled via double-buffered DIB
    if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
        classRegistered_ = true;
    }

    const unsigned int initialDpi = win32::GetDpiForWindowSafe(nullptr);
    dpi_ = initialDpi;

    constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT wr{ 0, 0, S(kWinLogicalW), S(kWinLogicalH) };
    AdjustWindowRect(&wr, kStyle, FALSE);
    const int winW = wr.right - wr.left;
    const int winH = wr.bottom - wr.top;

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int posX = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    const int posY = workArea.top + ((workArea.bottom - workArea.top) - winH) / 2;

    hwnd_ = CreateWindowExW(
        0,
        kWindowClassName,
        L"TS3 Voice Enhancer",
        kStyle,
        posX, posY, winW, winH,
        nullptr, nullptr, instance_, this);

    if (!hwnd_) {
        Destroy();
        return false;
    }

    dpi_ = win32::GetDpiForWindowSafe(hwnd_);
    if (dpi_ != initialDpi) {
        RECT adjusted{ 0, 0, S(kWinLogicalW), S(kWinLogicalH) };
        AdjustWindowRect(&adjusted, kStyle, FALSE);
        SetWindowPos(hwnd_, nullptr, 0, 0,
                     adjusted.right - adjusted.left,
                     adjusted.bottom - adjusted.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    ApplyDarkTitleBar();
    CreateFonts();

    userListHwnd_ = CreateWindowExW(
        0,
        L"LISTBOX",
        nullptr,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        S(24), S(132), S(242), S(380),
        hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdUserList)),
        instance_,
        nullptr);
    if (userListHwnd_) {
        SendMessageW(userListHwnd_, LB_SETITEMHEIGHT, 0, S(54));
        if (fontBody_) {
            SendMessageW(userListHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
        }
    }
    LayoutUserList();

    RefreshFromRegistry();
    SwitchMode(ViewMode::IncomingUsers);
    return true;
}

void SettingsWindow::Destroy() {
    if (hwnd_) {
        HWND toDestroy = hwnd_;
        hwnd_ = nullptr;
        KillTimer(toDestroy, kMeterTimerId);
        DestroyWindow(toDestroy);
    }
    userListHwnd_ = nullptr;
    ReleaseBackBuffer();
    if (classRegistered_ && instance_) {
        UnregisterClassW(kWindowClassName, instance_);
        classRegistered_ = false;
    }
    DestroyFonts();
    if (listBgBrush_) {
        DeleteObject(listBgBrush_);
        listBgBrush_ = nullptr;
    }
}

void SettingsWindow::ApplyDarkTitleBar() {
    if (!hwnd_) {
        return;
    }
    // Dynamic lookup avoids adding a static dwmapi.dll import dependency.
    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) {
        return;
    }
    auto fn = reinterpret_cast<DwmSetWindowAttributeFn>(
        GetProcAddress(dwm, "DwmSetWindowAttribute"));
    if (fn) {
        const BOOL dark = TRUE;
        constexpr DWORD kAttrDarkMode = 20;
        constexpr DWORD kAttrDarkModeLegacy = 19;
        constexpr DWORD kAttrCaptionColor = 35;
        if (FAILED(fn(hwnd_, kAttrDarkMode, &dark, sizeof(dark)))) {
            fn(hwnd_, kAttrDarkModeLegacy, &dark, sizeof(dark));
        }
        const COLORREF captionColor = kBgWindow;
        fn(hwnd_, kAttrCaptionColor, &captionColor, sizeof(captionColor));
    }
    FreeLibrary(dwm);
}

void SettingsWindow::CreateFonts() {
    DestroyFonts();
    auto makeFont = [&](int ptHeight, int weight) -> HFONT {
        LOGFONTW lf{};
        lf.lfHeight = -MulDiv(ptHeight, static_cast<int>(dpi_), 72);
        lf.lfWeight = weight;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcscpy_s(lf.lfFaceName, L"Segoe UI");
        return CreateFontIndirectW(&lf);
    };
    fontTitle_   = makeFont(13, FW_SEMIBOLD);
    fontHeading_ = makeFont(10, FW_SEMIBOLD);
    fontBody_    = makeFont(9,  FW_NORMAL);
    fontBold_    = makeFont(9,  FW_SEMIBOLD);
    fontSmall_   = makeFont(8,  FW_NORMAL);
    fontTiny_    = makeFont(7,  FW_SEMIBOLD);
}

void SettingsWindow::DestroyFonts() {
    auto del = [](HFONT& f) {
        if (f) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    del(fontTitle_);
    del(fontHeading_);
    del(fontBody_);
    del(fontBold_);
    del(fontSmall_);
    del(fontTiny_);
}

void SettingsWindow::LayoutUserList() {
    if (!userListHwnd_) {
        return;
    }
    SetWindowPos(userListHwnd_, nullptr,
                 S(24), S(142), S(242), S(370),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(userListHwnd_, LB_SETITEMHEIGHT, 0, S(52));
}

void SettingsWindow::EnsureBackBuffer(int w, int h) {
    if (w <= 0 || h <= 0) {
        return;
    }
    if (memDc_ && dibBmp_ && dibPixels_ && dibW_ == w && dibH_ == h) {
        return;
    }
    ReleaseBackBuffer();

    HDC screenDc = GetDC(hwnd_);
    memDc_ = CreateCompatibleDC(screenDc);
    ReleaseDC(hwnd_, screenDc);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // Top-down so row 0 matches y=0
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    dibBmp_ = CreateDIBSection(memDc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dibBmp_ && bits) {
        oldDibBmp_ = SelectObject(memDc_, dibBmp_);
        dibPixels_ = static_cast<std::uint32_t*>(bits);
        dibW_ = w;
        dibH_ = h;
    }
}

void SettingsWindow::ReleaseBackBuffer() {
    if (memDc_ && oldDibBmp_) {
        SelectObject(memDc_, oldDibBmp_);
        oldDibBmp_ = nullptr;
    }
    if (dibBmp_) {
        DeleteObject(dibBmp_);
        dibBmp_ = nullptr;
    }
    if (memDc_) {
        DeleteDC(memDc_);
        memDc_ = nullptr;
    }
    dibPixels_ = nullptr;
    dibW_ = 0;
    dibH_ = 0;
}

void SettingsWindow::SwitchMode(ViewMode mode) {
    mode_ = mode;
    const bool incoming = (mode == ViewMode::IncomingUsers);
    if (userListHwnd_) {
        ShowWindow(userListHwnd_, incoming ? SW_SHOW : SW_HIDE);
    }
    LoadInspectorFromSelection();
    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::ShowAndFocus(const std::string& focusUid) {
    if (!hwnd_) {
        return;
    }
    RefreshFromRegistry();
    if (!focusUid.empty()) {
        SwitchMode(ViewMode::IncomingUsers);
        PopulateUserList(focusUid);
        LoadInspectorFromSelection();
    }
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd_);
    SetTimer(hwnd_, kMeterTimerId, kMeterIntervalMs, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::RefreshFromRegistry() {
    if (!hwnd_) {
        return;
    }
    std::string keepUid;
    if (selectedRow_ > 0 && static_cast<std::size_t>(selectedRow_) < rows_.size()) {
        keepUid = rows_[static_cast<std::size_t>(selectedRow_)].uid;
    }
    snapshot_ = registry_.GetSnapshot();
    PopulateUserList(keepUid);
    LoadInspectorFromSelection();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::PopulateUserList(const std::string& preferredUid) {
    rows_.clear();

    ListRow globalRow;
    globalRow.isGlobal = true;
    globalRow.nickname = "Global Defaults";
    globalRow.preset = snapshot_.defaultParams.preset;
    globalRow.enabled = snapshot_.defaultParams.enabled;
    globalRow.bypass = snapshot_.defaultParams.bypass;
    rows_.push_back(std::move(globalRow));

    for (const auto& c : snapshot_.clients) {
        ListRow r;
        r.isGlobal = false;
        r.uid = c.uid;
        r.nickname = c.nickname;
        r.hasSavedProfile = c.hasSavedProfile;
        r.slotIndex = c.slotIndex;
        r.preset = c.activeParams.preset;
        r.enabled = c.activeParams.enabled;
        r.bypass = c.activeParams.bypass;
        r.meters = c.meters;
        rows_.push_back(std::move(r));
    }

    if (!userListHwnd_) {
        return;
    }
    SendMessageW(userListHwnd_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(userListHwnd_, LB_RESETCONTENT, 0, 0);
    int newSel = 0;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const auto wname = utf8::ToWide(rows_[i].nickname);
        SendMessageW(userListHwnd_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wname.c_str()));
        if (!preferredUid.empty() && !rows_[i].isGlobal && rows_[i].uid == preferredUid) {
            newSel = static_cast<int>(i);
        }
    }
    selectedRow_ = newSel;
    SendMessageW(userListHwnd_, LB_SETCURSEL, selectedRow_, 0);
    SendMessageW(userListHwnd_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(userListHwnd_, nullptr, TRUE);
}

void SettingsWindow::LoadInspectorFromSelection() {
    if (mode_ == ViewMode::MyMicrophone) {
        editingParams_ = snapshot_.outgoingParams;
        selectedMeters_ = snapshot_.outgoingMeters;
        return;
    }

    if (rows_.empty()) {
        selectedRow_ = 0;
        editingParams_ = snapshot_.defaultParams;
        selectedMeters_ = dsp::MeterSnapshot{};
        return;
    }
    if (selectedRow_ < 0 || static_cast<std::size_t>(selectedRow_) >= rows_.size()) {
        selectedRow_ = 0;
    }

    const auto& row = rows_[static_cast<std::size_t>(selectedRow_)];
    if (row.isGlobal) {
        editingParams_ = snapshot_.defaultParams;
        selectedMeters_ = dsp::MeterSnapshot{};
    } else {
        editingParams_ = snapshot_.defaultParams;
        selectedMeters_ = row.meters;
        for (const auto& cv : snapshot_.clients) {
            if (cv.uid == row.uid) {
                editingParams_ = cv.activeParams;
                selectedMeters_ = cv.meters;
                break;
            }
        }
    }
}

void SettingsWindow::ApplyCurrentParams(bool persist, bool forceCustomPreset) {
    if (forceCustomPreset) {
        editingParams_.preset = dsp::PresetId::Custom;
    }
    dsp::ClampEnhancerParams(editingParams_);

    if (mode_ == ViewMode::MyMicrophone) {
        snapshot_.outgoingParams = editingParams_;
        registry_.UpdateOutgoingParams(editingParams_, persist, false);
    } else if (selectedRow_ >= 0 && static_cast<std::size_t>(selectedRow_) < rows_.size()) {
        auto& row = rows_[static_cast<std::size_t>(selectedRow_)];
        row.preset = editingParams_.preset;
        row.enabled = editingParams_.enabled;
        row.bypass = editingParams_.bypass;

        if (row.isGlobal) {
            snapshot_.defaultParams = editingParams_;
            for (auto& other : rows_) {
                if (!other.isGlobal && !other.hasSavedProfile) {
                    other.preset = editingParams_.preset;
                    other.enabled = editingParams_.enabled;
                    other.bypass = editingParams_.bypass;
                }
            }
            registry_.UpdateDefaultParams(editingParams_, persist, false);
        } else {
            row.hasSavedProfile = true;
            registry_.UpdateUserProfile(row.uid, row.nickname, editingParams_, persist, false);
        }
        if (userListHwnd_) {
            InvalidateRect(userListHwnd_, nullptr, FALSE);
        }
    }

    hasUnsaved_ = !persist;
    UpdateStatusText(persist ? L"Saved automatically to settings.json." : L"Live preview — release to save.");
    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::ApplyPreset(dsp::PresetId preset) {
    if (preset == dsp::PresetId::Custom) {
        return;
    }
    const bool prevEnabled = editingParams_.enabled;
    const bool prevBypass = editingParams_.bypass;
    editingParams_ = dsp::GetPresetParams(preset);
    editingParams_.enabled = prevEnabled;
    editingParams_.bypass = prevBypass;
    ApplyCurrentParams(true, false);

    wchar_t msg[96];
    std::swprintf(msg, 96, L"Preset applied: %s (saved).",
                  utf8::ToWide(dsp::PresetDisplayName(preset)).c_str());
    UpdateStatusText(msg);
}

void SettingsWindow::UpdateStatusText(const wchar_t* text) {
    statusText_ = text ? text : L"";
}

void SettingsWindow::HandleMeterTimer() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) {
        return;
    }
    const std::uint64_t nowTick = win32::GetMonotonicTickMs();
    pulsePhaseTickMs_ = nowTick;

    if (mode_ == ViewMode::MyMicrophone) {
        snapshot_.outgoingMeters = registry_.GetOutgoingMeters();
        selectedMeters_ = snapshot_.outgoingMeters;
        const bool calibrating = registry_.IsOutgoingCalibrating();
        if (wasCalibrating_ && !calibrating) {
            if (selectedMeters_.noiseFloorDb > -89.0f) {
                wchar_t msg[96];
                std::swprintf(msg, 96, L"Calibration complete — room noise floor learned: %.1f dBFS.",
                              selectedMeters_.noiseFloorDb);
                UpdateStatusText(msg);
            } else {
                UpdateStatusText(L"Calibration finished — speak or run 'Begin Test' in Capture.");
            }
        }
        wasCalibrating_ = calibrating;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    std::vector<int> slots;
    slots.reserve(rows_.size());
    for (const auto& r : rows_) {
        if (!r.isGlobal && r.slotIndex >= 0) {
            slots.push_back(r.slotIndex);
        }
    }
    if (!slots.empty()) {
        const auto updates = registry_.GetSlotMeters(slots);
        for (const auto& [slotIdx, meters] : updates) {
            for (std::size_t i = 0; i < rows_.size(); ++i) {
                if (rows_[i].slotIndex == slotIdx) {
                    rows_[i].meters = meters;
                    if (static_cast<int>(i) == selectedRow_) {
                        selectedMeters_ = meters;
                    }
                    break;
                }
            }
        }
        if (userListHwnd_) {
            InvalidateRect(userListHwnd_, nullptr, FALSE);
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

SettingsWindow::LiveStatus SettingsWindow::ComputeLiveStatus(std::uint64_t nowTickMs) const {
    LiveStatus ls;

    if (mode_ == ViewMode::MyMicrophone) {
        const auto& m = snapshot_.outgoingMeters;
        const bool hasRecentCb = (m.lastCallbackTickMs != 0 && nowTickMs >= m.lastCallbackTickMs
                                  && (nowTickMs - m.lastCallbackTickMs) <= 600ull);
        const bool isSpeaking = (m.lastActiveTickMs != 0 && nowTickMs >= m.lastActiveTickMs
                                 && (nowTickMs - m.lastActiveTickMs) <= 500ull);

        if (!editingParams_.enabled) {
            ls.state = LiveStatus::State::Off;
            ls.badge = L"OFF";
            ls.headline = L"Microphone enhancer is turned off";
            ls.detail = L"Toggle ON to start enhancing your voice  •  Original mic untouched";
        } else if (editingParams_.bypass) {
            ls.state = LiveStatus::State::Bypassed;
            ls.badge = L"BYPASSED";
            ls.headline = L"A/B Bypass ON — sending original audio";
            ls.detail = L"Click 'A/B: Bypassed' to switch back to enhanced studio voice";
        } else if (registry_.IsOutgoingCalibrating()) {
            ls.state = LiveStatus::State::Standby;
            ls.badge = L"LEARNING";
            ls.headline = L"Measuring your room noise floor...";
            ls.detail = L"Stay quiet for 2 seconds  •  Make sure mic is active (or Begin Test)";
        } else if (hasRecentCb && isSpeaking) {
            ls.state = LiveStatus::State::Active;
            ls.badge = L"ACTIVE";
            ls.headline = L"Enhancing your mic live";
            ls.detail = L"Last audio: " + FormatAge(nowTickMs, m.lastCallbackTickMs)
                      + L"  •  " + FormatFrames(m.processedFrames);
        } else if (hasRecentCb) {
            ls.state = LiveStatus::State::Standby;
            ls.badge = L"LISTENING";
            ls.headline = L"Mic hook live — waiting for voice";
            ls.detail = L"Stream connected (" + FormatAge(nowTickMs, m.lastCallbackTickMs)
                      + L")  •  " + FormatFrames(m.processedFrames);
        } else {
            ls.state = LiveStatus::State::Standby;
            ls.badge = L"READY";
            ls.headline = L"Ready — waiting for mic audio";
            if (m.processedFrames == 0) {
                ls.detail = L"Speak in a channel or click 'Begin Test' in Options -> Capture";
            } else {
                ls.detail = L"Last audio: " + FormatAge(nowTickMs, m.lastCallbackTickMs)
                          + L"  •  " + FormatFrames(m.processedFrames);
            }
        }
        return ls;
    }

    // Incoming Users mode
    if (!snapshot_.globalEnabled) {
        ls.state = LiveStatus::State::Off;
        ls.badge = L"PAUSED";
        ls.headline = L"Incoming enhancement is paused globally";
        ls.detail = L"Toggle 'Global' in the Channel Users panel to resume processing";
        return ls;
    }
    if (snapshot_.globalBypass) {
        ls.state = LiveStatus::State::Bypassed;
        ls.badge = L"GLOBAL A/B";
        ls.headline = L"Global bypass ON — hearing original voices";
        ls.detail = L"Turn off Global A/B Bypass from the Plugins menu to re-enable";
        return ls;
    }

    const bool isGlobalRow = (selectedRow_ <= 0 || static_cast<std::size_t>(selectedRow_) >= rows_.size());
    if (isGlobalRow) {
        std::size_t activeSpeakers = 0;
        std::size_t remoteCount = 0;
        std::uint64_t totalFrames = 0;
        std::uint64_t newestCb = 0;
        for (const auto& r : rows_) {
            if (r.isGlobal) {
                continue;
            }
            ++remoteCount;
            totalFrames += r.meters.processedFrames;
            if (r.meters.lastCallbackTickMs > newestCb) {
                newestCb = r.meters.lastCallbackTickMs;
            }
            if (r.meters.lastCallbackTickMs != 0 && nowTickMs >= r.meters.lastCallbackTickMs
                && (nowTickMs - r.meters.lastCallbackTickMs) <= 600ull) {
                ++activeSpeakers;
            }
        }
        if (!editingParams_.enabled) {
            ls.state = LiveStatus::State::Off;
            ls.badge = L"OFF";
            ls.headline = L"Global Defaults profile is disabled";
            ls.detail = L"Users without a custom profile hear original audio";
        } else if (editingParams_.bypass) {
            ls.state = LiveStatus::State::Bypassed;
            ls.badge = L"BYPASSED";
            ls.headline = L"Global Defaults bypassed (original audio)";
            ls.detail = L"Click 'A/B: Bypassed' to re-enable incoming enhancement";
        } else if (activeSpeakers > 0) {
            wchar_t head[96];
            std::swprintf(head, 96, L"Enhancing %zu active speaker%s right now",
                          activeSpeakers, activeSpeakers == 1 ? L"" : L"s");
            ls.state = LiveStatus::State::Active;
            ls.badge = L"ACTIVE";
            ls.headline = head;
            ls.detail = L"Last audio: " + FormatAge(nowTickMs, newestCb)
                      + L"  •  " + FormatFrames(totalFrames);
        } else if (remoteCount > 0) {
            wchar_t head[96];
            std::swprintf(head, 96, L"Ready — monitoring %zu user%s in channel",
                          remoteCount, remoteCount == 1 ? L"" : L"s");
            ls.state = LiveStatus::State::Standby;
            ls.badge = L"READY";
            ls.headline = head;
            ls.detail = (totalFrames > 0)
                ? (L"Last audio: " + FormatAge(nowTickMs, newestCb) + L"  •  " + FormatFrames(totalFrames))
                : L"Waiting for someone in your channel to speak";
        } else {
            ls.state = LiveStatus::State::Off;
            ls.badge = L"IDLE";
            ls.headline = L"No remote users in current channel";
            ls.detail = L"Join a TeamSpeak channel with other users to process voices";
        }
        return ls;
    }

    // Specific remote user selected
    const auto& row = rows_[static_cast<std::size_t>(selectedRow_)];
    const std::wstring name = utf8::TruncateWide(utf8::ToWide(row.nickname), 22);
    const auto& m = row.meters;
    const bool hasRecentCb = (m.lastCallbackTickMs != 0 && nowTickMs >= m.lastCallbackTickMs
                              && (nowTickMs - m.lastCallbackTickMs) <= 600ull);

    if (!editingParams_.enabled) {
        ls.state = LiveStatus::State::Off;
        ls.badge = L"OFF";
        ls.headline = name + L" — enhancer turned off";
        ls.detail = L"Original unprocessed voice passes through";
    } else if (editingParams_.bypass) {
        ls.state = LiveStatus::State::Bypassed;
        ls.badge = L"BYPASSED";
        ls.headline = name + L" — A/B Bypass ON";
        ls.detail = L"Click 'A/B: Bypassed' to hear the enhanced voice";
    } else if (hasRecentCb) {
        ls.state = LiveStatus::State::Active;
        ls.badge = L"ACTIVE";
        ls.headline = L"Enhancing " + name + L" right now";
        ls.detail = L"Last audio: " + FormatAge(nowTickMs, m.lastCallbackTickMs)
                  + L"  •  " + FormatFrames(m.processedFrames);
    } else {
        ls.state = LiveStatus::State::Standby;
        ls.badge = L"WAITING";
        ls.headline = L"Listening for " + name + L" to speak";
        ls.detail = (m.processedFrames > 0)
            ? (L"Last audio: " + FormatAge(nowTickMs, m.lastCallbackTickMs) + L"  •  " + FormatFrames(m.processedFrames))
            : (row.hasSavedProfile ? L"Custom saved profile attached" : L"Inheriting Global Defaults");
    }
    return ls;
}

float SettingsWindow::GetSliderValue(HitId id) const noexcept {
    const int code = static_cast<int>(id);
    if (code >= static_cast<int>(HitId::SimpleSliderFirst)
        && code < static_cast<int>(HitId::SimpleSliderFirst) + 3) {
        switch (code - static_cast<int>(HitId::SimpleSliderFirst)) {
            case 0: return editingParams_.denoiseStrength * 100.0f;
            case 1: return editingParams_.clarityGainDb;
            case 2: return editingParams_.targetRmsDbfs;
            default: return 0.0f;
        }
    }
    switch (code - static_cast<int>(HitId::AdvSliderFirst)) {
        case 0:  return editingParams_.inputGainDb;
        case 1:  return editingParams_.highPassHz;
        case 2:  return editingParams_.warmthGainDb;
        case 3:  return editingParams_.deMudGainDb;
        case 4:  return editingParams_.clarityGainDb;
        case 5:  return editingParams_.lowPassHz;
        case 6:  return editingParams_.denoiseStrength * 100.0f;
        case 7:  return editingParams_.gateThresholdDbfs;
        case 8:  return editingParams_.gateReductionDb;
        case 9:  return editingParams_.deEsserThresholdDbfs;
        case 10: return editingParams_.targetRmsDbfs;
        case 11: return editingParams_.compThresholdDbfs;
        case 12: return editingParams_.compRatio;
        case 13: return editingParams_.limiterCeilingDbfs;
        default: return 0.0f;
    }
}

void SettingsWindow::SetSliderValue(HitId id, float value) noexcept {
    const int code = static_cast<int>(id);
    if (code >= static_cast<int>(HitId::SimpleSliderFirst)
        && code < static_cast<int>(HitId::SimpleSliderFirst) + 3) {
        switch (code - static_cast<int>(HitId::SimpleSliderFirst)) {
            case 0:
                editingParams_.denoiseStrength = value * 0.01f;
                editingParams_.denoiseEnabled = (value > 0.5f);
                break;
            case 1: editingParams_.clarityGainDb = value; break;
            case 2: editingParams_.targetRmsDbfs = value; break;
            default: break;
        }
        return;
    }
    switch (code - static_cast<int>(HitId::AdvSliderFirst)) {
        case 0:  editingParams_.inputGainDb = value; break;
        case 1:  editingParams_.highPassHz = value; break;
        case 2:  editingParams_.warmthGainDb = value; break;
        case 3:  editingParams_.deMudGainDb = value; break;
        case 4:  editingParams_.clarityGainDb = value; break;
        case 5:  editingParams_.lowPassHz = value; break;
        case 6:  editingParams_.denoiseStrength = value * 0.01f; break;
        case 7:  editingParams_.gateThresholdDbfs = value; break;
        case 8:  editingParams_.gateReductionDb = value; break;
        case 9:  editingParams_.deEsserThresholdDbfs = value; break;
        case 10: editingParams_.targetRmsDbfs = value; break;
        case 11: editingParams_.compThresholdDbfs = value; break;
        case 12: editingParams_.compRatio = value; break;
        case 13: editingParams_.limiterCeilingDbfs = value; break;
        default: break;
    }
}

std::wstring SettingsWindow::FormatSliderValue(const SliderSpec& spec, float value) const {
    wchar_t buf[48];
    if (spec.isRatio) {
        std::swprintf(buf, 48, L"%.1f:1", value);
    } else if (spec.isKHz) {
        std::swprintf(buf, 48, L"%.1f kHz", value * 0.001f);
    } else if (spec.decimals == 0) {
        std::swprintf(buf, 48, spec.showSign ? L"%+.0f %s" : L"%.0f %s", value, spec.unit);
    } else {
        std::swprintf(buf, 48, spec.showSign ? L"%+.1f %s" : L"%.1f %s", value, spec.unit);
    }
    return buf;
}

float SettingsWindow::SliderPosToValue(const SliderSpec& spec, int clientX) const noexcept {
    const int width = std::max(1, static_cast<int>(spec.trackRc.right - spec.trackRc.left));
    const float ratio = std::clamp(static_cast<float>(clientX - spec.trackRc.left) / static_cast<float>(width), 0.0f, 1.0f);
    const float raw = spec.minVal + ratio * (spec.maxVal - spec.minVal);
    if (spec.step > 0.0f) {
        const float snapped = std::round((raw - spec.minVal) / spec.step) * spec.step + spec.minVal;
        return std::clamp(snapped, spec.minVal, spec.maxVal);
    }
    return std::clamp(raw, spec.minVal, spec.maxVal);
}

const SettingsWindow::SliderSpec* SettingsWindow::FindSlider(HitId id) const noexcept {
    for (const auto& s : simpleSliders_) {
        if (s.hitId == id) return &s;
    }
    for (const auto& s : advSliders_) {
        if (s.hitId == id) return &s;
    }
    return nullptr;
}

void SettingsWindow::AddHit(HitId id, const RECT& rc, bool enabled) {
    hitRects_.push_back({ id, rc, enabled });
}

SettingsWindow::HitId SettingsWindow::HitTest(POINT pt) const noexcept {
    for (auto it = hitRects_.rbegin(); it != hitRects_.rend(); ++it) {
        if (it->enabled && PtInRectSimple(it->rc, pt)) {
            return it->id;
        }
    }
    return HitId::None;
}

void SettingsWindow::DrawRoundedBox(const RECT& rc, float radius, COLORREF fill, COLORREF border, float borderW) {
    if (!dibPixels_ || dibW_ <= 0 || dibH_ <= 0) {
        return;
    }
    const int x0 = std::max(0, static_cast<int>(rc.left) - 1);
    const int y0 = std::max(0, static_cast<int>(rc.top) - 1);
    const int x1 = std::min(dibW_ - 1, static_cast<int>(rc.right) + 1);
    const int y1 = std::min(dibH_ - 1, static_cast<int>(rc.bottom) + 1);

    const float cx = 0.5f * static_cast<float>(rc.left + rc.right);
    const float cy = 0.5f * static_cast<float>(rc.top + rc.bottom);
    const float halfW = 0.5f * static_cast<float>(rc.right - rc.left);
    const float halfH = 0.5f * static_cast<float>(rc.bottom - rc.top);
    const float r = std::clamp(radius, 0.0f, std::min(halfW, halfH));
    const bool hasBorder = (borderW > 0.01f && border != fill);

    for (int y = y0; y <= y1; ++y) {
        std::uint32_t* row = dibPixels_ + static_cast<std::size_t>(y) * static_cast<std::size_t>(dibW_);
        const float py = (static_cast<float>(y) + 0.5f) - cy;
        for (int x = x0; x <= x1; ++x) {
            const float px = (static_cast<float>(x) + 0.5f) - cx;
            const float d = SdRoundBox(px, py, halfW, halfH, r);
            if (d > 0.75f) {
                continue;
            }
            const float outerCov = std::clamp(0.5f - d, 0.0f, 1.0f);
            if (!hasBorder) {
                row[x] = (outerCov >= 0.999f) ? ToBgrx(fill) : BlendPixel(row[x], fill, outerCov);
            } else {
                const float innerCov = std::clamp(0.5f - (d + borderW), 0.0f, 1.0f);
                if (innerCov >= 0.999f) {
                    row[x] = ToBgrx(fill);
                } else {
                    std::uint32_t col = BlendPixel(row[x], border, outerCov);
                    if (innerCov > 0.0f) {
                        col = BlendPixel(col, fill, innerCov);
                    }
                    row[x] = col;
                }
            }
        }
    }
}

void SettingsWindow::DrawCircleAA(float cx, float cy, float radius, COLORREF fill, COLORREF border, float borderW, float alpha) {
    if (!dibPixels_ || dibW_ <= 0 || dibH_ <= 0 || radius <= 0.0f || alpha <= 0.001f) {
        return;
    }
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - radius - 1.5f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - radius - 1.5f)));
    const int x1 = std::min(dibW_ - 1, static_cast<int>(std::ceil(cx + radius + 1.5f)));
    const int y1 = std::min(dibH_ - 1, static_cast<int>(std::ceil(cy + radius + 1.5f)));
    const bool hasBorder = (borderW > 0.01f);

    for (int y = y0; y <= y1; ++y) {
        std::uint32_t* row = dibPixels_ + static_cast<std::size_t>(y) * static_cast<std::size_t>(dibW_);
        const float dy = (static_cast<float>(y) + 0.5f) - cy;
        for (int x = x0; x <= x1; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - cx;
            const float d = std::sqrt(dx * dx + dy * dy) - radius;
            if (d > 0.85f) {
                continue;
            }
            const float outerCov = std::clamp(0.5f - d, 0.0f, 1.0f) * alpha;
            if (!hasBorder) {
                row[x] = BlendPixel(row[x], fill, outerCov);
            } else {
                const float innerCov = std::clamp(0.5f - (d + borderW), 0.0f, 1.0f) * alpha;
                std::uint32_t col = BlendPixel(row[x], border, outerCov);
                if (innerCov > 0.0f) {
                    col = BlendPixel(col, fill, innerCov);
                }
                row[x] = col;
            }
        }
    }
}

void SettingsWindow::DrawTextLine(HDC hdc, const RECT& rc, const wchar_t* text, HFONT font, COLORREF color, UINT format) {
    if (!text) {
        return;
    }
    RECT copy = rc;
    HGDIOBJ old = font ? SelectObject(hdc, font) : nullptr;
    SetTextColor(hdc, color);
    DrawTextW(hdc, text, -1, &copy, format);
    if (old) {
        SelectObject(hdc, old);
    }
}

void SettingsWindow::DrawPillButton(HDC hdc, const RECT& rc, const wchar_t* text, HitId id,
                                    bool active, bool primary, bool enabled, HFONT font, float radius) {
    const bool hover = enabled && (hoveredId_ == id);
    COLORREF fill = kBgControl;
    COLORREF border = kBorderSubtle;
    COLORREF fg = kTextPrimary;

    if (!enabled) {
        fill = kBgSubCard;
        border = RGB(43, 48, 60);
        fg = kTextMuted;
    } else if (primary) {
        fill = hover ? kAccentBlueHi : kAccentBlue;
        border = fill;
        fg = RGB(255, 255, 255);
    } else if (active) {
        fill = kBgSelected;
        border = kAccentBlue;
        fg = RGB(226, 238, 255);
    } else if (hover) {
        fill = kBgHover;
        border = RGB(74, 83, 102);
    }

    DrawRoundedBox(rc, radius, fill, border, 1.0f);
    DrawTextLine(hdc, rc, text, font, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    AddHit(id, rc, enabled);
}

void SettingsWindow::DrawToggleSwitch(HDC hdc, const RECT& rc, bool on, bool hover, COLORREF onColor) {
    (void)hdc;
    const float h = static_cast<float>(rc.bottom - rc.top);
    const float r = h * 0.5f;
    const COLORREF track = on
        ? onColor
        : (hover ? RGB(68, 76, 94) : RGB(54, 60, 74));
    DrawRoundedBox(rc, r, track, track, 0.0f);

    const float pad = std::max(2.0f, h * 0.14f);
    const float thumbR = r - pad;
    const float cx = on ? (static_cast<float>(rc.right) - r) : (static_cast<float>(rc.left) + r);
    const float cy = static_cast<float>(rc.top) + r;
    DrawCircleAA(cx, cy, thumbR, RGB(248, 250, 252));
}

void SettingsWindow::DrawSliderWidget(HDC hdc, const SliderSpec& spec, bool isSimple) {
    const float val = GetSliderValue(spec.hitId);
    const float ratio = std::clamp((val - spec.minVal) / std::max(1.0e-5f, spec.maxVal - spec.minVal), 0.0f, 1.0f);
    const bool active = (draggingSlider_ == spec.hitId) || (hoveredId_ == spec.hitId);
    const bool dimmed = (isSimple && spec.hitId == HitId::SimpleSliderFirst && !editingParams_.denoiseEnabled);

    const int left = spec.trackRc.left;
    const int right = spec.trackRc.right;
    const int midY = (spec.trackRc.top + spec.trackRc.bottom) / 2;
    const int trackHalfH = std::max(2, S(2));

    RECT rail{ left, midY - trackHalfH, right, midY + trackHalfH };
    DrawRoundedBox(rail, static_cast<float>(trackHalfH), kBgMeterTrack, kBgMeterTrack, 0.0f);

    const int fillX = left + static_cast<int>(std::lround(static_cast<float>(right - left) * ratio));
    if (fillX > left + 1) {
        RECT filled{ left, midY - trackHalfH, fillX, midY + trackHalfH };
        const COLORREF fillCol = dimmed ? kSlate : (active ? kAccentBlueHi : kAccentBlue);
        DrawRoundedBox(filled, static_cast<float>(trackHalfH), fillCol, fillCol, 0.0f);
    }

    const float thumbR = static_cast<float>(active ? S(7) : S(6));
    if (active && !dimmed) {
        DrawCircleAA(static_cast<float>(fillX), static_cast<float>(midY), thumbR + static_cast<float>(S(4)),
                     kAccentBlue, 0, 0.0f, 0.22f);
    }
    DrawCircleAA(static_cast<float>(fillX), static_cast<float>(midY), thumbR,
                 dimmed ? kTextMuted : RGB(248, 250, 252),
                 dimmed ? kSlate : kAccentBlue,
                 static_cast<float>(S(2)) * 0.75f);

    const std::wstring valStr = FormatSliderValue(spec, val);
    if (isSimple) {
        RECT lblRc{ spec.rowRc.left, spec.rowRc.top, spec.rowRc.right - S(160), spec.rowRc.top + S(19) };
        RECT valRc{ spec.rowRc.right - S(86), spec.rowRc.top, spec.rowRc.right, spec.rowRc.top + S(19) };
        RECT hintRc{ spec.rowRc.left, spec.rowRc.top + S(18), spec.rowRc.right - S(90), spec.rowRc.top + S(33) };
        DrawTextLine(hdc, lblRc, spec.label, fontBold_, dimmed ? kTextSecond : kTextPrimary, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawTextLine(hdc, valRc, valStr.c_str(), fontBold_, dimmed ? kTextMuted : kAccentBlueHi, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        DrawTextLine(hdc, hintRc, spec.hint, fontSmall_, kTextMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        RECT lblRc{ spec.rowRc.left, spec.rowRc.top, spec.rowRc.right - S(76), spec.rowRc.top + S(14) };
        RECT valRc{ spec.rowRc.right - S(76), spec.rowRc.top, spec.rowRc.right, spec.rowRc.top + S(14) };
        DrawTextLine(hdc, lblRc, spec.label, fontSmall_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawTextLine(hdc, valRc, valStr.c_str(), fontSmall_, active ? kAccentBlueHi : kTextPrimary, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    AddHit(spec.hitId, spec.rowRc, true);
}

void SettingsWindow::DrawMeterBar(HDC hdc, const RECT& rc, float ratio, COLORREF fg, COLORREF bg) {
    (void)hdc;
    const float h = static_cast<float>(rc.bottom - rc.top);
    const float r = std::max(1.0f, h * 0.5f);
    DrawRoundedBox(rc, r, bg, bg, 0.0f);

    const float clamped = std::clamp(ratio, 0.0f, 1.0f);
    const int fillW = static_cast<int>(std::lround(static_cast<float>(rc.right - rc.left) * clamped));
    if (fillW >= 2) {
        RECT fillRc{ rc.left, rc.top, rc.left + fillW, rc.bottom };
        DrawRoundedBox(fillRc, r, fg, fg, 0.0f);
    }
}

void SettingsWindow::PaintCanvas(HDC targetDc, int clientW, int clientH) {
    EnsureBackBuffer(clientW, clientH);
    if (!memDc_ || !dibPixels_) {
        return;
    }

    hitRects_.clear();
    const std::uint64_t nowTick = win32::GetMonotonicTickMs();

    // Fill window background
    const std::uint32_t bgPx = ToBgrx(kBgWindow);
    const std::size_t totalPx = static_cast<std::size_t>(dibW_) * static_cast<std::size_t>(dibH_);
    std::fill_n(dibPixels_, totalPx, bgPx);

    SetBkMode(memDc_, TRANSPARENT);

    // Subtle divider below header
    RECT headerDiv{ 0, S(64), clientW, S(65) };
    HBRUSH divBr = CreateSolidBrush(RGB(40, 45, 56));
    FillRect(memDc_, &headerDiv, divBr);
    DeleteObject(divBr);

    // --- HEADER ---
    DrawTextLine(memDc_, { S(18), S(12), S(245), S(36) },
                 L"TS3 Voice Enhancer", fontTitle_, kTextPrimary, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT verPill{ S(202), S(16), S(320), S(34) };
    DrawRoundedBox(verPill, static_cast<float>(S(9)), kSlateBg, kBorderSubtle, 1.0f);
    DrawTextLine(memDc_, verPill, L"v1.1 \u2022 NATIVE C++", fontTiny_, kTextSecond, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    std::wstring subLine = L"Not connected to a TeamSpeak server";
    if (!snapshot_.serverName.empty()) {
        subLine = utf8::ToWide(snapshot_.serverName);
        if (!snapshot_.channelName.empty()) {
            subLine += L"  /  ";
            subLine += utf8::ToWide(snapshot_.channelName);
        }
    }
    DrawTextLine(memDc_, { S(18), S(37), S(560), S(56) },
                 subLine.c_str(), fontSmall_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Segmented mode switcher (Incoming Users | My Microphone)
    RECT segOuter{ S(586), S(14), S(882), S(50) };
    DrawRoundedBox(segOuter, static_cast<float>(S(8)), kBgSubCard, kBorderSubtle, 1.0f);

    const bool incomingMode = (mode_ == ViewMode::IncomingUsers);
    RECT tabInRc{ S(590), S(18), S(732), S(46) };
    RECT tabMicRc{ S(736), S(18), S(878), S(46) };
    DrawPillButton(memDc_, tabInRc, L"Incoming Users", HitId::TabIncoming,
                   incomingMode, incomingMode, true, incomingMode ? fontBold_ : fontBody_, static_cast<float>(S(6)));
    DrawPillButton(memDc_, tabMicRc, L"My Microphone", HitId::TabMyMic,
                   !incomingMode, !incomingMode, true, !incomingMode ? fontBold_ : fontBody_, static_cast<float>(S(6)));

    // --- LEFT SIDEBAR ---
    RECT sideCard{ S(18), S(76), S(272), S(566) };
    DrawRoundedBox(sideCard, static_cast<float>(S(10)), kBgCard, kBorderSubtle, 1.0f);

    if (incomingMode) {
        DrawTextLine(memDc_, { S(32), S(88), S(162), S(112) },
                     L"CHANNEL USERS", fontTiny_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        DrawTextLine(memDc_, { S(166), S(88), S(214), S(112) },
                     L"Global", fontSmall_, snapshot_.globalEnabled ? kTextPrimary : kTextMuted,
                     DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        RECT globalSw{ S(220), S(91), S(258), S(109) };
        DrawToggleSwitch(memDc_, globalSw, snapshot_.globalEnabled, hoveredId_ == HitId::GlobalIncomingToggle, kGreen);
        AddHit(HitId::GlobalIncomingToggle, { S(164), S(86), S(262), S(114) }, true);

        DrawTextLine(memDc_, { S(32), S(114), S(258), S(132) },
                     L"\u2605 Saved profile  \u2022  Select a user to tune",
                     fontTiny_, kTextMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // Subtle divider above ListBox
        RECT listTopDiv{ S(24), S(140), S(266), S(141) };
        HBRUSH sepBr = CreateSolidBrush(RGB(45, 51, 63));
        FillRect(memDc_, &listTopDiv, sepBr);
        RECT listBotDiv{ S(24), S(514), S(266), S(515) };
        FillRect(memDc_, &listBotDiv, sepBr);
        DeleteObject(sepBr);

        const bool canReset = (selectedRow_ > 0 && static_cast<std::size_t>(selectedRow_) < rows_.size()
                               && rows_[static_cast<std::size_t>(selectedRow_)].hasSavedProfile);
        DrawPillButton(memDc_, { S(30), S(524), S(168), S(554) },
                       L"Reset to Global", HitId::ResetUserBtn, false, false, canReset, fontSmall_, static_cast<float>(S(6)));
        DrawPillButton(memDc_, { S(176), S(524), S(260), S(554) },
                       L"Refresh", HitId::RefreshBtn, false, false, true, fontSmall_, static_cast<float>(S(6)));
    } else {
        DrawTextLine(memDc_, { S(32), S(90), S(258), S(112) },
                     L"TEAMSPEAK SETUP GUIDE", fontTiny_, kAccentBlueHi, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawTextLine(memDc_, { S(32), S(110), S(258), S(132) },
                     L"Tools \u2192 Options \u2192 Capture", fontBold_, kTextPrimary, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        RECT guideBox{ S(30), S(138), S(260), S(388) };
        DrawRoundedBox(guideBox, static_cast<float>(S(8)), kBgSubCard, RGB(43, 49, 61), 1.0f);

        DrawTextLine(memDc_, { S(42), S(150), S(248), S(168) },
                     L"DIGITAL SIGNAL PROCESSING", fontTiny_, kTextMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        const wchar_t* guideText =
            L"\u2022 Turn OFF  \"Remove background noise\"\r\n"
            L"   (prevents double-denoise artifacts)\r\n\r\n"
            L"\u2022 Optional: turn OFF\r\n"
            L"   \"Typing attenuation\"\r\n\r\n"
            L"\u2022 Headphones: keep Echo options OFF";
        DrawTextLine(memDc_, { S(42), S(174), S(248), S(300) },
                     guideText, fontSmall_, kTextSecond, DT_LEFT | DT_TOP | DT_WORDBREAK);

        RECT innerDiv{ S(42), S(300), S(248), S(301) };
        HBRUSH sepBr = CreateSolidBrush(RGB(45, 51, 63));
        FillRect(memDc_, &innerDiv, sepBr);
        DeleteObject(sepBr);

        DrawTextLine(memDc_, { S(42), S(310), S(248), S(326) },
                     L"HOW TO CHECK IF IT WORKS", fontTiny_, kGreen, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawTextLine(memDc_, { S(42), S(330), S(248), S(380) },
                     L"Click \"Begin Test\" in Capture or talk\r\nin a channel \u2014 the badge on the right\r\nturns green while processing audio.",
                     fontSmall_, kTextSecond, DT_LEFT | DT_TOP | DT_WORDBREAK);

        // Room noise floor readout card
        RECT floorCard{ S(30), S(402), S(260), S(476) };
        DrawRoundedBox(floorCard, static_cast<float>(S(8)), kBgSubCard, RGB(43, 49, 61), 1.0f);
        DrawTextLine(memDc_, { S(42), S(412), S(248), S(428) },
                     L"LEARNED ROOM NOISE FLOOR", fontTiny_, kTextMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        const bool calibrating = registry_.IsOutgoingCalibrating();
        wchar_t floorStr[64];
        COLORREF floorCol = kTextSecond;
        if (calibrating) {
            std::swprintf(floorStr, 64, L"Listening... stay silent");
            floorCol = kCyan;
        } else if (snapshot_.outgoingMeters.noiseFloorDb <= -89.0f) {
            std::swprintf(floorStr, 64, L"Not calibrated yet");
            floorCol = kTextMuted;
        } else {
            std::swprintf(floorStr, 64, L"%.1f dBFS", snapshot_.outgoingMeters.noiseFloorDb);
            floorCol = kTextPrimary;
        }
        DrawTextLine(memDc_, { S(42), S(432), S(248), S(464) },
                     floorStr, fontHeading_, floorCol, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // Calibrate button with live 2-second fill bar
        RECT calibRc{ S(30), S(490), S(260), S(530) };
        if (calibrating) {
            const float prog = (calibStartTickMs_ != 0 && nowTick >= calibStartTickMs_)
                ? std::clamp(static_cast<float>(nowTick - calibStartTickMs_) / 2000.0f, 0.0f, 1.0f)
                : 0.0f;
            DrawRoundedBox(calibRc, static_cast<float>(S(7)), kCyanBg, kCyan, 1.0f);
            const int fillW = static_cast<int>(std::lround(static_cast<float>(calibRc.right - calibRc.left) * prog));
            if (fillW > 4) {
                RECT progRc{ calibRc.left, calibRc.top, calibRc.left + fillW, calibRc.bottom };
                DrawRoundedBox(progRc, static_cast<float>(S(7)), RGB(14, 98, 128), RGB(14, 98, 128), 0.0f);
            }
            wchar_t calTxt[48];
            std::swprintf(calTxt, 48, L"Calibrating... %d%%", static_cast<int>(std::lround(prog * 100.0f)));
            DrawTextLine(memDc_, calibRc, calTxt, fontBold_, kTextPrimary, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            AddHit(HitId::CalibrateBtn, calibRc, false);
        } else {
            DrawPillButton(memDc_, calibRc, L"Calibrate Room Noise (2s)",
                           HitId::CalibrateBtn, false, false, true, fontBold_, static_cast<float>(S(7)));
        }

        DrawTextLine(memDc_, { S(30), S(534), S(260), S(556) },
                     L"Stay quiet for 2 seconds after clicking", fontTiny_, kTextMuted,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // --- RIGHT PANEL CARD 1: LIVE STATUS & QUICK SWITCHES ---
    RECT statusCard{ S(286), S(76), S(882), S(146) };
    const LiveStatus ls = ComputeLiveStatus(nowTick);

    COLORREF stDot = kSlate;
    COLORREF stBg = kSlateBg;
    COLORREF stBorder = kBorderSubtle;
    switch (ls.state) {
        case LiveStatus::State::Active:
            stDot = kGreen;
            stBg = kGreenBg;
            stBorder = RGB(36, 98, 68);
            break;
        case LiveStatus::State::Standby:
            stDot = kCyan;
            stBg = kCyanBg;
            stBorder = RGB(35, 86, 114);
            break;
        case LiveStatus::State::Bypassed:
            stDot = kAmber;
            stBg = kAmberBg;
            stBorder = RGB(120, 82, 24);
            break;
        case LiveStatus::State::Off:
            stDot = kSlate;
            stBg = kSlateBg;
            stBorder = kBorderSubtle;
            break;
    }

    DrawRoundedBox(statusCard, static_cast<float>(S(10)), kBgCard, stBorder, 1.2f);

    // Status pill badge with glowing anti-aliased dot
    RECT badgeRc{ S(302), S(90), S(396), S(114) };
    DrawRoundedBox(badgeRc, static_cast<float>(S(12)), stBg, stDot, 1.0f);

    const float dotCx = static_cast<float>(S(318));
    const float dotCy = static_cast<float>(S(102));
    if (ls.state == LiveStatus::State::Active) {
        const float wave = 0.5f + 0.5f * std::sin(static_cast<float>(pulsePhaseTickMs_ % 1400ull) * (2.0f * 3.14159265f / 1400.0f));
        DrawCircleAA(dotCx, dotCy, static_cast<float>(S(6)) + wave * static_cast<float>(S(2)), stDot, 0, 0.0f, 0.25f + 0.20f * wave);
    }
    DrawCircleAA(dotCx, dotCy, static_cast<float>(S(4)), stDot);

    RECT badgeTxtRc{ S(326), S(90), S(392), S(114) };
    DrawTextLine(memDc_, badgeTxtRc, ls.badge, fontTiny_, stDot, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    DrawTextLine(memDc_, { S(406), S(88), S(682), S(114) },
                 ls.headline.c_str(), fontBold_, kTextPrimary, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    DrawTextLine(memDc_, { S(302), S(117), S(682), S(138) },
                 ls.detail.c_str(), fontSmall_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // A/B Bypass pill + Enable switch right inside the Status Card
    const bool bypassed = editingParams_.bypass;
    RECT abRc{ S(690), S(93), S(788), S(129) };
    if (bypassed) {
        DrawRoundedBox(abRc, static_cast<float>(S(7)), kAmberBg, kAmber, 1.0f);
        DrawTextLine(memDc_, abRc, L"A/B: Bypassed", fontSmall_, kAmber, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        AddHit(HitId::ChainBypassSwitch, abRc, editingParams_.enabled);
    } else {
        DrawPillButton(memDc_, abRc, L"A/B: Enhanced", HitId::ChainBypassSwitch,
                       false, false, editingParams_.enabled, fontSmall_, static_cast<float>(S(7)));
    }

    DrawTextLine(memDc_, { S(798), S(91), S(868), S(106) },
                 editingParams_.enabled ? L"ENABLED" : L"DISABLED",
                 fontTiny_, editingParams_.enabled ? kGreen : kTextMuted,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    RECT enSw{ S(810), S(109), S(856), S(131) };
    DrawToggleSwitch(memDc_, enSw, editingParams_.enabled, hoveredId_ == HitId::ChainEnableSwitch, kGreen);
    AddHit(HitId::ChainEnableSwitch, { S(796), S(88), S(870), S(134) }, true);

    // --- RIGHT PANEL CARD 2: VOICE PRESETS ---
    RECT presetCard{ S(286), S(156), S(882), S(232) };
    DrawRoundedBox(presetCard, static_cast<float>(S(10)), kBgCard, kBorderSubtle, 1.0f);

    DrawTextLine(memDc_, { S(302), S(165), S(416), S(184) },
                 L"VOICE PRESET", fontTiny_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const std::wstring presetDesc = utf8::ToWide(dsp::PresetDescription(editingParams_.preset));
    DrawTextLine(memDc_, { S(418), S(165), S(866), S(184) },
                 presetDesc.c_str(), fontSmall_, kTextMuted, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    for (int i = 0; i < 6; ++i) {
        const int px = S(302) + i * (S(89) + S(6));
        RECT pr{ px, S(188), px + S(89), S(220) };
        const auto pid = static_cast<dsp::PresetId>(i);
        const bool isActive = (editingParams_.preset == pid);
        const auto hid = static_cast<HitId>(static_cast<int>(HitId::PresetFirst) + i);
        DrawPillButton(memDc_, pr, kPresetShortNames[i], hid, isActive, false, true,
                       isActive ? fontBold_ : fontBody_, static_cast<float>(S(6)));
    }

    // --- RIGHT PANEL CARD 3: SIMPLE QUICK TUNE OR ADVANCED DSP ---
    RECT tuneCard{ S(286), S(242), S(882), S(458) };
    DrawRoundedBox(tuneCard, static_cast<float>(S(10)), kBgCard, kBorderSubtle, 1.0f);

    if (!advancedView_) {
        DrawTextLine(memDc_, { S(302), S(252), S(430), S(272) },
                     L"QUICK TUNE", fontTiny_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawTextLine(memDc_, { S(440), S(252), S(866), S(272) },
                     L"Simple mode  \u2022  Use 'Advanced DSP' below for all 14 controls",
                     fontSmall_, kTextMuted, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

        const int rowY[3] = { S(284), S(340), S(396) };
        for (std::size_t i = 0; i < simpleSliders_.size(); ++i) {
            auto& sp = simpleSliders_[i];
            const int y0 = rowY[i];
            sp.rowRc = { S(302), y0, S(866), y0 + S(48) };
            sp.trackRc = { S(306), y0 + S(33), S(862), y0 + S(46) };

            DrawSliderWidget(memDc_, sp, true);

            if (i == 0) {
                // Draw and register Noise Reduction toggle AFTER slider row so HitTest prioritizes it.
                RECT nrSw{ S(736), y0 + S(2), S(770), y0 + S(18) };
                DrawToggleSwitch(memDc_, nrSw, editingParams_.denoiseEnabled, hoveredId_ == HitId::SimpleDenoiseToggle, kCyan);
                AddHit(HitId::SimpleDenoiseToggle, { S(730), y0 - S(2), S(776), y0 + S(22) }, true);
            }

            if (i < 2) {
                RECT rowDiv{ S(302), y0 + S(52), S(866), y0 + S(53) };
                HBRUSH sepBr = CreateSolidBrush(RGB(42, 47, 58));
                FillRect(memDc_, &rowDiv, sepBr);
                DeleteObject(sepBr);
            }
        }
    } else {
        // 8 compact stage toggle pills
        const bool stageStates[8] = {
            editingParams_.hpfEnabled,
            editingParams_.denoiseEnabled,
            editingParams_.gateEnabled,
            editingParams_.lpfEnabled,
            editingParams_.deEsserEnabled,
            editingParams_.autoLevelEnabled,
            editingParams_.compressorEnabled,
            editingParams_.limiterEnabled,
        };
        for (int i = 0; i < 8; ++i) {
            const int sx = S(302) + i * (S(67) + S(4));
            RECT sr{ sx, S(252), sx + S(67), S(274) };
            const auto hid = static_cast<HitId>(static_cast<int>(HitId::StageFirst) + i);
            DrawPillButton(memDc_, sr, kStageNames[i], hid, stageStates[i], false, true, fontTiny_, static_cast<float>(S(5)));
        }

        // 14 sliders (7 rows x 2 columns)
        const int colW = S(270);
        const int colGap = S(24);
        const int startY = S(280);
        const int stepY = S(25);
        for (std::size_t i = 0; i < advSliders_.size(); ++i) {
            auto& sp = advSliders_[i];
            const int col = static_cast<int>(i / 7);
            const int row = static_cast<int>(i % 7);
            const int x0 = S(302) + col * (colW + colGap);
            const int y0 = startY + row * stepY;
            sp.rowRc = { x0, y0, x0 + colW, y0 + S(24) };
            sp.trackRc = { x0 + S(4), y0 + S(12), x0 + colW - S(4), y0 + S(24) };
            DrawSliderWidget(memDc_, sp, false);
        }
    }

    // --- RIGHT PANEL CARD 4: LIVE SIGNAL METERS ---
    RECT meterCard{ S(286), S(468), S(882), S(566) };
    DrawRoundedBox(meterCard, static_cast<float>(S(10)), kBgCard, kBorderSubtle, 1.0f);

    auto drawMeterRow = [&](const wchar_t* tag, int y, float ratio, COLORREF color, const wchar_t* readout) {
        DrawTextLine(memDc_, { S(302), y, S(340), y + S(15) }, tag, fontTiny_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawMeterBar(memDc_, { S(342), y + S(3), S(792), y + S(12) }, ratio, color, kBgMeterTrack);
        DrawTextLine(memDc_, { S(798), y, S(866), y + S(15) }, readout, fontSmall_, kTextPrimary, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    };

    wchar_t inTxt[32], outTxt[32], nrTxt[32], grTxt[32], floorTxt[32], extraTxt[160];
    std::swprintf(inTxt,  32, L"%.1f dB", selectedMeters_.inputRmsDb);
    std::swprintf(outTxt, 32, L"%.1f dB", selectedMeters_.outputRmsDb);
    std::swprintf(nrTxt,  32, L"%.1f dB", selectedMeters_.noiseReductionDb);
    std::swprintf(grTxt,  32, L"%.1f dB", selectedMeters_.gainReductionDb);
    if (selectedMeters_.noiseFloorDb <= -89.0f) {
        std::swprintf(floorTxt, 32, L"--");
    } else {
        std::swprintf(floorTxt, 32, L"%.1f dB", selectedMeters_.noiseFloorDb);
    }
    std::swprintf(extraTxt, 160,
                  L"Floor: %s   \u2022   AGC: %+.1f dB   \u2022   Comp: %.1f dB   \u2022   De-Ess: %.1f dB   \u2022   Gate: %.1f dB",
                  floorTxt,
                  selectedMeters_.autoLevelGainDb,
                  selectedMeters_.compressorGrDb,
                  selectedMeters_.deEsserGrDb,
                  selectedMeters_.gateAttenuationDb);

    drawMeterRow(L"IN",  S(476), DbToMeterRatio(selectedMeters_.inputRmsDb),  kMeterIn,  inTxt);
    drawMeterRow(L"OUT", S(493), DbToMeterRatio(selectedMeters_.outputRmsDb), kMeterOut, outTxt);
    drawMeterRow(L"NR",  S(510), std::clamp(std::abs(selectedMeters_.noiseReductionDb) / 24.0f, 0.0f, 1.0f), kMeterNr, nrTxt);
    drawMeterRow(L"GR",  S(527), std::clamp(std::abs(selectedMeters_.gainReductionDb) / 24.0f, 0.0f, 1.0f),  kMeterGr, grTxt);

    DrawTextLine(memDc_, { S(300), S(545), S(868), S(562) },
                 extraTxt, fontTiny_, kTextMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // --- FOOTER ---
    DrawPillButton(memDc_, { S(18), S(578), S(162), S(610) },
                   advancedView_ ? L"\u2190 Simple View" : L"Advanced DSP \u2192",
                   HitId::ToggleAdvancedBtn, advancedView_, false, true, fontSmall_, static_cast<float>(S(6)));

    DrawTextLine(memDc_, { S(176), S(578), S(676), S(610) },
                 statusText_.c_str(), fontSmall_, kTextSecond, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    DrawPillButton(memDc_, { S(690), S(578), S(784), S(610) },
                   L"Save", HitId::SaveBtn, false, true, true, fontBold_, static_cast<float>(S(6)));
    DrawPillButton(memDc_, { S(792), S(578), S(882), S(610) },
                   L"Close", HitId::CloseBtn, false, false, true, fontBody_, static_cast<float>(S(6)));

    BitBlt(targetDc, 0, 0, clientW, clientH, memDc_, 0, 0, SRCCOPY);
}

void SettingsWindow::DrawListItem(const DRAWITEMSTRUCT* dis) {
    if (!dis || dis->itemID == static_cast<UINT>(-1) || dis->itemID >= rows_.size()) {
        return;
    }

    const auto& row = rows_[dis->itemID];
    const RECT rc = dis->rcItem;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        return;
    }

    HDC memDc = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, bmp);

    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    HBRUSH bgBr = CreateSolidBrush(selected ? kBgSelected : kBgCard);
    RECT local{ 0, 0, w, h };
    FillRect(memDc, &local, bgBr);
    DeleteObject(bgBr);

    if (selected) {
        HBRUSH barBr = CreateSolidBrush(kAccentBlue);
        RECT bar{ 0, S(6), S(3), h - S(6) };
        FillRect(memDc, &bar, barBr);
        DeleteObject(barBr);
    }

    HBRUSH divBr = CreateSolidBrush(RGB(42, 47, 58));
    RECT divRc{ S(10), h - 1, w - S(10), h };
    FillRect(memDc, &divRc, divBr);
    DeleteObject(divBr);

    SetBkMode(memDc, TRANSPARENT);

    // Live per-user dot
    const std::uint64_t nowTick = win32::GetMonotonicTickMs();
    COLORREF dotCol = kSlate;
    if (!snapshot_.globalEnabled || !row.enabled) {
        dotCol = kSlate;
    } else if (snapshot_.globalBypass || row.bypass) {
        dotCol = kAmber;
    } else if (!row.isGlobal && row.meters.lastCallbackTickMs != 0
               && nowTick >= row.meters.lastCallbackTickMs
               && (nowTick - row.meters.lastCallbackTickMs) <= 600ull) {
        dotCol = kGreen;
    } else if (!row.isGlobal) {
        dotCol = RGB(66, 98, 128);
    } else {
        dotCol = kAccentBlue;
    }

    HBRUSH dotBr = CreateSolidBrush(dotCol);
    HPEN dotPen = CreatePen(PS_SOLID, 1, dotCol);
    HGDIOBJ oldBr = SelectObject(memDc, dotBr);
    HGDIOBJ oldPen = SelectObject(memDc, dotPen);
    Ellipse(memDc, S(10), S(14), S(18), S(22));
    SelectObject(memDc, oldBr);
    SelectObject(memDc, oldPen);
    DeleteObject(dotBr);
    DeleteObject(dotPen);

    std::wstring label;
    if (row.isGlobal) {
        label = L"Global Defaults";
    } else {
        if (row.hasSavedProfile) {
            label = L"\u2605 ";
        }
        label += utf8::TruncateWide(utf8::ToWide(row.nickname), 20);
    }
    DrawTextLine(memDc, { S(24), S(7), w - S(72), S(27) },
                 label.c_str(), fontBold_, selected ? RGB(255, 255, 255) : kTextPrimary,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    std::wstring badge;
    if (!row.enabled) {
        badge = L"Off";
    } else if (row.bypass) {
        badge = L"Bypass";
    } else if (!row.isGlobal && !row.hasSavedProfile) {
        badge = L"Global";
    } else if (static_cast<std::size_t>(row.preset) < 6) {
        badge = kPresetShortNames[static_cast<std::size_t>(row.preset)];
    } else {
        badge = L"Custom";
    }
    DrawTextLine(memDc, { w - S(70), S(7), w - S(8), S(27) },
                 badge.c_str(), fontTiny_, (!row.enabled || row.bypass) ? kAmber : kTextSecond,
                 DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    if (row.isGlobal) {
        DrawTextLine(memDc, { S(24), S(28), w - S(10), S(45) },
                     L"Baseline for users without a profile",
                     fontTiny_, kTextMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        auto fillFlat = [&](const RECT& r, float ratio, COLORREF fg) {
            HBRUSH bgb = CreateSolidBrush(kBgMeterTrack);
            FillRect(memDc, &r, bgb);
            DeleteObject(bgb);
            const int fw = static_cast<int>(std::lround(static_cast<float>(r.right - r.left) * std::clamp(ratio, 0.0f, 1.0f)));
            if (fw > 0) {
                HBRUSH fgb = CreateSolidBrush(fg);
                RECT fr{ r.left, r.top, r.left + fw, r.bottom };
                FillRect(memDc, &fr, fgb);
                DeleteObject(fgb);
            }
        };
        fillFlat({ S(24), S(31), w - S(10), S(36) }, DbToMeterRatio(row.meters.inputRmsDb),  kMeterIn);
        fillFlat({ S(24), S(39), w - S(10), S(44) }, DbToMeterRatio(row.meters.outputRmsDb), kMeterOut);
    }

    BitBlt(dis->hDC, rc.left, rc.top, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDc);
}

void SettingsWindow::HandleSliderDrag(int clientX, bool commitPersist) {
    const SliderSpec* sp = FindSlider(draggingSlider_);
    if (!sp) {
        return;
    }
    const float nextVal = SliderPosToValue(*sp, clientX);
    SetSliderValue(draggingSlider_, nextVal);
    ApplyCurrentParams(commitPersist, true);
}

void SettingsWindow::HandleClick(HitId id, POINT pt) {
    const int code = static_cast<int>(id);

    if (id == HitId::TabIncoming) {
        SwitchMode(ViewMode::IncomingUsers);
        return;
    }
    if (id == HitId::TabMyMic) {
        SwitchMode(ViewMode::MyMicrophone);
        return;
    }
    if (id == HitId::GlobalIncomingToggle) {
        const bool next = !snapshot_.globalEnabled;
        snapshot_.globalEnabled = next;
        registry_.SetGlobalState(next, snapshot_.globalBypass, true, false);
        UpdateStatusText(next ? L"Incoming voice enhancement enabled." : L"Incoming voice enhancement paused.");
        if (userListHwnd_) InvalidateRect(userListHwnd_, nullptr, FALSE);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == HitId::ResetUserBtn) {
        if (selectedRow_ > 0 && static_cast<std::size_t>(selectedRow_) < rows_.size()) {
            registry_.ResetUserProfile(rows_[static_cast<std::size_t>(selectedRow_)].uid, true, false);
            RefreshFromRegistry();
            UpdateStatusText(L"User profile reset to Global Defaults.");
        }
        return;
    }
    if (id == HitId::RefreshBtn) {
        RefreshFromRegistry();
        UpdateStatusText(L"Channel user list refreshed.");
        return;
    }
    if (id == HitId::CalibrateBtn) {
        calibStartTickMs_ = win32::GetMonotonicTickMs();
        wasCalibrating_ = true;
        registry_.StartOutgoingCalibration();
        UpdateStatusText(L"Calibrating room noise — stay silent for 2 seconds...");
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == HitId::ChainEnableSwitch) {
        editingParams_.enabled = !editingParams_.enabled;
        ApplyCurrentParams(true, false);
        UpdateStatusText(editingParams_.enabled ? L"Enhancer enabled (saved)." : L"Enhancer disabled (saved).");
        return;
    }
    if (id == HitId::ChainBypassSwitch) {
        editingParams_.bypass = !editingParams_.bypass;
        ApplyCurrentParams(true, false);
        UpdateStatusText(editingParams_.bypass ? L"A/B Bypass ON — original audio." : L"A/B Bypass OFF — enhanced studio audio.");
        return;
    }
    if (id == HitId::SimpleDenoiseToggle) {
        editingParams_.denoiseEnabled = !editingParams_.denoiseEnabled;
        ApplyCurrentParams(true, true);
        UpdateStatusText(editingParams_.denoiseEnabled ? L"Noise Reduction ON (saved)." : L"Noise Reduction OFF (saved).");
        return;
    }
    if (code >= static_cast<int>(HitId::PresetFirst) && code < static_cast<int>(HitId::PresetFirst) + 6) {
        ApplyPreset(static_cast<dsp::PresetId>(code - static_cast<int>(HitId::PresetFirst)));
        return;
    }
    if (code >= static_cast<int>(HitId::StageFirst) && code < static_cast<int>(HitId::StageFirst) + 8) {
        switch (code - static_cast<int>(HitId::StageFirst)) {
            case 0: editingParams_.hpfEnabled = !editingParams_.hpfEnabled; break;
            case 1: editingParams_.denoiseEnabled = !editingParams_.denoiseEnabled; break;
            case 2: editingParams_.gateEnabled = !editingParams_.gateEnabled; break;
            case 3: editingParams_.lpfEnabled = !editingParams_.lpfEnabled; break;
            case 4: editingParams_.deEsserEnabled = !editingParams_.deEsserEnabled; break;
            case 5: editingParams_.autoLevelEnabled = !editingParams_.autoLevelEnabled; break;
            case 6: editingParams_.compressorEnabled = !editingParams_.compressorEnabled; break;
            case 7: editingParams_.limiterEnabled = !editingParams_.limiterEnabled; break;
            default: break;
        }
        ApplyCurrentParams(true, true);
        return;
    }
    if (id == HitId::ToggleAdvancedBtn) {
        advancedView_ = !advancedView_;
        UpdateStatusText(advancedView_ ? L"Advanced DSP view — 8 stages & 14 studio controls." : L"Simple view — quick studio controls.");
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == HitId::SaveBtn) {
        std::string err;
        if (registry_.SaveNow(&err)) {
            hasUnsaved_ = false;
            UpdateStatusText(L"All settings saved to settings.json.");
        } else {
            UpdateStatusText(L"Save failed (check ts3ve.log).");
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == HitId::CloseBtn) {
        SendMessageW(hwnd_, WM_CLOSE, 0, 0);
        return;
    }
    if ((code >= static_cast<int>(HitId::SimpleSliderFirst) && code < static_cast<int>(HitId::SimpleSliderFirst) + 3)
        || (code >= static_cast<int>(HitId::AdvSliderFirst) && code < static_cast<int>(HitId::AdvSliderFirst) + 14)) {
        draggingSlider_ = id;
        SetCapture(hwnd_);
        HandleSliderDrag(pt.x, false);
        return;
    }
}

LRESULT CALLBACK SettingsWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        const LRESULT res = self->HandleMessage(msg, wParam, lParam);
        if (msg == WM_NCDESTROY) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return res;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case kMsgOpenSettings: {
            std::string focusUid;
            if (takeFocusUidCb_) {
                focusUid = takeFocusUidCb_();
            }
            ShowAndFocus(focusUid);
            return 0;
        }

        case kMsgRefreshState: {
            if (onRefreshDispatchedCb_) {
                onRefreshDispatchedCb_();
            }
            if (hwnd_ && IsWindowVisible(hwnd_)) {
                if (draggingSlider_ != HitId::None) {
                    deferredRefresh_ = true;
                } else {
                    RefreshFromRegistry();
                }
            }
            return 0;
        }

        case kMsgQuitLoop: {
            if (hasUnsaved_) {
                registry_.SaveNow();
                hasUnsaved_ = false;
            }
            Destroy();
            PostQuitMessage(0);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd_, &ps);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            PaintCanvas(hdc, rc.right - rc.left, rc.bottom - rc.top);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_CTLCOLORLISTBOX: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdc, kBgCard);
            SetTextColor(hdc, kTextPrimary);
            return reinterpret_cast<LRESULT>(listBgBrush_);
        }

        case WM_DRAWITEM: {
            const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            if (dis && dis->CtlID == kIdUserList) {
                DrawListItem(dis);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            if (LOWORD(wParam) == kIdUserList && HIWORD(wParam) == LBN_SELCHANGE) {
                selectedRow_ = static_cast<int>(SendMessageW(userListHwnd_, LB_GETCURSEL, 0, 0));
                LoadInspectorFromSelection();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT && hoveredId_ != HitId::None) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }

        case WM_MOUSEMOVE: {
            const POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
            if (draggingSlider_ != HitId::None) {
                HandleSliderDrag(pt.x, false);
                return 0;
            }
            const HitId hit = HitTest(pt);
            if (hit != hoveredId_) {
                hoveredId_ = hit;
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd_;
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            if (hoveredId_ != HitId::None && draggingSlider_ == HitId::None) {
                hoveredId_ = HitId::None;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONDOWN: {
            const POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
            const HitId hit = HitTest(pt);
            if (hit != HitId::None) {
                HandleClick(hit, pt);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (draggingSlider_ != HitId::None) {
                const POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
                HandleSliderDrag(pt.x, true);
                draggingSlider_ = HitId::None;
                ReleaseCapture();
                if (deferredRefresh_) {
                    deferredRefresh_ = false;
                    RefreshFromRegistry();
                }
                return 0;
            }
            break;
        }

        case WM_CAPTURECHANGED:
            if (draggingSlider_ != HitId::None) {
                draggingSlider_ = HitId::None;
                if (hasUnsaved_) {
                    registry_.SaveNow();
                    hasUnsaved_ = false;
                }
                if (deferredRefresh_) {
                    deferredRefresh_ = false;
                    RefreshFromRegistry();
                }
            }
            return 0;

        case WM_MOUSEWHEEL: {
            POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
            ScreenToClient(hwnd_, &pt);
            const HitId hit = HitTest(pt);
            const SliderSpec* sp = FindSlider(hit);
            if (sp) {
                const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                const float dir = (delta > 0) ? 1.0f : -1.0f;
                const float nextVal = std::clamp(GetSliderValue(hit) + dir * sp->step, sp->minVal, sp->maxVal);
                SetSliderValue(hit, nextVal);
                ApplyCurrentParams(true, true);
                return 0;
            }
            break;
        }

        case WM_DPICHANGED: {
            dpi_ = LOWORD(wParam);
            CreateFonts();
            if (userListHwnd_ && fontBody_) {
                SendMessageW(userListHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
            }
            LayoutUserList();
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested) {
                SetWindowPos(hwnd_, nullptr,
                             suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            InvalidateRect(hwnd_, nullptr, TRUE);
            return 0;
        }

        case WM_TIMER:
            if (wParam == kMeterTimerId) {
                HandleMeterTimer();
                return 0;
            }
            break;

        case WM_CLOSE:
            if (hasUnsaved_) {
                registry_.SaveNow();
                hasUnsaved_ = false;
            }
            KillTimer(hwnd_, kMeterTimerId);
            ShowWindow(hwnd_, SW_HIDE);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace ts3ve
