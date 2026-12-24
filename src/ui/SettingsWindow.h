#pragma once

#include "dsp/DspTypes.h"
#include "plugin/ClientRegistry.h"

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ts3ve {

// Strictly native Win32 Per-Monitor-DPI-aware dark studio console.
// Dual mode: Incoming Per-User DSP + Outgoing Microphone Broadcast Chain.
// Default "Simple" view with live active-processing status, one-click preset pills,
// and 3 macro controls; optional "Advanced DSP" view with all 8 stages & 14 sliders.
// Pure C++17 + Win32 GDI/DIB rendering — zero external UI libraries or DLL dependencies.
class SettingsWindow {
public:
    static constexpr UINT kMsgOpenSettings = WM_APP + 1;
    static constexpr UINT kMsgRefreshState = WM_APP + 2;
    static constexpr UINT kMsgQuitLoop     = WM_APP + 3;

    explicit SettingsWindow(ClientRegistry& registry);
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    void SetThreadCallbacks(std::function<std::string()> takeFocusUidCb,
                            std::function<void()> onRefreshDispatchedCb);

    bool Create(HINSTANCE instance);
    void Destroy();

    void ShowAndFocus(const std::string& focusUid = {});
    void RefreshFromRegistry();
    HWND Handle() const noexcept { return hwnd_; }

private:
    enum class ViewMode {
        IncomingUsers,
        MyMicrophone,
    };

    enum class HitId : int {
        None = 0,
        TabIncoming,
        TabMyMic,
        GlobalIncomingToggle,
        ResetUserBtn,
        RefreshBtn,
        CalibrateBtn,
        ChainEnableSwitch,
        ChainBypassSwitch,
        PresetFirst = 100, // 100..105 for Natural..Broadcast
        StageFirst = 200,  // 200..207 for HPF..Limiter
        SimpleDenoiseToggle,
        SimpleSliderFirst = 300, // 300..302
        AdvSliderFirst = 400,    // 400..413
        ToggleAdvancedBtn,
        SaveBtn,
        CloseBtn,
    };

    struct ListRow {
        bool isGlobal = false;
        std::string uid;
        std::string nickname;
        bool hasSavedProfile = false;
        int slotIndex = -1;
        dsp::PresetId preset = dsp::PresetId::Natural;
        bool enabled = true;
        bool bypass = false;
        dsp::MeterSnapshot meters{};
    };

    struct HitRect {
        HitId id = HitId::None;
        RECT rc{};
        bool enabled = true;
    };

    struct SliderSpec {
        HitId hitId = HitId::None;
        const wchar_t* label = L"";
        const wchar_t* hint = L"";
        float minVal = 0.0f;
        float maxVal = 1.0f;
        float step = 0.1f;
        int decimals = 1;
        const wchar_t* unit = L"";
        bool showSign = false;
        bool isKHz = false;
        bool isRatio = false;
        RECT trackRc{};
        RECT rowRc{};
    };

    struct LiveStatus {
        enum class State {
            Active,   // Emerald green: audio callbacks arriving and voice actively enhanced
            Standby,  // Cyan: callbacks arriving / channel ready, waiting for speech
            Bypassed, // Amber: A/B bypass ON (original unprocessed audio)
            Off,      // Slate: enhancer turned OFF / paused
        };
        State state = State::Off;
        const wchar_t* badge = L"OFF";
        std::wstring headline;
        std::wstring detail;
    };

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    int S(int px) const noexcept { return MulDiv(px, static_cast<int>(dpi_), 96); }
    void CreateFonts();
    void DestroyFonts();
    void ApplyDarkTitleBar();
    void LayoutUserList();
    void EnsureBackBuffer(int w, int h);
    void ReleaseBackBuffer();

    void SwitchMode(ViewMode mode);
    void PopulateUserList(const std::string& preferredUid);
    void LoadInspectorFromSelection();
    void ApplyCurrentParams(bool persist, bool forceCustomPreset);
    void ApplyPreset(dsp::PresetId preset);
    void UpdateStatusText(const wchar_t* text);
    void HandleMeterTimer();

    LiveStatus ComputeLiveStatus(std::uint64_t nowTickMs) const;
    float GetSliderValue(HitId id) const noexcept;
    void SetSliderValue(HitId id, float value) noexcept;
    std::wstring FormatSliderValue(const SliderSpec& spec, float value) const;
    float SliderPosToValue(const SliderSpec& spec, int clientX) const noexcept;

    void HandleClick(HitId id, POINT pt);
    void HandleSliderDrag(int clientX, bool commitPersist);
    HitId HitTest(POINT pt) const noexcept;
    const SliderSpec* FindSlider(HitId id) const noexcept;
    void AddHit(HitId id, const RECT& rc, bool enabled = true);

    void PaintCanvas(HDC targetDc, int clientW, int clientH);
    void DrawRoundedBox(const RECT& rc, float radius, COLORREF fill, COLORREF border, float borderW = 1.0f);
    void DrawCircleAA(float cx, float cy, float radius, COLORREF fill, COLORREF border = 0, float borderW = 0.0f, float alpha = 1.0f);
    void DrawTextLine(HDC hdc, const RECT& rc, const wchar_t* text, HFONT font, COLORREF color, UINT format);
    void DrawPillButton(HDC hdc, const RECT& rc, const wchar_t* text, HitId id, bool active, bool primary, bool enabled, HFONT font, float radius = 6.0f);
    void DrawToggleSwitch(HDC hdc, const RECT& rc, bool on, bool hover, COLORREF onColor);
    void DrawSliderWidget(HDC hdc, const SliderSpec& spec, bool isSimple);
    void DrawMeterBar(HDC hdc, const RECT& rc, float ratio, COLORREF fg, COLORREF bg);
    void DrawListItem(const DRAWITEMSTRUCT* dis);

    ClientRegistry& registry_;
    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND userListHwnd_ = nullptr;
    unsigned int dpi_ = 96;
    bool classRegistered_ = false;

    std::function<std::string()> takeFocusUidCb_;
    std::function<void()> onRefreshDispatchedCb_;

    // Native GDI fonts & dark brush for the embedded ListBox
    HFONT fontTitle_ = nullptr;
    HFONT fontHeading_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontBold_ = nullptr;
    HFONT fontSmall_ = nullptr;
    HFONT fontTiny_ = nullptr;
    HBRUSH listBgBrush_ = nullptr;

    // 32-bit top-down DIB back buffer for flicker-free anti-aliased rendering
    HDC memDc_ = nullptr;
    HBITMAP dibBmp_ = nullptr;
    HGDIOBJ oldDibBmp_ = nullptr;
    std::uint32_t* dibPixels_ = nullptr;
    int dibW_ = 0;
    int dibH_ = 0;

    std::vector<HitRect> hitRects_;
    std::vector<SliderSpec> simpleSliders_;
    std::vector<SliderSpec> advSliders_;
    std::vector<ListRow> rows_;
    RegistrySnapshot snapshot_{};

    ViewMode mode_ = ViewMode::IncomingUsers;
    bool advancedView_ = false;
    int selectedRow_ = 0; // 0 = Global Defaults
    dsp::EnhancerParams editingParams_{};
    dsp::MeterSnapshot selectedMeters_{};

    HitId hoveredId_ = HitId::None;
    HitId draggingSlider_ = HitId::None;
    bool deferredRefresh_ = false;
    bool hasUnsaved_ = false;
    bool wasCalibrating_ = false;
    std::uint64_t calibStartTickMs_ = 0;
    std::uint64_t pulsePhaseTickMs_ = 0;
    std::wstring statusText_ = L"Ready — live DSP engine loaded.";
};

} // namespace ts3ve
