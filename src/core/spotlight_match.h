#pragma once
#include <string>

namespace bruma::core {

// How Spotlight prepares text for matching (see wox_match.h for the matcher). Pure, so it is tested.

// Lower case with the accents taken off ("Configuración" -> "configuracion"), so typing
// "configuracion" finds it and "CAFE" finds "Café". The same fold is applied to both sides.
std::wstring Fold(const std::wstring& text);

} // namespace bruma::core
