#pragma once

#include "dsp/DspTypes.h"
#include "plugin/ClientRegistry.h"

#include <Windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ts3ve {

// Strictly native Win32 Per-Monitor-DPI-aware settings & live meter window.
// Zero external UI frameworks; double-buffered GDI meters refreshed via WM_TIMER.
class SettingsWindow {
public:
    explicit SettingsWindow(ClientRegistry& registry);
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    bool Create(HINSTANCE instance);
    void Destroy();

    void ShowAndFocus(const std::string& focusUid = {});
    void RefreshFromRegistry();
    HWND Handle() const noexcept { return hwnd_; }

private:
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

    void PopulateUserList(const std::string& preferredUid);
    void LoadInspectorFromSelection();
    void UpdateInspectorControls(const dsp::EnhancerParams& p);
    void UpdateSliderValueText(std::size_t index, int rawPos);
    dsp::EnhancerParams ReadParamsFromControls(dsp::PresetId presetOverride) const;
    void ApplyCurrentParams(bool persist, bool forceCustomPreset);
    void UpdateHeaderButtons();
    void UpdateStatusText(const wchar_t* text);
    void HandleMeterTimer();

    void DrawListItem(const DRAWITEMSTRUCT* dis);
    void DrawMeterStrip(HDC hdc, const RECT& rc);
    static void FillMeterBar(HDC hdc, const RECT& rc, float ratio, COLORREF fg, COLORREF bg);

    ClientRegistry& registry_;
    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    unsigned int dpi_ = 96;

    HFONT fontNormal_ = nullptr;
    HFONT fontBold_ = nullptr;
    HFONT fontSmall_ = nullptr;
    HBRUSH bgBrush_ = nullptr;

    // Header controls
    HWND headerSubHwnd_ = nullptr;
    HWND globalEnableChk_ = nullptr;
    HWND globalBypassBtn_ = nullptr;

    // Left panel
    HWND userListHwnd_ = nullptr;
    HWND resetUserBtn_ = nullptr;
    HWND refreshBtn_ = nullptr;

    // Right panel
    HWND inspectorTitleHwnd_ = nullptr;
    HWND presetCombo_ = nullptr;
    HWND chkEnabled_ = nullptr;
    HWND chkBypass_ = nullptr;
    HWND chkHpf_ = nullptr;
    HWND chkLpf_ = nullptr;
    HWND chkGate_ = nullptr;
    HWND chkAgc_ = nullptr;
    HWND chkLimiter_ = nullptr;
    HWND meterBoxHwnd_ = nullptr;
    HWND saveBtn_ = nullptr;
    HWND closeBtn_ = nullptr;
    HWND statusHwnd_ = nullptr;

    std::vector<SliderSpec> sliders_;
    std::vector<ListRow> rows_;
    RegistrySnapshot snapshot_{};

    int selectedRow_ = 0; // 0 = Global Defaults
    dsp::EnhancerParams editingParams_{};
    bool updatingControls_ = false;
    bool hasUnsaved_ = false;
    dsp::MeterSnapshot selectedMeters_{};
};

} // namespace ts3ve
