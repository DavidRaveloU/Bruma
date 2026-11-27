#include "check.h"

#include <cmath>
#include <vector>

#include "core/spectrum.h"

using namespace bruma;

namespace {

std::vector<float> Sine(double hz, double amplitude, int rate, int count) {
    std::vector<float> out(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        out[static_cast<size_t>(i)] = static_cast<float>(amplitude * std::sin(2.0 * 3.14159265358979 * hz * i / rate));
    }
    return out;
}

int Loudest(const float* bands) {
    int best = 0;
    for (int i = 1; i < core::kSpectrumBands; ++i) {
        if (bands[i] > bands[best]) best = i;
    }
    return best;
}

} // namespace

void RunSpectrumTests() {
    float bands[core::kSpectrumBands];

    // Silence, no samples and nonsense rates are all flat zero.
    std::vector<float> quiet(2048, 0.0f);
    core::ComputeSpectrum(quiet.data(), static_cast<int>(quiet.size()), 48000, bands);
    for (float b : bands) CHECK(b == 0.0f);
    core::ComputeSpectrum(nullptr, 0, 48000, bands);
    for (float b : bands) CHECK(b == 0.0f);
    core::ComputeSpectrum(quiet.data(), 100, 0, bands);
    for (float b : bands) CHECK(b == 0.0f);

    // A pure tone lights the band that holds it, at both common rates, and every band stays
    // inside 0..1.
    const struct { double hz; int band; } tones[] = {{70.0, 0}, {160.0, 1}, {400.0, 2}, {800.0, 3},
                                                     {1800.0, 4}, {4000.0, 5}, {8000.0, 6}};
    for (int rate : {44100, 48000}) {
        for (const auto& tone : tones) {
            const std::vector<float> wave = Sine(tone.hz, 0.5, rate, 4096);
            core::ComputeSpectrum(wave.data(), static_cast<int>(wave.size()), rate, bands);
            CHECK(Loudest(bands) == tone.band);
            CHECK(bands[tone.band] > 0.8f);
            for (float b : bands) CHECK(b >= 0.0f && b <= 1.0f);
        }
    }

    // Louder reads higher, and fewer samples than a window still work.
    const std::vector<float> soft = Sine(800.0, 0.01, 48000, 1024);
    const std::vector<float> loud = Sine(800.0, 0.4, 48000, 1024);
    float softBands[core::kSpectrumBands];
    core::ComputeSpectrum(soft.data(), static_cast<int>(soft.size()), 48000, softBands);
    core::ComputeSpectrum(loud.data(), static_cast<int>(loud.size()), 48000, bands);
    CHECK(bands[3] > softBands[3]);
    const std::vector<float> shortWave = Sine(800.0, 0.5, 48000, 300);
    core::ComputeSpectrum(shortWave.data(), static_cast<int>(shortWave.size()), 48000, bands);
    for (float b : bands) CHECK(b >= 0.0f && b <= 1.0f);
}
