#include <windows.h>
#include <shellapi.h>
#include <cstdio>

#include "bar/bar.h"
#include "gfx/surface.h"
#include "theme.h"

namespace {

gfx::Device gDev;
gfx::Surface gSurf;
bar::Bar gBar;

constexpr wchar_t kClassName[] = L"BrumaBar";
constexpr wchar_t kLogPath[] = L"C:\\Users\\David\\AppData\\Local\\Temp\\opencode\\bruma.log";
constexpr UINT kAppBarMessage = WM_APP + 1;
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 250;

// Window footprint: 6 DIP above the bar, the bar, 6 DIP below it.
constexpr float kWindowHeightDip = theme::BarMarginY * 2.0f + theme::BarHeight;

bool gHiddenForFullscreen = false;

void Log(const wchar_t* fmt, ...) {
    wchar_t line[512]{};
    va_list args;
    va_start(args, fmt);
    vswprintf_s(line, fmt, args);
    va_end(args);

    FILE* f = nullptr;
    if (_wfopen_s(&f, kLogPath, L"a, ccs=UTF-8") == 0 && f) {
        fwprintf(f, L"%s\n", line);
        fclose(f);
    }
}

int WindowHeightPx(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    return MulDiv(static_cast<int>(kWindowHeightDip), static_cast<int>(dpi), 96);
}

RECT MonitorRect(HWND hwnd) {
    const HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    return mi.rcMonitor;
}

void Paint(HWND hwnd) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;

    if (!gSurf.Valid()) {
        if (!gSurf.Attach(gDev, hwnd, rc.right, rc.bottom, static_cast<float>(dpi))) {
            Log(L"attach FAILED %dx%d dpi=%u", rc.right, rc.bottom, dpi);
            return;
        }
    } else if (!gSurf.Resize(gDev, rc.right, rc.bottom)) {
        Log(L"resize FAILED %dx%d", rc.right, rc.bottom);
        return;
    }

    if (!gBar.Paint(gDev, gSurf)) Log(L"paint FAILED");
}

// Reserves a strip at the top of the primary monitor and moves the bar into it.
bool ReserveSpace(HWND hwnd) {
    const RECT mon = MonitorRect(hwnd);
    const int height = WindowHeightPx(hwnd);

    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd;
    abd.uEdge = ABE_TOP;
    abd.rc = {mon.left, mon.top, mon.right, mon.top + height};

    SHAppBarMessage(ABM_QUERYPOS, &abd);
    abd.rc.bottom = abd.rc.top + height;
    if (!SHAppBarMessage(ABM_SETPOS, &abd)) {
        Log(L"ABM_SETPOS FAILED");
        return false;
    }

    SetWindowPos(hwnd, HWND_TOPMOST, abd.rc.left, abd.rc.top, abd.rc.right - abd.rc.left,
                 abd.rc.bottom - abd.rc.top, SWP_NOACTIVATE);
    return true;
}

bool RegisterAppBar(HWND hwnd) {
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd;
    abd.uCallbackMessage = kAppBarMessage;
    if (!SHAppBarMessage(ABM_NEW, &abd)) {
        Log(L"ABM_NEW FAILED");
        return false;
    }
    return ReserveSpace(hwnd);
}

void UnregisterAppBar(HWND hwnd) {
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = hwnd;
    SHAppBarMessage(ABM_REMOVE, &abd);
}

bool ForegroundIsFullscreen(HWND self) {
    HWND fg = GetForegroundWindow();
    if (!fg || fg == self || !IsWindowVisible(fg)) return false;

    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
        wcscmp(cls, L"Shell_TrayWnd") == 0) {
        return false;
    }

    RECT r{};
    if (!GetWindowRect(fg, &r)) return false;

    const HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;

    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top &&
           r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
}

void UpdateForFullscreen(HWND hwnd) {
    const bool fullscreen = ForegroundIsFullscreen(hwnd);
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

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case kAppBarMessage:
        switch (lParam) {
        case ABN_POSCHANGED:
            ReserveSpace(hwnd);
            Paint(hwnd);
            break;
        case ABN_FULLSCREENAPP:
            UpdateForFullscreen(hwnd);
            break;
        default:
            break;
        }
        return 0;
    case WM_TIMER:
        if (gBar.Tick()) Paint(hwnd);
        UpdateForFullscreen(hwnd);
        return 0;
    case WM_DISPLAYCHANGE:
        ReserveSpace(hwnd);
        Paint(hwnd);
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        gSurf.Detach(gDev);
        ReserveSpace(hwnd);
        Paint(hwnd);
        return 0;
    }
    case WM_RBUTTONUP:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        UnregisterAppBar(hwnd);
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    Log(L"--- start ---");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if (!gDev.Create()) {
        Log(L"device FAILED");
        MessageBoxW(nullptr, L"Failed to create the Direct3D/DirectComposition device.",
                    L"Bruma", MB_ICONERROR);
        return 1;
    }
    if (!gBar.Init(gDev)) {
        Log(L"bar init FAILED");
        MessageBoxW(nullptr, L"Failed to create text resources.", L"Bruma", MB_ICONERROR);
        return 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) return 1;

    const RECT mon = MonitorRect(nullptr);
    const int height = MulDiv(static_cast<int>(kWindowHeightDip),
                              static_cast<int>(GetDpiForSystem()), 96);

    HWND hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP,
        kClassName, L"Bruma", WS_POPUP, mon.left, mon.top, mon.right - mon.left, height, nullptr,
        nullptr, inst, nullptr);
    if (!hwnd) {
        Log(L"CreateWindow FAILED err=%lu", GetLastError());
        return 1;
    }

    if (!RegisterAppBar(hwnd)) Log(L"appbar registration failed (bar still shows)");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    Paint(hwnd);
    SetTimer(hwnd, kTimerId, kTimerMs, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
