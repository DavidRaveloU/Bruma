#include <windows.h>
#include <cstdio>

#include "bar/bar.h"
#include "gfx/surface.h"

namespace {

gfx::Device gDev;
gfx::Surface gSurf;
bar::Bar gBar;

constexpr wchar_t kClassName[] = L"BrumaBar";
constexpr int kHeightDip = 56;
constexpr wchar_t kLogPath[] = L"C:\\Users\\David\\AppData\\Local\\Temp\\opencode\\bruma.log";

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
        Log(L"attach ok %dx%d dpi=%u", rc.right, rc.bottom, dpi);
    } else if (!gSurf.Resize(gDev, rc.right, rc.bottom)) {
        Log(L"resize FAILED %dx%d", rc.right, rc.bottom);
        return;
    }

    const bool painted = gBar.Paint(gDev, gSurf);
    if (!painted) Log(L"paint FAILED");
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
    case WM_TIMER:
        if (gBar.Tick()) Paint(hwnd);
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Paint(hwnd);
        return 0;
    }
    case WM_RBUTTONUP:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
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
    Log(L"device ok");
    if (!gBar.Init(gDev)) {
        Log(L"bar init FAILED");
        MessageBoxW(nullptr, L"Failed to create text resources.", L"Bruma", MB_ICONERROR);
        return 1;
    }
    Log(L"bar init ok");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) return 1;

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);

    UINT dpi = GetDpiForSystem();
    const int height = MulDiv(kHeightDip, static_cast<int>(dpi), 96);

    HWND hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP,
        kClassName, L"Bruma", WS_POPUP, wa.left, wa.top, wa.right - wa.left, height, nullptr,
        nullptr, inst, nullptr);
    if (!hwnd) {
        Log(L"CreateWindow FAILED err=%lu", GetLastError());
        return 1;
    }
    Log(L"window ok %dx%d at (%ld,%ld) dpi=%u", wa.right - wa.left, height, wa.left, wa.top, dpi);

    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    Paint(hwnd);
    SetTimer(hwnd, 1, 1000, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
