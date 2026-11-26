#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "core/bluetooth_device.h"
#include "core/bluetooth_panel.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "platform/bluetooth.h"
#include "shell/panel.h"
#include "ui/bluetooth_panel_layout.h"

namespace bruma::shell {

// Floating Bluetooth panel, opened by a click on the bar's Bluetooth slot. Same
// shape as NetworkPanel: a topmost window with its own per-pixel-alpha surface,
// every rect inside in DIPs, only the placement in pixels.
//
// The header carries the adapter switch. The paired devices are listed with the
// link state Windows reports, and a right click on a row offers "Remove device".
// The footer's button opens the scan view: nearby unpaired devices, a progress
// line while Windows pairs, the reason when it fails, and Cancel as the only way
// back. Everything positional comes from ui::ComputeBluetoothPanelLayout and
// every rule about what the body shows comes from core::PairingSession.
class BluetoothPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Bluetooth& bluetooth);

    // `dpi` and both rects are screen pixels: the Bluetooth slot's pointer target
    // and the bar window. The panel is centred on the slot, just below the bar,
    // and takes the foreground.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }

    // Re-reads the adapter and the paired list after they changed outside the
    // panel, so the header and the rows never disagree with Windows.
    void Refresh();

    // Driven by the bar's 250 ms timer: folds in the platform's pairing result,
    // paces the scan while the scan view is open, and repaints on a change. The
    // pairing spinner has a 16 ms timer of its own and is not turned here.
    void Tick() override;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK MenuProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void Reload();
    void ResizeToHeight();

    // Views in DIPs, derived from the cached state.
    ui::BluetoothPanelLayout Layout() const;
    float WidthDip() const;
    float Dpi() const;
    float DpiOf(HWND hwnd) const;
    int RowCount() const;
    bool AdapterOn() const;
    bool Attempting() const;
    bool MessageShown() const;
    const std::vector<core::BluetoothDeviceInfo>& Rows() const;
    int RowAt(float xDip, float yDip) const;

    // Follows the adapter when Windows changes it (the user's own switch, policy,
    // or the panel's own switch): cancels a scan the radio can no longer feed.
    void SyncAdapter();

    // Folds the platform's finished attempt into the session exactly once. A
    // result for a session the user already left only refreshes the list.
    void SyncOperation();

    // One scan. Replaces the session's list, so a device that walked out of range
    // leaves the panel instead of lingering from an earlier scan.
    void ScanNow();
    // Folds the platform's newest scan answer into the session while the scan
    // view is open. Called from Refresh() and Tick(), so a cached answer reaches
    // the screen as soon as it lands instead of on the next scan interval.
    void SyncScan();
    void BeginScan();
    void CancelScan();
    void ToggleAdapter();
    void RemoveDevice(const core::BluetoothDeviceInfo& device);

    // The pairing spinner: one 270-degree arc, built once and turned by a
    // transform each frame. The angle comes from wall time, never from how many
    // frames arrived.
    ID2D1PathGeometry* SpinnerArc();
    void DrawSpinner(ID2D1DeviceContext* context, ID2D1Brush* brush, const D2D1_RECT_F& area);
    void SyncSpinnerTimer();

    // Deferred click-away: one foreground sample is wrong while Windows hands the
    // foreground over, so the decision is taken one tick later.
    void ArmHideCheck();
    void HideIfOutside();

    void ScrollTo(float offsetDip);
    void ScrollThumbTo(float yDip);

    // The paired row's context menu: a top-level popup of its own at the pointer,
    // clamped to the monitor. It never takes the foreground, so Escape and the
    // click-away check stay the panel's.
    void OpenMenu(const core::BluetoothDeviceInfo& device, POINT pointerPx);
    void CloseMenu();
    void MenuPaint();
    void MenuHover(int index);
    void RunMenuItem(int index);
    int MenuItemAt(float xDip, float yDip) const;

    gfx::Device* device_ = nullptr;
    platform::Bluetooth* bluetooth_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> count_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> row_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> state_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> message_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> button_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis_;

    std::vector<core::BluetoothDeviceInfo> devices_;
    core::PairingSession session_;
    core::BluetoothAdapterState adapter_ = core::BluetoothAdapterState::Unavailable;
    wchar_t countText_[32] = L"";
    // The paired list's own status line, reserved only while it has something to
    // say: a removal Windows refused is the one failure the list can report.
    wchar_t noticeText_[192] = L"";
    // Whether that line reports a failure (red) or work in progress (dim).
    bool noticeIsError_ = false;
    int hoverRow_ = -1;
    float scrollDip_ = 0.0f;
    float dragOffsetDip_ = 0.0f;
    bool draggingThumb_ = false;
    bool trackingMouse_ = false;
    bool visible_ = false;

    // While the scan view is open, one read per interval: Windows' own list of
    // nearby devices is the source, so there is nothing to watch.
    bool scanRequested_ = false;
    ULONGLONG lastScanMs_ = 0;

    bool spinnerTimerOn_ = false;
    ULONGLONG spinnerStart_ = 0;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> spinnerArc_;

    // The context menu's window and surface: a WS_EX_NOREDIRECTIONBITMAP window
    // never composes children, so the menu cannot be a child of the panel.
    HWND menu_ = nullptr;
    gfx::Surface menuSurface_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> menuItem_;
    bool menuOpen_ = false;
    bool menuTrackingMouse_ = false;
    int menuHover_ = -1;
    // The row the menu was opened on, copied: the list may be rebuilt while the
    // menu is up, and its one item still means this device.
    core::BluetoothDeviceInfo menuDevice_{};
};

} // namespace bruma::shell
