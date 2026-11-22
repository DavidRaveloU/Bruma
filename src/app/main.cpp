#include <windows.h>
#include <shellapi.h>

#include "core/log.h"
#include "gfx/device.h"
#include "platform/appbar.h"
#include "platform/audio.h"
#include "platform/display.h"
#include "platform/network.h"
#include "platform/radio.h"
#include "shell/bar/bar.h"
#include "shell/network_panel.h"
#include "shell/volume_popover.h"
#include "ui/theme.h"

namespace {

bruma::gfx::Device gDevice;
bruma::gfx::Surface gSurface;
bruma::shell::Bar gBar;
bruma::shell::VolumePopover gVolumePopover;
bruma::shell::NetworkPanel gNetworkPanel;
bruma::platform::Audio gAudio;
bruma::platform::Network gNetwork;
bruma::platform::Radio gRadio;

constexpr wchar_t kClassName[] = L"BrumaBar";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 250;
constexpr UINT_PTR kShowTimerId = 2;
constexpr UINT_PTR kNetworkShowTimerId = 3;
constexpr UINT kShowDelayMs = 200;
constexpr float kWindowHeightDip =
    bruma::ui::theme::BarMarginY * 2.0f + bruma::ui::theme::BarHeight;

bool gHiddenForFullscreen = false;
bool gTrackingMouse = false;
bool gShowPending = false;
bool gNetworkShowPending = false;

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

void ShowVolumePopover(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    // One floating panel at a time: the two slots are neighbours.
    gNetworkPanel.Hide();
    gVolumePopover.Show(static_cast<float>(dpi), VolumeIconRectPx(hwnd, dpi), bar);
}

void ShowNetworkPopover(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    gVolumePopover.Hide();
    gNetworkPanel.Show(static_cast<float>(dpi), NetworkIconRectPx(hwnd, dpi), bar);
}

// Arms the one-shot show delay while the pointer rests on the volume slot, and
// disarms it as soon as the pointer leaves.
void SyncVolumePopover(HWND hwnd) {
    if (gBar.HoveringVolume()) {
        if (!gVolumePopover.Visible() && !gShowPending) {
            gShowPending = SetTimer(hwnd, kShowTimerId, kShowDelayMs, nullptr) != 0;
        }
        return;
    }
    if (gShowPending) {
        KillTimer(hwnd, kShowTimerId);
        gShowPending = false;
    }
}

// Same delay for the network slot, on its own timer so both can be armed without
// one cancelling the other.
void SyncNetworkPopover(HWND hwnd) {
    if (gBar.HoveringNetwork()) {
        if (!gNetworkPanel.Visible() && !gNetworkShowPending) {
            gNetworkShowPending =
                SetTimer(hwnd, kNetworkShowTimerId, kShowDelayMs, nullptr) != 0;
        }
        return;
    }
    if (gNetworkShowPending) {
        KillTimer(hwnd, kNetworkShowTimerId);
        gNetworkShowPending = false;
    }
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
        if (wParam == kShowTimerId) {
            KillTimer(hwnd, kShowTimerId);
            gShowPending = false;
            // The bar may have been hidden (fullscreen app) while the delay ran.
            if (IsWindowVisible(hwnd) && gBar.HoveringVolume()) ShowVolumePopover(hwnd);
            return 0;
        }
        if (wParam == kNetworkShowTimerId) {
            KillTimer(hwnd, kNetworkShowTimerId);
            gNetworkShowPending = false;
            if (IsWindowVisible(hwnd) && gBar.HoveringNetwork()) ShowNetworkPopover(hwnd);
            return 0;
        }
        bool dirty = gBar.Tick();
        if (gBar.RefreshSystemState()) dirty = true;
        if (dirty) Paint(hwnd);
        gVolumePopover.Tick();
        gNetworkPanel.Tick();
        // The radio can also be switched from Windows itself; the panel is
        // repainted only when the cached state actually moved.
        if (gRadio.Poll()) gNetworkPanel.Refresh();
        UpdateForFullscreen(hwnd);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        if (!gTrackingMouse) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            gTrackingMouse = TrackMouseEvent(&track) != FALSE;
        }
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        if (gBar.OnMouseMove(point.x, point.y)) Paint(hwnd);
        SyncVolumePopover(hwnd);
        SyncNetworkPopover(hwnd);
        return 0;
    }
    case WM_MOUSELEAVE:
        gTrackingMouse = false;
        if (gBar.OnMouseLeave()) Paint(hwnd);
        SyncVolumePopover(hwnd);
        SyncNetworkPopover(hwnd);
        return 0;
    case WM_LBUTTONUP: {
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        if (gBar.OnClick(point.x, point.y)) Paint(hwnd);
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
    gNetwork.Init();
    // Needs the apartment CoInitializeEx already set up; no winrt::init_apartment.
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

    HWND hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP,
        kClassName, L"Bruma", WS_POPUP, monitor.left, monitor.top, monitor.right - monitor.left,
        height, nullptr, nullptr, instance, nullptr);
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
    // Release the WinRT radio before the apartment goes away.
    gRadio.Shutdown();
    CoUninitialize();
    return 0;
}
