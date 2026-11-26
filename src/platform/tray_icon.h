#pragma once
#include <windows.h>

#include <cstdint>
#include <vector>

namespace bruma::platform {

// Draws `icon` into a `px` x `px` image as premultiplied B8G8R8A8, with the
// transparency the icon really has. Old icons carry a mask instead of an alpha
// channel, so the icon is drawn over black and over white and the alpha is read
// from how much the background shows through.
bool RenderIcon(HICON icon, int px, std::vector<std::uint8_t>& bgra);

} // namespace bruma::platform
