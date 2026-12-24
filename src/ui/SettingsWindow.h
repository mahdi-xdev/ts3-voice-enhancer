#pragma once

#include "dsp/DspTypes.h"
#include "plugin/ClientRegistry.h"

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ts3ve {

// Strictly native Win32 Per-Monitor-DPI-aware studio console.
// Dual mode: Incoming Per-User DSP + Outgoing Microphone Broadcast Chain.
// Zero external UI frameworks; double-buffered GDI meters refreshed via WM_TIMER.
class SettingsWindow {
public:
    static constexpr UINT kMsgOpenSettings = WM_APP + 1;
    static constexpr UINT kMsgRefreshState = WM_APP + 2;
    static constexpr UINT kMsgQuitLoop     = WM_APP + 3;
    static constexpr UINT kMsgPaintMeters  = WM_APP + 20;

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

    struct SliderSpec {
        int id;
        const wchar_t* label;
        int minVal;
        int maxVal;
        float scale;
        const wchar_t* unit;
        HWND labelHwnd = nullptr;
        HWND trackHwnd = nullptr;
        HWND valueHwnd = nullptr;
    };

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void BuildControls();
    int S(int px) const noexcept { return MulDiv(px, static_cast<int>(dpi_), 96); }
    void CreateFonts();
    void DestroyFonts();

    void SwitchMode(ViewMode mode);
    void PopulateUserList(const std::string& preferredUid);
    void LoadInspectorFromSelection();
    void UpdateInspectorControls(const dsp::EnhancerParams& p);
    void UpdateSliderValueText(std::size_t index, int rawPos);
    dsp::EnhancerParams ReadParamsFromControls(dsp::PresetId presetOverride) const;
    void ApplyCurrentParams(bool persist, bool forceCustomPreset);
    void UpdateHeaderButtons();
    void UpdateMicInfoCard();
    void UpdateStatusText(const wchar_t* text);
    void HandleMeterTimer();

    void DrawListItem(const DRAWITEMSTRUCT* dis);
    void DrawMeterStrip(HDC hdc, const RECT& rc);
    static void FillMeterBar(HDC hdc, const RECT& rc, float ratio, COLORREF fg, COLORREF bg);

    ClientRegistry& registry_;
    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    unsigned int dpi_ = 96;
    bool classRegistered_ = false;

    std::function<std::string()> takeFocusUidCb_;
    std::function<void()> onRefreshDispatchedCb_;

    HFONT fontNormal_ = nullptr;
    HFONT fontBold_ = nullptr;
    HFONT fontSmall_ = nullptr;
    HBRUSH bgBrush_ = nullptr;
    HBRUSH cardBrush_ = nullptr;

    // Header & mode selector
    HWND headerSubHwnd_ = nullptr;
    HWND globalEnableChk_ = nullptr;
    HWND globalBypassBtn_ = nullptr;
    HWND modeIncomingBtn_ = nullptr;
    HWND modeMicBtn_ = nullptr;

    // Left panel: Incoming mode
    HWND listLabelHwnd_ = nullptr;
    HWND userListHwnd_ = nullptr;
    HWND resetUserBtn_ = nullptr;
    HWND refreshBtn_ = nullptr;

    // Left panel: My Microphone mode
    HWND micCardTitleHwnd_ = nullptr;
    HWND micTipHwnd_ = nullptr;
    HWND micCalibBtn_ = nullptr;
    HWND micFloorHwnd_ = nullptr;

    // Right panel: shared studio inspector
    HWND inspectorTitleHwnd_ = nullptr;
    HWND presetCombo_ = nullptr;
    HWND chkEnabled_ = nullptr;
    HWND chkBypass_ = nullptr;
    HWND chkHpf_ = nullptr;
    HWND chkDenoise_ = nullptr;
    HWND chkGate_ = nullptr;
    HWND chkLpf_ = nullptr;
    HWND chkDeEsser_ = nullptr;
    HWND chkAgc_ = nullptr;
    HWND chkComp_ = nullptr;
    HWND chkLimiter_ = nullptr;
    HWND meterBoxHwnd_ = nullptr;
    HWND saveBtn_ = nullptr;
    HWND closeBtn_ = nullptr;
    HWND statusHwnd_ = nullptr;

    std::vector<SliderSpec> sliders_;
    std::vector<ListRow> rows_;
    RegistrySnapshot snapshot_{};

    ViewMode mode_ = ViewMode::IncomingUsers;
    int selectedRow_ = 0; // 0 = Global Defaults
    dsp::EnhancerParams editingParams_{};
    bool updatingControls_ = false;
    bool isDraggingSlider_ = false;
    bool deferredRefresh_ = false;
    bool hasUnsaved_ = false;
    dsp::MeterSnapshot selectedMeters_{};
};

} // namespace ts3ve
