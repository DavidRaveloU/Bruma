#include "platform/screen_capture.h"

#include <dwmapi.h>

#include <algorithm>
#include <cstring>

namespace bruma::platform {

namespace {

// The desktop and its wallpaper host: windows that cover every screen and are not "a window".
bool IsDesktopClass(HWND window) {
    wchar_t name[64] = {};
    GetClassNameW(window, name, 64);
    return wcscmp(name, L"Progman") == 0 || wcscmp(name, L"WorkerW") == 0;
}

struct WindowScan {
    std::vector<RECT>* out;
    DWORD ownProcess;
};

BOOL CALLBACK CollectWindow(HWND window, LPARAM param) {
    auto* scan = reinterpret_cast<WindowScan*>(param);
    if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;

    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == scan->ownProcess) return TRUE;

    BOOL cloaked = FALSE;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (cloaked) return TRUE;
    if (IsDesktopClass(window)) return TRUE;

    RECT frame{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame)))) {
        if (!GetWindowRect(window, &frame)) return TRUE;
    }
    // Slivers and tool strips are not something anyone means to capture.
    if (frame.right - frame.left < 32 || frame.bottom - frame.top < 32) return TRUE;
    scan->out->push_back(frame);
    return TRUE;
}

BOOL CALLBACK CollectMonitor(HMONITOR, HDC, LPRECT rect, LPARAM param) {
    reinterpret_cast<std::vector<RECT>*>(param)->push_back(*rect);
    return TRUE;
}

} // namespace

Frame CaptureVirtualDesktop() {
    Frame frame;
    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (width <= 0 || height <= 0) return frame;

    HDC screen = GetDC(nullptr);
    if (!screen) return frame;
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = memory ? CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (bitmap && bits) {
        const HGDIOBJ previous = SelectObject(memory, bitmap);
        // CAPTUREBLT includes layered windows, which is most of what Bruma draws.
        if (BitBlt(memory, 0, 0, width, height, screen, x, y, SRCCOPY | CAPTUREBLT)) {
            frame.x = x;
            frame.y = y;
            frame.width = width;
            frame.height = height;
            frame.bgra.resize(static_cast<size_t>(width) * height * 4);
            std::memcpy(frame.bgra.data(), bits, frame.bgra.size());
            // GDI leaves alpha at zero; the picture is opaque.
            for (size_t i = 3; i < frame.bgra.size(); i += 4) frame.bgra[i] = 0xFF;
        }
        SelectObject(memory, previous);
    }
    if (bitmap) DeleteObject(bitmap);
    if (memory) DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return frame;
}

Frame CropFrame(const Frame& frame, RECT area) {
    Frame out;
    if (!frame.Valid()) return out;
    const int left = std::max<int>(area.left, frame.x);
    const int top = std::max<int>(area.top, frame.y);
    const int right = std::min<int>(area.right, frame.x + frame.width);
    const int bottom = std::min<int>(area.bottom, frame.y + frame.height);
    if (right <= left || bottom <= top) return out;

    out.x = left;
    out.y = top;
    out.width = right - left;
    out.height = bottom - top;
    out.bgra.resize(static_cast<size_t>(out.width) * out.height * 4);
    const size_t rowBytes = static_cast<size_t>(out.width) * 4;
    for (int row = 0; row < out.height; ++row) {
        const size_t from = (static_cast<size_t>(top - frame.y + row) * frame.width + (left - frame.x)) * 4;
        std::memcpy(out.bgra.data() + static_cast<size_t>(row) * rowBytes, frame.bgra.data() + from, rowBytes);
    }
    return out;
}

std::vector<RECT> MonitorRects() {
    std::vector<RECT> out;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&out));
    return out;
}

std::vector<RECT> VisibleWindowRects() {
    std::vector<RECT> out;
    WindowScan scan{&out, GetCurrentProcessId()};
    EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&scan)); // top of the z-order first
    return out;
}

} // namespace bruma::platform
