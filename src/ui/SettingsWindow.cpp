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
    kIdModeIncoming = 1003,
    kIdModeMic      = 1004,
    kIdUserList     = 1005,
    kIdResetUser    = 1006,
    kIdRefresh      = 1007,
    kIdMicCalibrate = 1008,
    kIdPresetCombo  = 1009,
    kIdChkEnabled   = 1010,
    kIdChkBypass    = 1011,
    kIdChkHpf       = 1012,
    kIdChkDenoise   = 1013,
    kIdChkGate      = 1014,
    kIdChkLpf       = 1015,
    kIdChkDeEsser   = 1016,
    kIdChkAgc       = 1017,
    kIdChkComp      = 1018,
    kIdChkLimiter   = 1019,
    kIdMeterStrip   = 1020,
    kIdSaveBtn      = 1021,
    kIdCloseBtn     = 1022,

    kIdSliderInputGain = 2001,
    kIdSliderHighPass  = 2002,
    kIdSliderWarmth    = 2003,
    kIdSliderDeMud     = 2004,
    kIdSliderClarity   = 2005,
    kIdSliderLowPass   = 2006,
    kIdSliderDenoise   = 2007,
    kIdSliderGateThr   = 2008,
    kIdSliderGateRed   = 2009,
    kIdSliderDeEssThr  = 2010,
    kIdSliderTargetRms = 2011,
    kIdSliderCompThr   = 2012,
    kIdSliderCompRatio = 2013,
    kIdSliderLimCeil   = 2014,
};

constexpr COLORREF kColorBg       = RGB(244, 246, 250);
constexpr COLORREF kColorCard     = RGB(255, 255, 255);
constexpr COLORREF kColorSelBg    = RGB(224, 237, 255);
constexpr COLORREF kColorBorder   = RGB(212, 219, 229);
constexpr COLORREF kColorText     = RGB(28, 34, 42);
constexpr COLORREF kColorMuted    = RGB(102, 112, 126);
constexpr COLORREF kColorAccent   = RGB(37, 99, 235);
constexpr COLORREF kColorMeterBg  = RGB(227, 231, 238);
constexpr COLORREF kColorMeterIn  = RGB(66, 128, 212);
constexpr COLORREF kColorMeterOut = RGB(26, 161, 100);
constexpr COLORREF kColorMeterNr  = RGB(14, 152, 178);
constexpr COLORREF kColorMeterGr  = RGB(222, 128, 30);

float DbToMeterRatio(float db) noexcept {
    constexpr float kFloor = -60.0f;
    return std::clamp((db - kFloor) / (0.0f - kFloor), 0.0f, 1.0f);
}

LRESULT CALLBACK MeterStripProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        HWND parent = GetParent(hwnd);
        if (parent) {
            SendMessageW(parent, SettingsWindow::kMsgPaintMeters,
                         reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(&rc));
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    auto origProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return origProc ? CallWindowProcW(origProc, hwnd, msg, wParam, lParam)
                    : DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

SettingsWindow::SettingsWindow(ClientRegistry& registry)
    : registry_(registry) {
    // Two balanced columns of 7 sliders = 14 studio DSP controls.
    sliders_ = {
        // Left column: Tone & Noise Cleanup
        { kIdSliderInputGain, L"Input Trim",    -120,  120,  0.1f,   L"dB" },
        { kIdSliderHighPass,  L"High-Pass",       40,  180,  1.0f,   L"Hz" },
        { kIdSliderWarmth,    L"Warmth 130Hz",   -40,   60,  0.1f,   L"dB" },
        { kIdSliderDeMud,     L"De-Mud 280Hz",   -80,   40,  0.1f,   L"dB" },
        { kIdSliderClarity,   L"Clarity 3.2k",   -40,   80,  0.1f,   L"dB" },
        { kIdSliderLowPass,   L"Low-Pass",        40,  180, 100.0f,  L"Hz" },
        { kIdSliderDenoise,   L"Denoise",          0,  100,  1.0f,   L"%" },
        // Right column: Dynamics & Ceiling
        { kIdSliderGateThr,   L"Gate Thresh",    -70,  -25,  1.0f,   L"dBFS" },
        { kIdSliderGateRed,   L"Gate Depth",     -36,    0,  1.0f,   L"dB" },
        { kIdSliderDeEssThr,  L"De-Ess Thr",     -45,  -10,  1.0f,   L"dBFS" },
        { kIdSliderTargetRms, L"Target RMS",     -30,  -10,  1.0f,   L"dBFS" },
        { kIdSliderCompThr,   L"Comp Thresh",    -40,   -4,  1.0f,   L"dBFS" },
        { kIdSliderCompRatio, L"Comp Ratio",      10,  100,  0.1f,   L":1" },
        { kIdSliderLimCeil,   L"Limiter Ceil",   -60,   -3,  0.1f,   L"dBFS" },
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
    icc.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SettingsWindow::WindowProc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;
    bgBrush_ = CreateSolidBrush(kColorBg);
    cardBrush_ = CreateSolidBrush(kColorCard);
    wc.hbrBackground = bgBrush_;
    if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
        classRegistered_ = true;
    }

    const unsigned int initialDpi = win32::GetDpiForWindowSafe(nullptr);
    dpi_ = initialDpi;

    RECT wr{ 0, 0, S(960), S(620) };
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
        L"TS3 Voice Enhancer — Studio Console",
        kStyle,
        posX, posY, winW, winH,
        nullptr, nullptr, instance_, this);

    if (!hwnd_) {
        Destroy();
        return false;
    }

    dpi_ = win32::GetDpiForWindowSafe(hwnd_);
    if (dpi_ != initialDpi) {
        RECT adjusted{ 0, 0, S(960), S(620) };
        AdjustWindowRect(&adjusted, kStyle, FALSE);
        SetWindowPos(hwnd_, nullptr, 0, 0,
                     adjusted.right - adjusted.left,
                     adjusted.bottom - adjusted.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    CreateFonts();
    BuildControls();
    RefreshFromRegistry();
    SwitchMode(ViewMode::IncomingUsers);
    return true;
}

void SettingsWindow::Destroy() {
    if (meterBoxHwnd_) {
        const LONG_PTR prevProc = GetWindowLongPtrW(meterBoxHwnd_, GWLP_USERDATA);
        if (prevProc != 0) {
            SetWindowLongPtrW(meterBoxHwnd_, GWLP_WNDPROC, prevProc);
        }
        meterBoxHwnd_ = nullptr;
    }
    if (hwnd_) {
        HWND toDestroy = hwnd_;
        hwnd_ = nullptr;
        KillTimer(toDestroy, kMeterTimerId);
        DestroyWindow(toDestroy);
    }
    if (classRegistered_ && instance_) {
        UnregisterClassW(kWindowClassName, instance_);
        classRegistered_ = false;
    }
    DestroyFonts();
    if (bgBrush_)   { DeleteObject(bgBrush_);   bgBrush_ = nullptr; }
    if (cardBrush_) { DeleteObject(cardBrush_); cardBrush_ = nullptr; }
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
    HWND titleHwnd = CreateWindowExW(0, L"STATIC", L"TS3 Voice Enhancer  (v1.1 \u2022 Native C++17 Studio DSP)",
        WS_CHILD | WS_VISIBLE, S(16), S(10), S(480), S(24), hwnd_, nullptr, instance_, nullptr);
    setFont(titleHwnd, fontBold_);

    headerSubHwnd_ = CreateWindowExW(0, L"STATIC", L"Not connected to a TeamSpeak channel",
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, S(16), S(33), S(540), S(18), hwnd_, nullptr, instance_, nullptr);
    setFont(headerSubHwnd_, fontSmall_);

    globalEnableChk_ = CreateWindowExW(0, L"BUTTON", L"Enable Incoming",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, S(616), S(18), S(146), S(26),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdGlobalEnable)), instance_, nullptr);
    setFont(globalEnableChk_, fontNormal_);

    globalBypassBtn_ = CreateWindowExW(0, L"BUTTON", L"A/B: ENHANCED",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(770), S(14), S(174), S(32),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdGlobalBypass)), instance_, nullptr);
    setFont(globalBypassBtn_, fontBold_);

    // Mode switcher bar
    modeIncomingBtn_ = CreateWindowExW(0, L"BUTTON", L"[ Incoming Users ]",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(16), S(60), S(146), S(28),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdModeIncoming)), instance_, nullptr);
    setFont(modeIncomingBtn_, fontBold_);

    modeMicBtn_ = CreateWindowExW(0, L"BUTTON", L"My Microphone",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(168), S(60), S(148), S(28),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdModeMic)), instance_, nullptr);
    setFont(modeMicBtn_, fontNormal_);

    // Left panel: Incoming Users
    listLabelHwnd_ = CreateWindowExW(0, L"STATIC", L"Channel Users  (\u2605 = Saved UID)",
        WS_CHILD | WS_VISIBLE, S(16), S(96), S(296), S(18), hwnd_, nullptr, instance_, nullptr);
    setFont(listLabelHwnd_, fontBold_);

    userListHwnd_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        S(16), S(118), S(300), S(434),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdUserList)), instance_, nullptr);
    SendMessageW(userListHwnd_, LB_SETITEMHEIGHT, 0, S(54));
    setFont(userListHwnd_, fontNormal_);

    resetUserBtn_ = CreateWindowExW(0, L"BUTTON", L"Reset User to Global",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(16), S(562), S(182), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdResetUser)), instance_, nullptr);
    setFont(resetUserBtn_, fontNormal_);

    refreshBtn_ = CreateWindowExW(0, L"BUTTON", L"Refresh",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(206), S(562), S(110), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdRefresh)), instance_, nullptr);
    setFont(refreshBtn_, fontNormal_);

    // Left panel: My Microphone card (hidden initially)
    micCardTitleHwnd_ = CreateWindowExW(0, L"STATIC", L"My Microphone  (Outgoing Capture)",
        WS_CHILD, S(16), S(96), S(300), S(22), hwnd_, nullptr, instance_, nullptr);
    setFont(micCardTitleHwnd_, fontBold_);

    micTipHwnd_ = CreateWindowExW(0, L"STATIC",
        L"Studio Setup Tip:\r\n\r\n"
        L"TeamSpeak runs this hook AFTER its built-in capture preprocessors.\r\n\r\n"
        L"For clean studio speech without artifacts:\r\n"
        L"  1. Open Tools -> Options -> Capture\r\n"
        L"  2. Disable Noise Suppression\r\n"
        L"  3. Disable Automatic Gain Control (AGC)\r\n"
        L"  4. Click 'Calibrate Room Noise' below\r\n"
        L"     and stay silent for 2 seconds\r\n"
        L"  5. Turn on 'Enabled' on the right panel\r\n\r\n"
        L"Tip: Use the Broadcast preset as your\r\n"
        L"starting point for warm, clear voice.",
        WS_CHILD, S(22), S(128), S(288), S(290), hwnd_, nullptr, instance_, nullptr);
    setFont(micTipHwnd_, fontNormal_);

    micFloorHwnd_ = CreateWindowExW(0, L"STATIC", L"Noise Floor: -- dBFS   |   Status: OFF",
        WS_CHILD, S(22), S(428), S(288), S(24), hwnd_, nullptr, instance_, nullptr);
    setFont(micFloorHwnd_, fontBold_);

    micCalibBtn_ = CreateWindowExW(0, L"BUTTON", L"Calibrate Room Noise (2s)",
        WS_CHILD | BS_PUSHBUTTON, S(16), S(462), S(300), S(34),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdMicCalibrate)), instance_, nullptr);
    setFont(micCalibBtn_, fontBold_);

    // Right panel: shared studio inspector
    const int rx = S(334);
    const int rw = S(610);

    inspectorTitleHwnd_ = CreateWindowExW(0, L"STATIC", L"Editing: Global Defaults",
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, rx, S(64), rw, S(22), hwnd_, nullptr, instance_, nullptr);
    setFont(inspectorTitleHwnd_, fontBold_);

    HWND presetLbl = CreateWindowExW(0, L"STATIC", L"Preset:",
        WS_CHILD | WS_VISIBLE, rx, S(96), S(54), S(20), hwnd_, nullptr, instance_, nullptr);
    setFont(presetLbl, fontNormal_);

    presetCombo_ = CreateWindowExW(0, L"COMBOBOX", nullptr,
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        rx + S(56), S(92), S(210), S(260),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPresetCombo)), instance_, nullptr);
    setFont(presetCombo_, fontNormal_);
    for (std::size_t i = 0; i < dsp::kPresetCount; ++i) {
        const auto p = static_cast<dsp::PresetId>(i);
        SendMessageW(presetCombo_, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(utf8::ToWide(dsp::PresetDisplayName(p)).c_str()));
    }

    chkEnabled_ = CreateWindowExW(0, L"BUTTON", L"Enabled",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, rx + S(290), S(94), S(96), S(22),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdChkEnabled)), instance_, nullptr);
    setFont(chkEnabled_, fontNormal_);

    chkBypass_ = CreateWindowExW(0, L"BUTTON", L"Bypass (A/B)",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, rx + S(396), S(94), S(130), S(22),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdChkBypass)), instance_, nullptr);
    setFont(chkBypass_, fontNormal_);

    // Stage toggles row (8 compact checkboxes)
    const int ty = S(128);
    auto makeChk = [&](int id, const wchar_t* text, int x, int w) -> HWND {
        HWND h = CreateWindowExW(0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, x, ty, w, S(22),
            hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
        setFont(h, fontSmall_);
        return h;
    };
    chkHpf_     = makeChk(kIdChkHpf,     L"HPF",      rx,           S(56));
    chkDenoise_ = makeChk(kIdChkDenoise, L"Denoise",  rx + S(58),   S(78));
    chkGate_    = makeChk(kIdChkGate,    L"Gate",     rx + S(138),  S(58));
    chkLpf_     = makeChk(kIdChkLpf,     L"LPF",      rx + S(198),  S(54));
    chkDeEsser_ = makeChk(kIdChkDeEsser, L"De-Esser", rx + S(254),  S(80));
    chkAgc_     = makeChk(kIdChkAgc,     L"Auto-Lvl", rx + S(336),  S(80));
    chkComp_    = makeChk(kIdChkComp,    L"Comp",     rx + S(418),  S(64));
    chkLimiter_ = makeChk(kIdChkLimiter, L"Limiter",  rx + S(484),  S(76));

    // Two-column studio slider deck (7 rows x 2 cols = 14 sliders)
    const int colW = S(296);
    const int colGap = S(18);
    const int rowStart = S(162);
    const int rowStep = S(40);

    for (std::size_t i = 0; i < sliders_.size(); ++i) {
        auto& spec = sliders_[i];
        const int col = static_cast<int>(i / 7);
        const int row = static_cast<int>(i % 7);
        const int x0 = rx + col * (colW + colGap);
        const int y0 = rowStart + row * rowStep;

        spec.labelHwnd = CreateWindowExW(0, L"STATIC", spec.label,
            WS_CHILD | WS_VISIBLE, x0, y0, S(140), S(16), hwnd_, nullptr, instance_, nullptr);
        setFont(spec.labelHwnd, fontSmall_);

        spec.valueHwnd = CreateWindowExW(0, L"STATIC", L"0",
            WS_CHILD | WS_VISIBLE | SS_RIGHT, x0 + colW - S(92), y0, S(92), S(16),
            hwnd_, nullptr, instance_, nullptr);
        setFont(spec.valueHwnd, fontSmall_);

        spec.trackHwnd = CreateWindowExW(0, TRACKBAR_CLASSW, nullptr,
            WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
            x0, y0 + S(16), colW, S(22),
            hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(spec.id)), instance_, nullptr);
        SendMessageW(spec.trackHwnd, TBM_SETRANGEMIN, FALSE, spec.minVal);
        SendMessageW(spec.trackHwnd, TBM_SETRANGEMAX, TRUE, spec.maxVal);
    }

    // Live double-buffered studio meter strip
    meterBoxHwnd_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", nullptr,
        WS_CHILD | WS_VISIBLE, rx, S(452), rw, S(98),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdMeterStrip)), instance_, nullptr);
    const LONG_PTR prevMeterProc = SetWindowLongPtrW(
        meterBoxHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&MeterStripProc));
    SetWindowLongPtrW(meterBoxHwnd_, GWLP_USERDATA, prevMeterProc);

    // Footer
    statusHwnd_ = CreateWindowExW(0, L"STATIC", L"Ready — live DSP active.",
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, rx, S(568), S(350), S(20), hwnd_, nullptr, instance_, nullptr);
    setFont(statusHwnd_, fontSmall_);

    saveBtn_ = CreateWindowExW(0, L"BUTTON", L"Save Settings",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, rx + S(364), S(562), S(130), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSaveBtn)), instance_, nullptr);
    setFont(saveBtn_, fontBold_);

    closeBtn_ = CreateWindowExW(0, L"BUTTON", L"Close",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rx + S(502), S(562), S(108), S(30),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCloseBtn)), instance_, nullptr);
    setFont(closeBtn_, fontNormal_);
}

void SettingsWindow::SwitchMode(ViewMode mode) {
    mode_ = mode;
    const bool incoming = (mode == ViewMode::IncomingUsers);

    SetWindowTextW(modeIncomingBtn_, incoming ? L"[ Incoming Users ]" : L"Incoming Users");
    SetWindowTextW(modeMicBtn_,      incoming ? L"My Microphone"      : L"[ My Microphone ]");
    SendMessageW(modeIncomingBtn_, WM_SETFONT, reinterpret_cast<WPARAM>(incoming ? fontBold_ : fontNormal_), TRUE);
    SendMessageW(modeMicBtn_,      WM_SETFONT, reinterpret_cast<WPARAM>(incoming ? fontNormal_ : fontBold_), TRUE);

    ShowWindow(listLabelHwnd_, incoming ? SW_SHOW : SW_HIDE);
    ShowWindow(userListHwnd_,  incoming ? SW_SHOW : SW_HIDE);
    ShowWindow(resetUserBtn_,  incoming ? SW_SHOW : SW_HIDE);
    ShowWindow(refreshBtn_,    incoming ? SW_SHOW : SW_HIDE);

    ShowWindow(micCardTitleHwnd_, incoming ? SW_HIDE : SW_SHOW);
    ShowWindow(micTipHwnd_,       incoming ? SW_HIDE : SW_SHOW);
    ShowWindow(micFloorHwnd_,     incoming ? SW_HIDE : SW_SHOW);
    ShowWindow(micCalibBtn_,      incoming ? SW_HIDE : SW_SHOW);

    LoadInspectorFromSelection();
    if (!incoming) {
        UpdateMicInfoCard();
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
    UpdateMicInfoCard();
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
    if (mode_ == ViewMode::MyMicrophone) {
        editingParams_ = snapshot_.outgoingParams;
        selectedMeters_ = snapshot_.outgoingMeters;
        SetWindowTextW(inspectorTitleHwnd_,
            editingParams_.enabled
                ? (editingParams_.bypass ? L"Editing: My Microphone  (BYPASSED)" : L"Editing: My Microphone  (LIVE)")
                : L"Editing: My Microphone  (OFF — check tip on left)");
        UpdateInspectorControls(editingParams_);
        if (meterBoxHwnd_) {
            InvalidateRect(meterBoxHwnd_, nullptr, FALSE);
        }
        return;
    }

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
        SetWindowTextW(inspectorTitleHwnd_, L"Editing: Global Defaults (Incoming Users)");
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

void SettingsWindow::UpdateMicInfoCard() {
    if (!micFloorHwnd_) {
        return;
    }
    const bool calibrating = registry_.IsOutgoingCalibrating();
    const wchar_t* stateTxt = calibrating
        ? L"CALIBRATING..."
        : (snapshot_.outgoingParams.enabled
            ? (snapshot_.outgoingParams.bypass ? L"BYPASS" : L"LIVE")
            : L"OFF");

    wchar_t buf[96];
    if (snapshot_.outgoingMeters.noiseFloorDb <= -89.0f) {
        std::swprintf(buf, 96, L"Noise Floor: -- dBFS   |   %s", stateTxt);
    } else {
        std::swprintf(buf, 96, L"Noise Floor: %.1f dBFS   |   %s",
                      snapshot_.outgoingMeters.noiseFloorDb, stateTxt);
    }
    SetWindowTextW(micFloorHwnd_, buf);
}

void SettingsWindow::UpdateInspectorControls(const dsp::EnhancerParams& p) {
    updatingControls_ = true;

    SendMessageW(presetCombo_, CB_SETCURSEL, static_cast<int>(p.preset), 0);
    SendMessageW(chkEnabled_, BM_SETCHECK, p.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkBypass_,  BM_SETCHECK, p.bypass  ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkHpf_,     BM_SETCHECK, p.hpfEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkDenoise_, BM_SETCHECK, p.denoiseEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkGate_,    BM_SETCHECK, p.gateEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkLpf_,     BM_SETCHECK, p.lpfEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkDeEsser_, BM_SETCHECK, p.deEsserEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkAgc_,     BM_SETCHECK, p.autoLevelEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkComp_,    BM_SETCHECK, p.compressorEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chkLimiter_, BM_SETCHECK, p.limiterEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    const float rawValues[] = {
        p.inputGainDb / 0.1f,
        p.highPassHz,
        p.warmthGainDb / 0.1f,
        p.deMudGainDb / 0.1f,
        p.clarityGainDb / 0.1f,
        p.lowPassHz / 100.0f,
        p.denoiseStrength * 100.0f,
        p.gateThresholdDbfs,
        p.gateReductionDb,
        p.deEsserThresholdDbfs,
        p.targetRmsDbfs,
        p.compThresholdDbfs,
        p.compRatio / 0.1f,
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
    if (spec.id == kIdSliderCompRatio) {
        std::swprintf(buf, 48, L"%.1f:1", val);
    } else if (spec.id == kIdSliderLimCeil) {
        std::swprintf(buf, 48, L"%.1f %s", val, spec.unit);
    } else if (spec.scale < 0.9f) {
        std::swprintf(buf, 48, L"%+.1f %s", val, spec.unit);
    } else if (spec.id == kIdSliderLowPass && val >= 1000.0f) {
        std::swprintf(buf, 48, L"%.1f kHz", val / 1000.0f);
    } else {
        std::swprintf(buf, 48, L"%.0f %s", val, spec.unit);
    }
    SetWindowTextW(spec.valueHwnd, buf);
}

dsp::EnhancerParams SettingsWindow::ReadParamsFromControls(dsp::PresetId presetOverride) const {
    dsp::EnhancerParams p = editingParams_;
    p.preset = presetOverride;
    p.enabled = (SendMessageW(chkEnabled_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.bypass  = (SendMessageW(chkBypass_,  BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.hpfEnabled = (SendMessageW(chkHpf_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.denoiseEnabled = (SendMessageW(chkDenoise_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.gateEnabled = (SendMessageW(chkGate_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.lpfEnabled = (SendMessageW(chkLpf_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.deEsserEnabled = (SendMessageW(chkDeEsser_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.autoLevelEnabled = (SendMessageW(chkAgc_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.compressorEnabled = (SendMessageW(chkComp_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.limiterEnabled = (SendMessageW(chkLimiter_, BM_GETCHECK, 0, 0) == BST_CHECKED);

    auto getVal = [&](std::size_t idx) -> float {
        const int pos = static_cast<int>(SendMessageW(sliders_[idx].trackHwnd, TBM_GETPOS, 0, 0));
        return static_cast<float>(pos) * sliders_[idx].scale;
    };

    p.inputGainDb          = getVal(0);
    p.highPassHz           = getVal(1);
    p.warmthGainDb         = getVal(2);
    p.deMudGainDb          = getVal(3);
    p.clarityGainDb        = getVal(4);
    p.lowPassHz            = getVal(5);
    p.denoiseStrength      = getVal(6) * 0.01f;
    p.gateThresholdDbfs    = getVal(7);
    p.gateReductionDb      = getVal(8);
    p.deEsserThresholdDbfs = getVal(9);
    p.targetRmsDbfs        = getVal(10);
    p.compThresholdDbfs    = getVal(11);
    p.compRatio            = getVal(12);
    p.limiterCeilingDbfs   = getVal(13);

    dsp::ClampEnhancerParams(p);
    return p;
}

void SettingsWindow::ApplyCurrentParams(bool persist, bool forceCustomPreset) {
    if (updatingControls_) {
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

    if (mode_ == ViewMode::MyMicrophone) {
        snapshot_.outgoingParams = editingParams_;
        registry_.UpdateOutgoingParams(editingParams_, persist, false);
        SetWindowTextW(inspectorTitleHwnd_,
            editingParams_.enabled
                ? (editingParams_.bypass ? L"Editing: My Microphone  (BYPASSED)" : L"Editing: My Microphone  (LIVE)")
                : L"Editing: My Microphone  (OFF — check tip on left)");
        UpdateMicInfoCard();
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
            EnableWindow(resetUserBtn_, TRUE);
            registry_.UpdateUserProfile(row.uid, row.nickname, editingParams_, persist, false);
        }
        InvalidateRect(userListHwnd_, nullptr, FALSE);
    }

    hasUnsaved_ = !persist;
    UpdateStatusText(persist ? L"Saved to settings.json (live)." : L"Live preview — release slider to save.");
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

    if (mode_ == ViewMode::MyMicrophone) {
        snapshot_.outgoingMeters = registry_.GetOutgoingMeters();
        selectedMeters_ = snapshot_.outgoingMeters;
        UpdateMicInfoCard();
        if (meterBoxHwnd_) {
            InvalidateRect(meterBoxHwnd_, nullptr, FALSE);
        }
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

    HDC memDc = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, bmp);

    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    HBRUSH bg = CreateSolidBrush(selected ? kColorSelBg : kColorCard);
    RECT local{ 0, 0, w, h };
    FillRect(memDc, &local, bg);
    DeleteObject(bg);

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
    RECT local{ 0, 0, w, h };
    FillRect(memDc, &local, cardBrush_);

    SetBkMode(memDc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(memDc, fontSmall_);

    auto drawRow = [&](const wchar_t* tag, int y, float ratio, COLORREF color, const wchar_t* readout) {
        SetTextColor(memDc, kColorMuted);
        RECT lbl{ S(10), y, S(48), y + S(16) };
        DrawTextW(memDc, tag, -1, &lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        RECT bar{ S(50), y + S(3), w - S(92), y + S(13) };
        FillMeterBar(memDc, bar, ratio, color, kColorMeterBg);

        SetTextColor(memDc, kColorText);
        RECT val{ w - S(86), y, w - S(10), y + S(16) };
        DrawTextW(memDc, readout, -1, &val, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    };

    wchar_t inTxt[32], outTxt[32], nrTxt[32], grTxt[32], extraTxt[160];
    std::swprintf(inTxt,  32, L"%.1f dB", selectedMeters_.inputRmsDb);
    std::swprintf(outTxt, 32, L"%.1f dB", selectedMeters_.outputRmsDb);
    std::swprintf(nrTxt,  32, L"%.1f dB", selectedMeters_.noiseReductionDb);
    std::swprintf(grTxt,  32, L"%.1f dB", selectedMeters_.gainReductionDb);
    std::swprintf(extraTxt, 160,
                  L"Floor: %.1f dB   |   AGC: %+.1f dB   |   Comp: %.1f dB   |   De-Ess: %.1f dB   |   Gate: %.1f dB",
                  selectedMeters_.noiseFloorDb,
                  selectedMeters_.autoLevelGainDb,
                  selectedMeters_.compressorGrDb,
                  selectedMeters_.deEsserGrDb,
                  selectedMeters_.gateAttenuationDb);

    drawRow(L"IN",  S(6),  DbToMeterRatio(selectedMeters_.inputRmsDb),  kColorMeterIn,  inTxt);
    drawRow(L"OUT", S(24), DbToMeterRatio(selectedMeters_.outputRmsDb), kColorMeterOut, outTxt);

    const float nrRatio = std::clamp(std::abs(selectedMeters_.noiseReductionDb) / 24.0f, 0.0f, 1.0f);
    drawRow(L"NR",  S(42), nrRatio, kColorMeterNr, nrTxt);

    const float grRatio = std::clamp(std::abs(selectedMeters_.gainReductionDb) / 24.0f, 0.0f, 1.0f);
    drawRow(L"GR",  S(60), grRatio, kColorMeterGr, grTxt);

    SetTextColor(memDc, kColorMuted);
    RECT extraRc{ S(8), S(78), w - S(8), S(95) };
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
                if (isDraggingSlider_) {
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

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdc, kColorBg);
            SetTextColor(hdc, kColorText);
            return reinterpret_cast<LRESULT>(bgBrush_);
        }

        case kMsgPaintMeters: {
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
                    const WORD scrollCode = LOWORD(wParam);
                    const bool persistNow = (scrollCode == TB_ENDTRACK);
                    isDraggingSlider_ = (scrollCode == TB_THUMBTRACK);
                    ApplyCurrentParams(persistNow, true);
                    if (!isDraggingSlider_ && deferredRefresh_) {
                        deferredRefresh_ = false;
                        RefreshFromRegistry();
                    }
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
                        const bool prevEnabled = editingParams_.enabled;
                        const bool prevBypass = editingParams_.bypass;
                        editingParams_ = dsp::GetPresetParams(preset);
                        editingParams_.enabled = prevEnabled;
                        editingParams_.bypass = prevBypass;
                        UpdateInspectorControls(editingParams_);
                    }
                    ApplyCurrentParams(true, false);
                }
                return 0;
            }

            if (code == BN_CLICKED && !updatingControls_) {
                switch (id) {
                    case kIdModeIncoming:
                        SwitchMode(ViewMode::IncomingUsers);
                        return 0;
                    case kIdModeMic:
                        SwitchMode(ViewMode::MyMicrophone);
                        return 0;
                    case kIdMicCalibrate:
                        registry_.StartOutgoingCalibration();
                        UpdateMicInfoCard();
                        UpdateStatusText(L"Calibrating room noise — stay silent for 2 seconds...");
                        return 0;
                    case kIdGlobalEnable: {
                        const bool en = (SendMessageW(globalEnableChk_, BM_GETCHECK, 0, 0) == BST_CHECKED);
                        registry_.SetGlobalState(en, snapshot_.globalBypass, true, false);
                        snapshot_.globalEnabled = en;
                        UpdateStatusText(en ? L"Incoming enhancement enabled." : L"Incoming enhancement paused.");
                        return 0;
                    }
                    case kIdGlobalBypass: {
                        const bool nextBypass = !snapshot_.globalBypass;
                        registry_.SetGlobalState(snapshot_.globalEnabled, nextBypass, true, false);
                        snapshot_.globalBypass = nextBypass;
                        UpdateHeaderButtons();
                        UpdateStatusText(snapshot_.globalBypass ? L"Global A/B Bypass ON (dry audio)." : L"Global A/B Bypass OFF (enhanced).");
                        return 0;
                    }
                    case kIdRefresh:
                        RefreshFromRegistry();
                        UpdateStatusText(L"Channel list refreshed.");
                        return 0;
                    case kIdResetUser:
                        if (selectedRow_ > 0 && static_cast<std::size_t>(selectedRow_) < rows_.size()) {
                            registry_.ResetUserProfile(rows_[static_cast<std::size_t>(selectedRow_)].uid, true, false);
                            RefreshFromRegistry();
                            UpdateStatusText(L"User profile reset to Global Defaults.");
                        }
                        return 0;
                    case kIdChkEnabled:
                    case kIdChkBypass:
                    case kIdChkHpf:
                    case kIdChkDenoise:
                    case kIdChkGate:
                    case kIdChkLpf:
                    case kIdChkDeEsser:
                    case kIdChkAgc:
                    case kIdChkComp:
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
