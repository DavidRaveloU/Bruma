#pragma once
#include <windows.h>
#include <d2d1.h>
#include <d2d1_1.h>
#include <wrl/client.h>

#include <unordered_map>
#include <vector>

namespace bruma::shell {

// The tray icons as Direct2D images in the bar's single ink: each app's icon is
// drawn once, turned into a silhouette (core::ToInk) and kept until the icon goes.
// Shared by the bar and the tray panel so an icon looks the same in both.
class TrayImages {
public:
    // The image for `icon`, made on first use. Null when the icon could not be drawn;
    // that failure is remembered, so a bad icon is not retried on every paint.
    ID2D1Bitmap* Get(ID2D1DeviceContext* context, HICON icon);

    // Forgets every image whose icon is not in `keep`.
    void Retain(const std::vector<HICON>& keep);
    void Clear() { images_.clear(); }

private:
    std::unordered_map<HICON, Microsoft::WRL::ComPtr<ID2D1Bitmap>> images_;
};

} // namespace bruma::shell
