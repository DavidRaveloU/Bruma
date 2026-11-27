#include "core/spectrum.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace bruma::core {

namespace {

constexpr double kPi = 3.14159265358979323846;
// Band edges in Hz: kSpectrumBands + 1 of them.
constexpr double kEdges[kSpectrumBands + 1] = {40.0, 110.0, 250.0, 550.0, 1200.0, 2600.0, 5500.0, 12000.0};
// A bin at -66 dB or less is silence; at -12 dB or more it is full scale.
constexpr double kFloorDb = -66.0;
constexpr double kCeilDb = -12.0;

// Iterative radix-2 FFT, in place; the size is a power of two.
void Fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double angle = -2.0 * kPi / static_cast<double>(len);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (size_t start = 0; start < n; start += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<double> u = a[start + k];
                const std::complex<double> v = a[start + k + len / 2] * w;
                a[start + k] = u + v;
                a[start + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}

} // namespace

void ComputeSpectrum(const float* samples, int count, int sampleRate, float bands[kSpectrumBands]) {
    std::fill(bands, bands + kSpectrumBands, 0.0f);
    if (!samples || count <= 0 || sampleRate <= 0) return;

    const int n = kSpectrumWindow;
    std::vector<std::complex<double>> data(static_cast<size_t>(n));
    const int used = std::min(count, n);
    const float* tail = samples + (count - used);
    double windowSum = 0.0;
    for (int i = 0; i < used; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (n - 1));
        data[static_cast<size_t>(i)] = tail[i] * w;
        windowSum += w;
    }
    if (windowSum <= 0.0) return;
    Fft(data);

    const double binHz = static_cast<double>(sampleRate) / n;
    const double nyquist = sampleRate * 0.5;
    for (int band = 0; band < kSpectrumBands; ++band) {
        const double hi = std::min(kEdges[band + 1], nyquist);
        int first = static_cast<int>(std::ceil(kEdges[band] / binHz));
        int last = static_cast<int>(std::floor(hi / binHz));
        first = std::max(first, 1);
        last = std::min(std::max(last, first), n / 2 - 1);
        double peak = 0.0;
        for (int k = first; k <= last; ++k) {
            // A sine of amplitude A reads A once the window's gain is divided out.
            peak = std::max(peak, 2.0 * std::abs(data[static_cast<size_t>(k)]) / windowSum);
        }
        const double db = 20.0 * std::log10(peak + 1e-9);
        bands[band] = static_cast<float>(std::clamp((db - kFloorDb) / (kCeilDb - kFloorDb), 0.0, 1.0));
    }
}

} // namespace bruma::core
