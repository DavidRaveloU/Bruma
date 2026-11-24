#include <windows.h>
#include <shellapi.h>

#include "core/log.h"
#include "gfx/device.h"
#include "platform/appbar.h"
#include "platform/audio.h"
#include "platform/bluetooth.h"
#include "platform/display.h"
#include "platform/network.h"
#include "platform/radio.h"
#include "shell/bar/bar.h"
#include "shell/bluetooth_panel.h"
#include "shell/network_panel.h"
#include "shell/volume_popover.h"
#include "ui/theme.h"

namespace {

bruma::gfx::Device gDevice;
bruma::gfx::Surface gSurface;
bruma::shell::Bar gBar;
bruma::shell::VolumePopover gVolumePopover;
bruma::shell::NetworkPanel gNetworkPanel;
bruma::shell::BluetoothPanel gBluetoothPanel;
bruma::platform::Audio gAudio;
bruma::platform::Network gNetwork;
bruma::platform::Bluetooth gBluetooth;
bruma::platform::Radio gRadio;

constexpr wchar_t kClassName[] = L"BrumaBar";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 250;
constexpr float kWindowHeightDip =
    bruma::ui::theme::BarMarginY * 2.0f + bruma::ui::theme::BarHeight;

bool gHiddenForFullscreen = false;
bool gTrackingMouse = false;

using Slot = bruma::shell::Bar::Slot;

// A click on an open panel's icon must close it, but the same click activates the
// bar and that activation deactivates the panel first. Both slots are recorded
// before the click can close anything: the open panel in WM_MOUSEACTIVATE, which
// arrives before the activation, and the pressed slot in WM_LBUTTONDOWN.
Slot gOpenPanel = Slot::None;
Slot gPressedSlot = Slot::None;

// Pointer position in DIPs, from window-relative pixel coordinates.
D2D1_POINT_2F ToDip(HWND hwnd, LPARAM lParam) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    const float scale = 96.0f / static_cast<float>(dpi);
    const int x = static_cast<short>(LOWORD(lParam));
    const int y = static_cast<short>(HIWORD(lParam));
    return D2D1::Point2F(x * scale, y * scale);
}

int WindowHeightPx(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    return MulDiv(static_cast<int>(kWindowHeightDip), static_cast<int>(dpi), 96);
}

// The volume slot's pointer target in screen pixels; the bar window has no frame,
// so the window origin is the client origin.
RECT VolumeIconRectPx(HWND hwnd, UINT dpi) {
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    const D2D1_RECT_F icon = gBar.VolumeHitRectDip();
    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    return RECT{bar.left + px(icon.left), bar.top + px(icon.top), bar.left + px(icon.right),
                bar.top + px(icon.bottom)};
}

// Same as the volume slot, one icon to the right.
RECT NetworkIconRectPx(HWND hwnd, UINT dpi) {
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    const D2D1_RECT_F icon = gBar.NetworkHitRectDip();
    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    return RECT{bar.left + px(icon.left), bar.top + px(icon.top), bar.left + px(icon.right),
                bar.top + px(icon.bottom)};
}

// Same again for Bluetooth, two icons past the network one.
RECT BluetoothIconRectPx(HWND hwnd, UINT dpi) {
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    const D2D1_RECT_F icon = gBar.BluetoothHitRectDip();
    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    return RECT{bar.left + px(icon.left), bar.top + px(icon.top), bar.left + px(icon.right),
                bar.top + px(icon.bottom)};
}

void ShowVolumePopover(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    // One floating panel at a time: the slots are neighbours.
    gNetworkPanel.Hide();
    gBluetoothPanel.Hide();
    gVolumePopover.Show(static_cast<float>(dpi), VolumeIconRectPx(hwnd, dpi), bar);
}

void ShowNetworkPopover(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    gVolumePopover.Hide();
    gBluetoothPanel.Hide();
    gNetworkPanel.Show(static_cast<float>(dpi), NetworkIconRectPx(hwnd, dpi), bar);
}

void ShowBluetoothPopover(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    gVolumePopover.Hide();
    gNetworkPanel.Hide();
    gBluetoothPanel.Show(static_cast<float>(dpi), BluetoothIconRectPx(hwnd, dpi), bar);
}

// Whether the panel owned by `slot` is on screen.
bool PanelVisible(Slot slot) {
    switch (slot) {
    case Slot::Volume:
        return ::IsWindowVisible(gVolumePopover.Handle()) != FALSE;
    case Slot::Network:
        return ::IsWindowVisible(gNetworkPanel.Handle()) != FALSE;
    case Slot::Bluetooth:
        return ::IsWindowVisible(gBluetoothPanel.Handle()) != FALSE;
    case Slot::Mic:
    case Slot::None:
        break;
    }
    return false;
}

// The panel a click can toggle, if any is on screen.
Slot OpenPanel() {
    if (PanelVisible(Slot::Volume)) return Slot::Volume;
    if (PanelVisible(Slot::Network)) return Slot::Network;
    if (PanelVisible(Slot::Bluetooth)) return Slot::Bluetooth;
    return Slot::None;
}

void Paint(HWND hwnd) {
    RECT client{};
    GetClientRect(hwnd, &client);
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;

    if (!gSurface.Valid()) {
        if (!gSurface.Attach(gDevice, hwnd, client.right, client.bottom,
                             static_cast<float>(dpi))) {
            bruma::core::Log(L"app: surface attach failed");
            return;
        }
    } else if (!gSurface.Resize(gDevice, client.right, client.bottom)) {
        bruma::core::Log(L"app: surface resize failed");
        return;
    }

    if (!gBar.Paint(gDevice, gSurface)) bruma::core::Log(L"app: paint failed");
}

void UpdateForFullscreen(HWND hwnd) {
    const bool fullscreen = bruma::platform::ForegroundIsFullscreen(hwnd);
    if (fullscreen == gHiddenForFullscreen) return;
    gHiddenForFullscreen = fullscreen;

    if (fullscreen) {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }

    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    Paint(hwnd);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    using namespace bruma;

    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd, &paint);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case platform::kAppBarMessage:
        switch (lParam) {
        case ABN_POSCHANGED:
            platform::ReserveSpace(hwnd, WindowHeightPx(hwnd));
            Paint(hwnd);
            break;
        case ABN_FULLSCREENAPP:
            UpdateForFullscreen(hwnd);
            break;
        default:
            break;
        }
        return 0;
    case WM_TIMER: {
        bool dirty = gBar.Tick();
        if (gBar.RefreshSystemState()) dirty = true;
        // The Bluetooth model stays live whether or not its panel is open. The
        // panel is a window of its own, so a change repaints it and never the
        // bar: nothing in the bar renders Bluetooth yet.
        if (gBluetooth.Poll()) gBluetoothPanel.Refresh();
        if (dirty) Paint(hwnd);
        gVolumePopover.Tick();
        gNetworkPanel.Tick();
        gBluetoothPanel.Tick();
        // The radio can also be switched from Windows itself; the panel is
        // repainted only when the cached state actually moved.
        if (gRadio.Poll()) gNetworkPanel.Refresh();
        UpdateForFullscreen(hwnd);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        // The system sends this before the click activates the bar, and that
        // activation is what closes an open panel. This is the last point that
        // still sees which panel the click found open.
        gOpenPanel = OpenPanel();
        gPressedSlot = Slot::None;
        // Activating the bar is what grants this process the foreground, which
        // is what lets the panel's SetForegroundWindow succeed.
        return MA_ACTIVATE;
    case WM_MOUSEMOVE: {
        if (!gTrackingMouse) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            gTrackingMouse = TrackMouseEvent(&track) != FALSE;
        }
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        if (gBar.OnMouseMove(point.x, point.y)) Paint(hwnd);
        return 0;
    }
    case WM_MOUSELEAVE:
        gTrackingMouse = false;
        if (gBar.OnMouseLeave()) Paint(hwnd);
        return 0;
    case WM_LBUTTONDOWN: {
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        gPressedSlot = gBar.SlotAt(point.x, point.y);
        // A press on a bar that is already active may not have had a
        // WM_MOUSEACTIVATE; the panel is still visible then, so trust it.
        if (PanelVisible(gPressedSlot)) gOpenPanel = gPressedSlot;
        return 0;
    }
    case WM_LBUTTONUP: {
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        const Slot slot = gBar.SlotAt(point.x, point.y);
        // Closing is decided by what the user can see: if that slot's panel is on
        // screen, or it was the panel the click found open before activation hid
        // it, the click closes it. Anything else opens it. Relying on the
        // bookkeeping alone let a panel that hides itself on deactivation reopen
        // instead of toggling.
        // The press record is a nicety, not a requirement: Windows does not always
        // deliver WM_LBUTTONDOWN for the second click on an already-active bar.
        // Without this allowance the toggle silently degraded into "open again".
        const bool pressed = gPressedSlot == Slot::None || gPressedSlot == slot;
        const bool closing =
            slot != Slot::None && pressed &&
            (slot == gOpenPanel || PanelVisible(slot));
        gPressedSlot = Slot::None;
        gOpenPanel = Slot::None;

        switch (slot) {
        case Slot::Volume:
            if (closing) {
                gVolumePopover.Hide();
            } else {
                ShowVolumePopover(hwnd);
            }
            break;
        case Slot::Network:
            if (closing) {
                gNetworkPanel.Hide();
            } else {
                ShowNetworkPopover(hwnd);
            }
            break;
        case Slot::Mic:
            // No panel: the click mutes or unmutes the capture endpoint and the
            // bar repaints only when the endpoint accepted the change.
            if (gAudio.ToggleMic()) Paint(hwnd);
            break;
        case Slot::Bluetooth:
            if (closing) {
                gBluetoothPanel.Hide();
            } else {
                ShowBluetoothPopover(hwnd);
            }
            break;
        case Slot::None:
            break;
        }
        return 0;
    }
    case WM_DISPLAYCHANGE:
        platform::ReserveSpace(hwnd, WindowHeightPx(hwnd));
        Paint(hwnd);
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        gSurface.Detach(gDevice);
        gVolumePopover.Hide();
        gNetworkPanel.Hide();
        gBluetoothPanel.Hide();
        platform::ReserveSpace(hwnd, WindowHeightPx(hwnd));
        Paint(hwnd);
        return 0;
    }
    case WM_RBUTTONUP:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        platform::UnregisterAppBar(hwnd);
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    using namespace bruma;

    core::Log(L"app: start, log at %s", core::LogPath());
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Core Audio needs an apartment; the bar runs on the UI thread.
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        core::Log(L"app: CoInitializeEx failed");
        return 1;
    }

    if (!gDevice.Create()) {
        MessageBoxW(nullptr, L"Failed to create the Direct3D/DirectComposition device.", L"Bruma",
                    MB_ICONERROR);
        return 1;
    }
    gAudio.Init();
    gAudio.InitCapture();
    gNetwork.Init();
    // Needs the apartment CoInitializeEx already set up; no winrt::init_apartment.
    gBluetooth.Init();
    gRadio.Init();
    if (!gBar.Init(gDevice, gAudio, gNetwork)) {
        MessageBoxW(nullptr, L"Failed to create text resources.", L"Bruma", MB_ICONERROR);
        return 1;
    }
    if (!gVolumePopover.Create(gDevice, instance, gAudio)) {
        core::Log(L"app: volume popover create failed");
    }
    if (!gNetworkPanel.Create(gDevice, instance, gNetwork, gRadio)) {
        core::Log(L"app: network panel create failed");
    }
    if (!gBluetoothPanel.Create(gDevice, instance, gBluetooth)) {
        core::Log(L"app: bluetooth panel create failed");
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass)) return 1;

    const RECT monitor = platform::MonitorRect(nullptr);
    const int height =
        MulDiv(static_cast<int>(kWindowHeightDip), static_cast<int>(GetDpiForSystem()), 96);

    // The bar takes the foreground on a click: a panel can only be moved to the
    // foreground by the process that already owns it, and this click is what
    // gives that ownership. Windows refuses SetForegroundWindow otherwise, and
    // the panel is shown as a background window and closes on its own
    // deactivation before it is ever visible.
    HWND hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, kClassName, L"Bruma",
        WS_POPUP, monitor.left, monitor.top, monitor.right - monitor.left, height, nullptr,
        nullptr, instance, nullptr);
    if (!hwnd) {
        core::Log(L"app: CreateWindowExW failed");
        return 1;
    }

    if (!platform::RegisterAppBar(hwnd)) core::Log(L"app: appbar registration failed");
    platform::ReserveSpace(hwnd, WindowHeightPx(hwnd));

    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    Paint(hwnd);
    SetTimer(hwnd, kTimerId, kTimerMs, nullptr);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    gNetwork.Shutdown();
    // Release the watcher before the apartment goes away.
    gBluetooth.Shutdown();
    gRadio.Shutdown();
    CoUninitialize();
    return 0;
}
