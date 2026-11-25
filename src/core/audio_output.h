#pragma once
#include <string>

namespace bruma::core {

// One playback device the user can send sound to.
struct AudioOutput {
    std::wstring id;   // the endpoint id Windows uses to name the device
    std::wstring name; // what the user knows it by, e.g. "Speakers (Realtek Audio)"
    bool active = false; // the default output: where sound goes now
};

} // namespace bruma::core
