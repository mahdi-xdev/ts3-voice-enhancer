#include "ui/SettingsWindow.h"

#include "common/Strings.h"
#include "common/Utf8.h"
#include "common/Win32Helpers.h"
#include "dsp/DspPresets.h"

#include <CommCtrl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ts3ve {

namespace {

constexpr const wchar_t* kWindowClassName = L"TS3VoiceEnhancerSettingsClass";
constexpr UINT_PTR kMeterTimerId = 101;
constexpr UINT kMeterIntervalMs = 50; // 20 Hz relaxed atomic meter polling

enum ControlId : int {
    kIdGlobalEnable = 1001,
    kIdGlobalBypass = 1002,
    kIdUserList     = 1003,
    kIdResetUser    = 1004,
    kIdRefresh      = 1005,
    kIdPresetCombo  = 1006,
    kIdChkEnabled   = 1007,
    kIdChkBypass    = 1008,
    kIdChkHpf       = 1009,
    kIdChkLpf       = 1010,
    kIdChkGate      = 1011,
    kIdChkAgc       = 1012,
    kIdChkLimiter   = 1013,
    kIdMeterStrip   = 1014,
    kIdSaveBtn      = 1015,
    kIdCloseBtn     = 1016,

    kIdSliderInputGain = 2001,
    kIdSliderHighPass  = 2002,
    kIdSliderDeMud     = 2003,
    kIdSliderClarity   = 2004,
    kIdSliderLowPass   = 2005,
    kIdSliderGateThr   = 2006,
    kIdSliderGateRed   = 2007,
    kIdSliderTargetRms = 2008,
    kIdSliderMaxBoost  = 2009,
    kIdSliderLimCeil   = 2010,
};

constexpr COLORREF kColorBg         = RGB(245, 247, 250);
constexpr COLORREF kColorCard       = RGB(255, 255, 255);
constexpr COLORREF kColorSelBg      = RGB(224, 237, 255);
constexpr COLORREF kColorBorder     = RGB(214, 220, 229);
constexpr COLORREF kColorText       = RGB(30, 35, 42);
constexpr COLORREF kColorMuted      = RGB(105, 114, 128);
constexpr COLORREF kColorAccent     = RGB(37, 99, 235);
constexpr COLORREF kColorMeterBg    = RGB(228, 232, 238);
constexpr COLORREF kColorMeterIn    = RGB(71, 130, 214);
constexpr COLORREF kColorMeterOut   = RGB(28, 163, 101);
constexpr COLORREF kColorMeterGr    = RGB(224, 132, 34);

float DbToMeterRatio(float db) noexcept {
    constexpr float kFloor = -60.0f;
    return std::clamp((db - kFloor) / (0.0f - kFloor), 0.0f, 1.0f);
}

WNDPROC g_origMeterProc = nullptr;
LRESULT CALLBACK MeterStripProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        // Forward painting to parent window's helper via custom message.
        HWND parent = GetParent(hwnd);
        if (parent) {
            SendMessageW(parent, WM_APP + 20, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(&rc));
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return CallWindowProcW(g_origMeterProc, hwnd, msg, wParam, lParam);
}

} // namespace

SettingsWindow::SettingsWindow(ClientRegistry& registry)
    : registry_(registry) {
    sliders_ = {
        { kIdSliderInputGain, L"Input Trim",       -120,  120,  0.1f,  L"dB" },
        { kIdSliderHighPass,  L"High-Pass",          40,  180,  1.0f,  L"Hz" },
        { kIdSliderDeMud,     L"De-Mud (280Hz)",    -80,   40,  0.1f,  L"dB" },
        { kIdSliderClarity,   L"Clarity (3.2kHz)",  -40,   80,  0.1f,  L"dB" },
        { kIdSliderLowPass,   L"Low-Pass",           40,  180, 100.0f, L"Hz" },
        { kIdSliderGateThr,   L"Gate Thresh",       -70,  -25,  1.0f,  L"dBFS" },
        { kIdSliderGateRed,   L"Gate Depth",        -36,    0,  1.0f,  L"dB" },
        { kIdSliderTargetRms, L"Target RMS",        -30,  -10,  1.0f,  L"dBFS" },
        { kIdSliderMaxBoost,  L"Max Boost",           0,   18,  1.0f,  L"dB" },
        { kIdSliderLimCeil,   L"Limiter Ceil",      -60,   -3,  0.1f,  L"dBFS" },
    };
}

SettingsWindow::~SettingsWindow() {
    Destroy();
}

bool SettingsWindow::Create(HINSTANCE instance) {
    if (hwnd_) {
        return true;
    }
    instance_ = instance;

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SettingsWindow::WindowProc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;
    bgBrush_ = CreateSolidBrush(kColorBg);
    wc.hbrBackground = bgBrush_;
    RegisterClassExW(&wc);

    dpi_ = win32::GetDpiForWindowSafe(nullptr);

    RECT wr{ 0, 0, S(860), S(620) };
    constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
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
        strings::kWindowTitle,
        kStyle,
        posX, posY, winW, winH,
        nullptr, nullptr, instance_, this);

    if (!hwnd_) {
        return false;
    }

    dpi_ = win32::GetDpiForWindowSafe(hwnd_);
    CreateFonts();
    BuildControls();
    RefreshFromRegistry();
    return true;
}

void SettingsWindow::Destroy() {
    if (hwnd_) {
        KillTimer(hwnd_, kMeterTimerId);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (instance_) {
        UnregisterClassW(kWindowClassName, instance_);
    }
    DestroyFonts();
    if (bgBrush_) {
        DeleteObject(bgBrush_);
        bgBrush_ = nullptr;
    }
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
    fontNormal_ = makeFont(9, FW_NORMAL);
    fontBold_   = makeFont(10, FW_SEMIBOLD);
    fontSmall_  = makeFont(8, FW_NORMAL);
}

void SettingsWindow::DestroyFonts() {
    if (fontNormal_) { DeleteObject(fontNormal_); fontNormal_ = nullptr; }
    if (fontBold_)   { DeleteObject(fontBold_);   fontBold_ = nullptr; }
    if (fontSmall_)  { DeleteObject(fontSmall_);  fontSmall_ = nullptr; }
}

void SettingsWindow::BuildControls() {
    auto setFont = [](HWND h, HFONT f) {
        if (h && f) {
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        }
    };

    // Header
    HWND titleHwnd = CreateWindowExW(0, L"STATIC", L"TS3 Voice Enhancer  (v1.0 • Native C++17 DSP)",
        WS_CHILD | WS_VISIBLE, S(16), S(10), S(420), S(24), hwnd_, nullptr, instance_, nullptr);
    setFont(titleHwnd, fontBold_);

    headerSubHwnd_ = CreateWindowExW(0, L"STATIC", L"Not connected to a TeamSpeak channel",
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, S(16), S(34), S(480), S(20), hwnd_, nullptr, instance_, nullptr);
    setFont(headerSubHwnd_, fontSmall_);

    globalEnableChk_ = CreateWindowExW(0, L"BUTTON", L"Enable Enhancement",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, S(518), S(18), S(155), S(26),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdGlobalEnable)), instance_, nullptr);
    setFont(globalEnableChk_, fontNormal_);

    globalBypassBtn_ = CreateWindowExW(0, L"BUTTON", L"A/B: ENHANCED",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(682), S(15), S(160), S(32),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdGlobalBypass)), instance_, nullptr);
    setFont(globalBypassBtn_, fontBold_);

    // Left column: Channel Users
    HWND listLabel = CreateWindowExW(0, L"STATIC", L"Channel Users  (★ = Saved UID Profile)",
        WS_CHILD | WS_VISIBLE, S(16), S(68), S(290), S(20), hwnd_, nullptr, instance_, nullptr);
    setFont(listLabel, fontBold_);

    userListHwnd_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        S(16), S(92), S(300), S(454),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdUserList)), instance_, nullptr);
    SendMessageW(userListHwnd_, LB_SETITEMHEIGHT, 0, S(54));
    setFont(userListHwnd_, fontNormal_);

    resetUserBtn_ = CreateWindowExW(0, L"BUTTON", L"Reset User to Global",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(16), S(556), S(178), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdResetUser)), instance_, nullptr);
    setFont(resetUserBtn_, fontNormal_);

    refreshBtn_ = CreateWindowExW(0, L"BUTTON", L"Refresh",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(204), S(556), S(112), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdRefresh)), instance_, nullptr);
    setFont(refreshBtn_, fontNormal_);

    HWND v11Hint = CreateWindowExW(0, L"STATIC", L"Outgoing mic DSP: planned for v1.1",
        WS_CHILD | WS_VISIBLE, S(16), S(592), S(300), S(18), hwnd_, nullptr, instance_, nullptr);
    setFont(v11Hint, fontSmall_);

    // Right column: Inspector
    const int rx = S(336);
    const int rw = S(506);

    inspectorTitleHwnd_ = CreateWindowExW(0, L"STATIC", L"Editing: Global Defaults",
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, rx, S(68), rw, S(22), hwnd_, nullptr, instance_, nullptr);
    setFont(inspectorTitleHwnd_, fontBold_);

    HWND presetLbl = CreateWindowExW(0, L"STATIC", L"Preset:",
        WS_CHILD | WS_VISIBLE, rx, S(100), S(56), S(20), hwnd_, nullptr, instance_, nullptr);
    setFont(presetLbl, fontNormal_);

    presetCombo_ = CreateWindowExW(0, L"COMBOBOX", nullptr,
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        rx + S(58), S(96), S(190), S(220),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPresetCombo)), instance_, nullptr);
    setFont(presetCombo_, fontNormal_);
    for (std::size_t i = 0; i < dsp::kPresetCount; ++i) {
        const auto p = static_cast<dsp::PresetId>(i);
        SendMessageW(presetCombo_, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(utf8::ToWide(dsp::PresetDisplayName(p)).c_str()));
    }

    chkEnabled_ = CreateWindowExW(0, L"BUTTON", L"Enabled",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, rx + S(270), S(98), S(92), S(22),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdChkEnabled)), instance_, nullptr);
    setFont(chkEnabled_, fontNormal_);

    chkBypass_ = CreateWindowExW(0, L"BUTTON", L"Bypass (A/B)",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, rx + S(372), S(98), S(124), S(22),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdChkBypass)), instance_, nullptr);
    setFont(chkBypass_, fontNormal_);

    // Stage toggles row
    const int ty = S(130);
    auto makeStageChk = [&](int id, const wchar_t* text, int x, int w) -> HWND {
        HWND h = CreateWindowExW(0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, x, ty, w, S(22),
            hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
        setFont(h, fontSmall_);
        return h;
    };
    chkHpf_     = makeStageChk(kIdChkHpf,     L"HPF",        rx,           S(62));
    chkLpf_     = makeStageChk(kIdChkLpf,     L"LPF",        rx + S(68),   S(62));
    chkGate_    = makeStageChk(kIdChkGate,    L"Noise Gate", rx + S(136),  S(102));
    chkAgc_     = makeStageChk(kIdChkAgc,     L"Auto-Level", rx + S(246),  S(104));
    chkLimiter_ = makeStageChk(kIdChkLimiter, L"Limiter",    rx + S(358),  S(92));

    // Sliders
    int sy = S(162);
    const int rowH = S(30);
    for (auto& spec : sliders_) {
        spec.labelHwnd = CreateWindowExW(0, L"STATIC", spec.label,
            WS_CHILD | WS_VISIBLE, rx, sy + S(4), S(124), S(20), hwnd_, nullptr, instance_, nullptr);
        setFont(spec.labelHwnd, fontNormal_);

        spec.trackHwnd = CreateWindowExW(0, TRACKBAR_CLASSW, nullptr,
            WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
            rx + S(128), sy, S(296), S(26),
            hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(spec.id)), instance_, nullptr);
        SendMessageW(spec.trackHwnd, TBM_SETRANGEMIN, FALSE, spec.minVal);
        SendMessageW(spec.trackHwnd, TBM_SETRANGEMAX, TRUE, spec.maxVal);

        spec.valueHwnd = CreateWindowExW(0, L"STATIC", L"0",
            WS_CHILD | WS_VISIBLE | SS_RIGHT, rx + S(428), sy + S(4), S(78), S(20),
            hwnd_, nullptr, instance_, nullptr);
        setFont(spec.valueHwnd, fontSmall_);
        sy += rowH;
    }

    // Live double-buffered meter panel
    meterBoxHwnd_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", nullptr,
        WS_CHILD | WS_VISIBLE, rx, S(472), rw, S(74),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdMeterStrip)), instance_, nullptr);
    g_origMeterProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(meterBoxHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&MeterStripProc)));

    // Footer buttons
    statusHwnd_ = CreateWindowExW(0, L"STATIC", L"Ready — live DSP active.",
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, rx, S(562), S(260), S(22), hwnd_, nullptr, instance_, nullptr);
    setFont(statusHwnd_, fontSmall_);

    saveBtn_ = CreateWindowExW(0, L"BUTTON", L"Save Settings",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, rx + S(270), S(556), S(122), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSaveBtn)), instance_, nullptr);
    setFont(saveBtn_, fontBold_);

    closeBtn_ = CreateWindowExW(0, L"BUTTON", L"Close",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rx + S(402), S(556), S(104), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCloseBtn)), instance_, nullptr);
    setFont(closeBtn_, fontNormal_);
}

void SettingsWindow::ShowAndFocus(const std::string& focusUid) {
    if (!hwnd_) {
        return;
    }
    RefreshFromRegistry();
    if (!focusUid.empty()) {
        PopulateUserList(focusUid);
        LoadInspectorFromSelection();
    }
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd_);
    SetTimer(hwnd_, kMeterTimerId, kMeterIntervalMs, nullptr);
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

    if (snapshot_.serverName.empty()) {
        SetWindowTextW(headerSubHwnd_, L"Not connected to a TeamSpeak channel");
    } else {
        std::wstring sub = utf8::ToWide(snapshot_.serverName);
        if (!snapshot_.channelName.empty()) {
            sub += L"  /  ";
            sub += utf8::ToWide(snapshot_.channelName);
        }
        SetWindowTextW(headerSubHwnd_, sub.c_str());
    }

    UpdateHeaderButtons();
    PopulateUserList(keepUid);
    LoadInspectorFromSelection();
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
    if (rows_.empty()) {
        selectedRow_ = 0;
        return;
    }
    if (selectedRow_ < 0 || static_cast<std::size_t>(selectedRow_) >= rows_.size()) {
        selectedRow_ = 0;
    }

    const auto& row = rows_[static_cast<std::size_t>(selectedRow_)];
    if (row.isGlobal) {
        editingParams_ = snapshot_.defaultParams;
        SetWindowTextW(inspectorTitleHwnd_, L"Editing: Global Defaults");
        EnableWindow(resetUserBtn_, FALSE);
        selectedMeters_ = dsp::MeterSnapshot{};
    } else {
        std::wstring title = L"Editing: ";
        title += utf8::ToWide(row.nickname);
        title += row.hasSavedProfile ? L"  (\u2605 Saved Profile)" : L"  (Inheriting Global)";
        SetWindowTextW(inspectorTitleHwnd_, title.c_str());
        EnableWindow(resetUserBtn_, row.hasSavedProfile ? TRUE : FALSE);

        editingParams_ = snapshot_.defaultParams;
        for (const auto& cv : snapshot_.clients) {
            if (cv.uid == row.uid) {
                editingParams_ = cv.activeParams;
                selectedMeters_ = cv.meters;
                break;
            }
        }
    }

    UpdateInspectorControls(editingParams_);
    if (meterBoxHwnd_) {
        InvalidateRect(meterBoxHwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::UpdateHeaderButtons() {
    updatingControls_ = true;
    SendMessageW(globalEnableChk_, BM_SETCHECK, snapshot_.globalEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SetWindowTextW(globalBypassBtn_, snapshot_.globalBypass ? L"A/B: BYPASSED" : L"A/B: ENHANCED");
    updatingControls_ = false;
}

void SettingsWindow::UpdateInspectorControls(const dsp::EnhancerParams& p) {
    updatingControls_ = true;

    SendMessageW(presetCombo_, CB_SETCURSEL, static_cast<int>(p.preset), 0);
    SendMessageW(chkEnabled_, BM_SETCHECK, p.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkBypass_,  BM_SETCHECK, p.bypass  ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkHpf_,     BM_SETCHECK, p.hpfEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkLpf_,     BM_SETCHECK, p.lpfEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkGate_,    BM_SETCHECK, p.gateEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkAgc_,     BM_SETCHECK, p.autoLevelEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkLimiter_, BM_SETCHECK, p.limiterEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    const float rawValues[] = {
        p.inputGainDb / 0.1f,
        p.highPassHz,
        p.deMudGainDb / 0.1f,
        p.clarityGainDb / 0.1f,
        p.lowPassHz / 100.0f,
        p.gateThresholdDbfs,
        p.gateReductionDb,
        p.targetRmsDbfs,
        p.maxBoostDb,
        p.limiterCeilingDbfs / 0.1f,
    };
    for (std::size_t i = 0; i < sliders_.size(); ++i) {
        const int pos = std::clamp(static_cast<int>(std::lround(rawValues[i])),
                                   sliders_[i].minVal, sliders_[i].maxVal);
        SendMessageW(sliders_[i].trackHwnd, TBM_SETPOS, TRUE, pos);
        UpdateSliderValueText(i, pos);
    }

    updatingControls_ = false;
}

void SettingsWindow::UpdateSliderValueText(std::size_t index, int rawPos) {
    const auto& spec = sliders_[index];
    const float val = static_cast<float>(rawPos) * spec.scale;
    wchar_t buf[48];
    if (spec.scale < 0.9f) {
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%+.1f %s", val, spec.unit);
        if (spec.id == kIdSliderLimCeil) {
            std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%.1f %s", val, spec.unit);
        }
    } else if (spec.id == kIdSliderLowPass && val >= 1000.0f) {
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%.1f kHz", val / 1000.0f);
    } else {
        std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%.0f %s", val, spec.unit);
    }
    SetWindowTextW(spec.valueHwnd, buf);
}

dsp::EnhancerParams SettingsWindow::ReadParamsFromControls(dsp::PresetId presetOverride) const {
    dsp::EnhancerParams p{};
    p.preset = presetOverride;
    p.enabled = (SendMessageW(chkEnabled_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.bypass  = (SendMessageW(chkBypass_,  BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.hpfEnabled = (SendMessageW(chkHpf_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.lpfEnabled = (SendMessageW(chkLpf_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.gateEnabled = (SendMessageW(chkGate_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.autoLevelEnabled = (SendMessageW(chkAgc_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.limiterEnabled = (SendMessageW(chkLimiter_, BM_GETCHECK, 0, 0) == BST_CHECKED);

    auto getVal = [&](std::size_t idx) -> float {
        const int pos = static_cast<int>(SendMessageW(sliders_[idx].trackHwnd, TBM_GETPOS, 0, 0));
        return static_cast<float>(pos) * sliders_[idx].scale;
    };

    p.inputGainDb        = getVal(0);
    p.highPassHz         = getVal(1);
    p.deMudGainDb        = getVal(2);
    p.clarityGainDb      = getVal(3);
    p.lowPassHz          = getVal(4);
    p.gateThresholdDbfs  = getVal(5);
    p.gateReductionDb    = getVal(6);
    p.targetRmsDbfs      = getVal(7);
    p.maxBoostDb         = getVal(8);
    p.limiterCeilingDbfs = getVal(9);

    dsp::ClampEnhancerParams(p);
    return p;
}

void SettingsWindow::ApplyCurrentParams(bool persist, bool forceCustomPreset) {
    if (updatingControls_ || rows_.empty()) {
        return;
    }

    int comboIdx = static_cast<int>(SendMessageW(presetCombo_, CB_GETCURSEL, 0, 0));
    dsp::PresetId preset = (comboIdx >= 0 && comboIdx < static_cast<int>(dsp::kPresetCount))
        ? static_cast<dsp::PresetId>(comboIdx)
        : dsp::PresetId::Custom;

    if (forceCustomPreset) {
        preset = dsp::PresetId::Custom;
        updatingControls_ = true;
        SendMessageW(presetCombo_, CB_SETCURSEL, static_cast<int>(dsp::PresetId::Custom), 0);
        updatingControls_ = false;
    }

    editingParams_ = ReadParamsFromControls(preset);
    auto& row = rows_[static_cast<std::size_t>(selectedRow_)];
    row.preset = editingParams_.preset;
    row.enabled = editingParams_.enabled;
    row.bypass = editingParams_.bypass;

    if (row.isGlobal) {
        registry_.UpdateDefaultParams(editingParams_, persist);
    } else {
        row.hasSavedProfile = true;
        registry_.UpdateUserProfile(row.uid, row.nickname, editingParams_, persist);
    }

    hasUnsaved_ = !persist;
    UpdateStatusText(persist ? L"Saved to settings.json (live)." : L"Live preview — release slider to save.");
    InvalidateRect(userListHwnd_, nullptr, FALSE);
}

void SettingsWindow::UpdateStatusText(const wchar_t* text) {
    if (statusHwnd_) {
        SetWindowTextW(statusHwnd_, text);
    }
}

void SettingsWindow::HandleMeterTimer() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) {
        return;
    }
    std::vector<int> slots;
    slots.reserve(rows_.size());
    for (const auto& r : rows_) {
        if (!r.isGlobal && r.slotIndex >= 0) {
            slots.push_back(r.slotIndex);
        }
    }
    if (slots.empty()) {
        return;
    }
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
    InvalidateRect(userListHwnd_, nullptr, FALSE);
    if (meterBoxHwnd_) {
        InvalidateRect(meterBoxHwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::FillMeterBar(HDC hdc, const RECT& rc, float ratio, COLORREF fg, COLORREF bg) {
    HBRUSH bgBr = CreateSolidBrush(bg);
    FillRect(hdc, &rc, bgBr);
    DeleteObject(bgBr);

    const int w = static_cast<int>(std::lround(static_cast<float>(rc.right - rc.left) * std::clamp(ratio, 0.0f, 1.0f)));
    if (w > 0) {
        RECT fill{ rc.left, rc.top, rc.left + w, rc.bottom };
        HBRUSH fgBr = CreateSolidBrush(fg);
        FillRect(hdc, &fill, fgBr);
        DeleteObject(fgBr);
    }
}

void SettingsWindow::DrawListItem(const DRAWITEMSTRUCT* dis) {
    if (!dis || dis->itemID == static_cast<UINT>(-1) || dis->itemID >= rows_.size()) {
        return;
    }

    const auto& row = rows_[dis->itemID];
    const RECT rc = dis->rcItem;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;

    // Offscreen double buffer for flicker-free 20 Hz updates.
    HDC memDc = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, bmp);

    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    HBRUSH bg = CreateSolidBrush(selected ? kColorSelBg : kColorCard);
    RECT local{ 0, 0, w, h };
    FillRect(memDc, &local, bg);
    DeleteObject(bg);

    // Subtle bottom divider.
    HPEN pen = CreatePen(PS_SOLID, 1, kColorBorder);
    HGDIOBJ oldPen = SelectObject(memDc, pen);
    MoveToEx(memDc, 0, h - 1, nullptr);
    LineTo(memDc, w, h - 1);
    SelectObject(memDc, oldPen);
    DeleteObject(pen);

    SetBkMode(memDc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(memDc, fontBold_);

    std::wstring label;
    if (row.isGlobal) {
        label = L"\u2605 Global Defaults";
    } else {
        if (row.hasSavedProfile) {
            label = L"\u2605 ";
        }
        label += utf8::TruncateWide(utf8::ToWide(row.nickname), 26);
    }
    SetTextColor(memDc, selected ? kColorAccent : kColorText);
    RECT nameRc{ S(10), S(6), w - S(90), S(26) };
    DrawTextW(memDc, label.c_str(), -1, &nameRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Right badge: Preset / Bypass
    SelectObject(memDc, fontSmall_);
    std::wstring badge;
    if (!row.enabled) {
        badge = L"Off";
    } else if (row.bypass) {
        badge = L"Bypass";
    } else if (!row.isGlobal && !row.hasSavedProfile) {
        badge = L"Global";
    } else {
        badge = utf8::ToWide(dsp::PresetDisplayName(row.preset));
    }
    SetTextColor(memDc, (!row.enabled || row.bypass) ? kColorMeterGr : kColorMuted);
    RECT badgeRc{ w - S(88), S(6), w - S(8), S(26) };
    DrawTextW(memDc, badge.c_str(), -1, &badgeRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    if (row.isGlobal) {
        SetTextColor(memDc, kColorMuted);
        RECT descRc{ S(10), S(29), w - S(10), S(46) };
        DrawTextW(memDc, L"Baseline applied to users without a custom profile", -1, &descRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        // Mini IN / OUT RMS bars
        const int barLeft = S(10);
        const int barRight = w - S(10);
        RECT inRc{ barLeft, S(31), barRight, S(38) };
        RECT outRc{ barLeft, S(41), barRight, S(48) };
        FillMeterBar(memDc, inRc, DbToMeterRatio(row.meters.inputRmsDb), kColorMeterIn, kColorMeterBg);
        FillMeterBar(memDc, outRc, DbToMeterRatio(row.meters.outputRmsDb), kColorMeterOut, kColorMeterBg);
    }

    SelectObject(memDc, oldFont);
    BitBlt(dis->hDC, rc.left, rc.top, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDc);
}

void SettingsWindow::DrawMeterStrip(HDC hdc, const RECT& rc) {
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        return;
    }

    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, bmp);

    (void)rc;
    HBRUSH bg = CreateSolidBrush(kColorCard);
    RECT local{ 0, 0, w, h };
    FillRect(memDc, &local, bg);
    DeleteObject(bg);

    SetBkMode(memDc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(memDc, fontSmall_);

    auto drawRow = [&](const wchar_t* tag, int y, float ratio, COLORREF color, const wchar_t* readout) {
        SetTextColor(memDc, kColorMuted);
        RECT lbl{ S(10), y, S(50), y + S(15) };
        DrawTextW(memDc, tag, -1, &lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        RECT bar{ S(52), y + S(3), w - S(94), y + S(12) };
        FillMeterBar(memDc, bar, ratio, color, kColorMeterBg);

        SetTextColor(memDc, kColorText);
        RECT val{ w - S(88), y, w - S(10), y + S(15) };
        DrawTextW(memDc, readout, -1, &val, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    };

    wchar_t inTxt[32], outTxt[32], grTxt[32], extraTxt[96];
    std::swprintf(inTxt,  32, L"%.1f dB", selectedMeters_.inputRmsDb);
    std::swprintf(outTxt, 32, L"%.1f dB", selectedMeters_.outputRmsDb);
    std::swprintf(grTxt,  32, L"%.1f dB", selectedMeters_.gainReductionDb);
    std::swprintf(extraTxt, 96, L"Auto-Level: %+.1f dB   |   Noise Gate: %.1f dB",
                  selectedMeters_.autoLevelGainDb, selectedMeters_.gateAttenuationDb);

    drawRow(L"IN",  S(6),  DbToMeterRatio(selectedMeters_.inputRmsDb),  kColorMeterIn,  inTxt);
    drawRow(L"OUT", S(23), DbToMeterRatio(selectedMeters_.outputRmsDb), kColorMeterOut, outTxt);

    const float grRatio = std::clamp(std::abs(selectedMeters_.gainReductionDb) / 24.0f, 0.0f, 1.0f);
    drawRow(L"GR",  S(40), grRatio, kColorMeterGr, grTxt);

    SetTextColor(memDc, kColorMuted);
    RECT extraRc{ S(10), S(56), w - S(10), S(71) };
    DrawTextW(memDc, extraTxt, -1, &extraRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(memDc, oldFont);
    BitBlt(hdc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDc);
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
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdc, kColorBg);
            SetTextColor(hdc, kColorText);
            return reinterpret_cast<LRESULT>(bgBrush_);
        }

        case WM_APP + 20: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            const auto* rc = reinterpret_cast<const RECT*>(lParam);
            if (hdc && rc) {
                DrawMeterStrip(hdc, *rc);
            }
            return 0;
        }

        case WM_DRAWITEM: {
            const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            if (dis && dis->CtlID == kIdUserList) {
                DrawListItem(dis);
                return TRUE;
            }
            break;
        }

        case WM_TIMER:
            if (wParam == kMeterTimerId) {
                HandleMeterTimer();
                return 0;
            }
            break;

        case WM_HSCROLL: {
            HWND target = reinterpret_cast<HWND>(lParam);
            for (std::size_t i = 0; i < sliders_.size(); ++i) {
                if (sliders_[i].trackHwnd == target) {
                    const int pos = static_cast<int>(SendMessageW(target, TBM_GETPOS, 0, 0));
                    UpdateSliderValueText(i, pos);
                    const bool done = (LOWORD(wParam) == TB_ENDTRACK || LOWORD(wParam) == TB_THUMBPOSITION);
                    ApplyCurrentParams(done, true);
                    return 0;
                }
            }
            break;
        }

        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);

            if (id == kIdUserList && code == LBN_SELCHANGE) {
                selectedRow_ = static_cast<int>(SendMessageW(userListHwnd_, LB_GETCURSEL, 0, 0));
                LoadInspectorFromSelection();
                return 0;
            }

            if (id == kIdPresetCombo && code == CBN_SELCHANGE && !updatingControls_) {
                const int sel = static_cast<int>(SendMessageW(presetCombo_, CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel < static_cast<int>(dsp::kPresetCount)) {
                    const auto preset = static_cast<dsp::PresetId>(sel);
                    if (preset != dsp::PresetId::Custom) {
                        editingParams_ = dsp::GetPresetParams(preset);
                        UpdateInspectorControls(editingParams_);
                    }
                    ApplyCurrentParams(true, false);
                }
                return 0;
            }

            if (code == BN_CLICKED && !updatingControls_) {
                switch (id) {
                    case kIdGlobalEnable: {
                        const bool en = (SendMessageW(globalEnableChk_, BM_GETCHECK, 0, 0) == BST_CHECKED);
                        registry_.SetGlobalState(en, snapshot_.globalBypass, true);
                        snapshot_.globalEnabled = en;
                        UpdateStatusText(en ? L"Enhancement enabled." : L"Enhancement paused.");
                        return 0;
                    }
                    case kIdGlobalBypass:
                        registry_.ToggleGlobalBypass();
                        snapshot_.globalBypass = !snapshot_.globalBypass;
                        UpdateHeaderButtons();
                        UpdateStatusText(snapshot_.globalBypass ? L"A/B Bypass ON (dry audio)." : L"A/B Bypass OFF (enhanced audio).");
                        return 0;
                    case kIdRefresh:
                        RefreshFromRegistry();
                        UpdateStatusText(L"Channel list refreshed.");
                        return 0;
                    case kIdResetUser:
                        if (selectedRow_ > 0 && static_cast<std::size_t>(selectedRow_) < rows_.size()) {
                            registry_.ResetUserProfile(rows_[static_cast<std::size_t>(selectedRow_)].uid, true);
                            RefreshFromRegistry();
                            UpdateStatusText(L"User profile reset to Global Defaults.");
                        }
                        return 0;
                    case kIdChkEnabled:
                    case kIdChkBypass:
                    case kIdChkHpf:
                    case kIdChkLpf:
                    case kIdChkGate:
                    case kIdChkAgc:
                    case kIdChkLimiter:
                        ApplyCurrentParams(true, true);
                        return 0;
                    case kIdSaveBtn: {
                        std::string err;
                        if (registry_.SaveNow(&err)) {
                            hasUnsaved_ = false;
                            UpdateStatusText(L"All settings saved.");
                        } else {
                            UpdateStatusText(L"Save failed (check log).");
                        }
                        return 0;
                    }
                    case kIdCloseBtn:
                        SendMessageW(hwnd_, WM_CLOSE, 0, 0);
                        return 0;
                    default:
                        break;
                }
            }
            break;
        }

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
