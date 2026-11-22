#include <windows.h>
#include <shellapi.h>

#include "core/log.h"
#include "gfx/device.h"
#include "platform/appbar.h"
#include "platform/audio.h"
#include "platform/display.h"
#include "shell/bar/bar.h"
#include "ui/theme.h"

namespace {

bruma::gfx::Device gDevice;
bruma::gfx::Surface gSurface;
bruma::shell::Bar gBar;
bruma::platform::Audio gAudio;

constexpr wchar_t kClassName[] = L"BrumaBar";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 250;
constexpr float kWindowHeightDip =
    bruma::ui::theme::BarMarginY * 2.0f + bruma::ui::theme::BarHeight;

bool gHiddenForFullscreen = false;
bool gTrackingMouse = false;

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
        if (dirty) Paint(hwnd);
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
        return 0;
    }
    case WM_MOUSELEAVE:
        gTrackingMouse = false;
        if (gBar.OnMouseLeave()) Paint(hwnd);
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
    if (!gBar.Init(gDevice, gAudio)) {
        MessageBoxW(nullptr, L"Failed to create text resources.", L"Bruma", MB_ICONERROR);
        return 1;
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
    CoUninitialize();
    return 0;
}
