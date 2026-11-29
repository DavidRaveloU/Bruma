#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <functional>
#include <vector>

#include "core/bluetooth_device.h"
#include "core/control_center_model.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "platform/audio.h"
#include "platform/bluetooth.h"
#include "platform/brightness.h"
#include "platform/notifications.h"
#include "platform/radio.h"
#include "shell/panel.h"
#include "shell/slot.h"
#include "shell/toast_banner.h"
#include "ui/control_center_layout.h"

namespace bruma::shell {

// Floating quick controls, opened by the bar's settings icon: Wi-Fi, Bluetooth,
// dark mode and microphone tiles, and the output volume slider. Which modules
// exist and where they sit comes from core::DefaultControls and
// ui::ComputeControlCenterLayout; this class only paints them and routes input.
// Owns a topmost window and its own per-pixel-alpha surface.
class ControlCenter : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Audio& audio,
                platform::Radio& radio, platform::Bluetooth& bluetooth,
                platform::Notifications& notifications, ToastBanner& toast,
                platform::Brightness& brightness);

    // Pressing a Wi-Fi or Bluetooth tile outside its icon circle asks for that
    // slot's own panel; the circle switches the radio.
    // The Control Center does not know the other panels; the app wires the handover.
    void SetDetailHandler(std::function<void(Slot)> handler) { onDetail_ = std::move(handler); }
    // Which modules are offered (the settings); asked at every open, so a change shows the next time.
    void SetModuleFilter(std::function<bool(core::ControlId)> filter) { filter_ = std::move(filter); }

    // `dpi` and both rects are screen pixels. The panel sits under the bar's right
    // edge and takes the foreground.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }

    // Driven by the bar's 250 ms timer: repaints when something changed outside,
    // e.g. the radio switched from Windows or the volume from the keyboard.
    void Tick() override;

private:
    // Everything the panel paints that can change without a click on it.
    struct State {
        bool wifiAvailable = false;
        bool wifiOn = false;
        core::BluetoothAdapterState bluetooth = core::BluetoothAdapterState::Unavailable;
        bool dark = false;
        bool micMuted = false;
        bool quiet = false;
        float level = 0.0f;
        float brightness = 0.0f;
        bool brightnessAvailable = false;
        unsigned notifications = 0;

        bool operator==(const State& other) const;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    State Read() const;

    // The modules to show: the defaults, minus the ones whose hardware is absent.
    // Recomputed on every open, since brightness is only known after the worker has
    // asked the display.
    void Rebuild();
    void Paint();
    void Activate(const core::ControlModule& module);
    void SetLevelAt(float xDip);
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    platform::Audio* audio_ = nullptr;
    platform::Radio* radio_ = nullptr;
    platform::Bluetooth* bluetooth_ = nullptr;
    platform::Notifications* notifications_ = nullptr;
    ToastBanner* toast_ = nullptr;
    platform::Brightness* brightness_ = nullptr;
    gfx::Surface surface_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> status_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> age_;

    std::vector<core::ControlModule> controls_;
    std::function<bool(core::ControlId)> filter_;
    ui::ControlCenterLayout layout_;
    State painted_;
    std::function<void(Slot)> onDetail_;

    PanelMotion motion_; // fade and scale on open and close, shared by every panel
    float scroll_ = 0.0f;
    int hover_ = -1;
    int pressed_ = -1;
    int dragIndex_ = -1; // the slider being dragged
    bool tracking_ = false;
    bool visible_ = false;
    bool dragging_ = false;
};

} // namespace bruma::shell
