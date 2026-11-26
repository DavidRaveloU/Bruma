#include "platform/tray_icon.h"

#include <algorithm>
#include <cstring>

namespace bruma::platform {

namespace {

// Fills the image with an opaque grey level, draws the icon over it, copies it out.
bool DrawOver(HDC dc, HBITMAP dib, void* bits, HICON icon, int px, std::uint8_t level,
              std::vector<std::uint8_t>& out) {
    const size_t size = static_cast<size_t>(px) * static_cast<size_t>(px) * 4;
    auto* pixels = static_cast<std::uint8_t*>(bits);
    for (size_t i = 0; i < size; i += 4) {
        pixels[i] = pixels[i + 1] = pixels[i + 2] = level;
        pixels[i + 3] = 0xFF;
    }
    HGDIOBJ previous = SelectObject(dc, dib);
    const BOOL drawn = DrawIconEx(dc, 0, 0, icon, px, px, 0, nullptr, DI_NORMAL);
    GdiFlush();
    SelectObject(dc, previous);
    if (!drawn) return false;
    out.assign(pixels, pixels + size);
    return true;
}

} // namespace

bool RenderIcon(HICON icon, int px, std::vector<std::uint8_t>& bgra) {
    if (!icon || px <= 0) return false;

    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = px;
    info.bmiHeader.biHeight = -px; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);

    bool ok = false;
    if (dib && bits) {
        std::vector<std::uint8_t> onBlack;
        std::vector<std::uint8_t> onWhite;
        if (DrawOver(dc, dib, bits, icon, px, 0x00, onBlack) &&
            DrawOver(dc, dib, bits, icon, px, 0xFF, onWhite)) {
            bgra.resize(onBlack.size());
            for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
                // Over black each channel is the icon's own premultiplied colour; over
                // white it gains what the icon let through, 255 * (1 - alpha).
                int through = 0;
                for (int c = 0; c < 3; ++c) through += onWhite[i + c] - onBlack[i + c];
                const int alpha = std::clamp(255 - through / 3, 0, 255);
                for (int c = 0; c < 3; ++c) {
                    bgra[i + c] = static_cast<std::uint8_t>(std::min<int>(onBlack[i + c], alpha));
                }
                bgra[i + 3] = static_cast<std::uint8_t>(alpha);
            }
            ok = true;
        }
    }

    if (dib) DeleteObject(dib);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    return ok;
}

} // namespace bruma::platform
