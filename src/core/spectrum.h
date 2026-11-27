#pragma once

namespace bruma::core {

inline constexpr int kSpectrumBands = 7;
inline constexpr int kSpectrumWindow = 1024; // samples per analysis, a power of two

// Splits the last kSpectrumWindow mono samples (fewer are padded with silence) into
// kSpectrumBands bands, low to high pitch, each from 0 (silent) to 1 (loud). The bands are
// log-spaced from 40 Hz to 12 kHz and the level is on a decibel scale, which is how a
// spectrum bar reads. Pure, so it is tested without any audio device.
void ComputeSpectrum(const float* samples, int count, int sampleRate, float bands[kSpectrumBands]);

} // namespace bruma::core
