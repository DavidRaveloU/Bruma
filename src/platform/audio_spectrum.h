#pragma once
#include <memory>

#include "core/spectrum.h"

namespace bruma::platform {

// A live spectrum of what the system is playing (WASAPI loopback on the default output),
// computed on a worker thread. The capture only runs while somebody keeps asking: each
// Bands() call keeps it alive for a couple of seconds, and it lets go of the device after.
class AudioSpectrum {
public:
    AudioSpectrum();
    ~AudioSpectrum();
    AudioSpectrum(const AudioSpectrum&) = delete;
    AudioSpectrum& operator=(const AudioSpectrum&) = delete;

    void Start();
    void Stop();

    // The latest bands, 0 to 1 each, low to high pitch.
    void Bands(float out[core::kSpectrumBands]);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
