#include "shell/tray_images.h"

#include <algorithm>
#include <cstdint>

#include "core/tray_glyph.h"
#include "platform/tray_icon.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace {

// Drawn at twice the bar's icon size so it scales down cleanly at any DPI.
constexpr int kImagePx = 32;

// The bar's text colour, as bytes: the ink every tray icon is drawn in.
core::Rgb Ink() {
    const D2D1_COLOR_F& color = ui::theme::Text;
    return core::Rgb{static_cast<std::uint8_t>(color.r * 255.0f + 0.5f),
                     static_cast<std::uint8_t>(color.g * 255.0f + 0.5f),
                     static_cast<std::uint8_t>(color.b * 255.0f + 0.5f)};
}

} // namespace

ID2D1Bitmap* TrayImages::Get(ID2D1DeviceContext* context, HICON icon) {
    const auto found = images_.find(icon);
    if (found != images_.end()) return found->second.Get();

    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
    std::vector<std::uint8_t> pixels;
    if (platform::RenderIcon(icon, kImagePx, pixels)) {
        core::ToInk(pixels, Ink());
        context->CreateBitmap(
            D2D1::SizeU(kImagePx, kImagePx), pixels.data(), kImagePx * 4,
            D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            bitmap.GetAddressOf());
    }
    return images_.emplace(icon, bitmap).first->second.Get();
}

void TrayImages::Retain(const std::vector<HICON>& keep) {
    for (auto it = images_.begin(); it != images_.end();) {
        if (std::find(keep.begin(), keep.end(), it->first) == keep.end()) {
            it = images_.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace bruma::shell
