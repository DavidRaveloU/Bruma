#pragma once

namespace bruma::core {

// The lowest level the slider can pick. Zero would switch the backlight off on many
// panels with nothing on screen to bring it back.
inline constexpr float kMinBrightness = 0.05f;

// A requested level, kept inside [kMinBrightness, 1].
float ClampBrightness(float level);

// A monitor reports brightness as a raw value inside its own [lo, hi] range (DDC/CI
// monitors differ: 0-100, 0-255, 20-80). These map that range to and from the 0..1
// the Control Center works in. A degenerate range (hi <= lo) reads as 0.
float BrightnessFromRaw(unsigned raw, unsigned lo, unsigned hi);
unsigned BrightnessToRaw(float level, unsigned lo, unsigned hi);

} // namespace bruma::core
