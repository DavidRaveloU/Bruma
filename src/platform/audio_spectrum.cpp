#include "platform/audio_spectrum.h"

#include <windows.h>
#include <audioclient.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

constexpr long long kKeepAliveMs = 1500;
constexpr auto kIdleSleep = std::chrono::milliseconds(120);
constexpr auto kRetrySleep = std::chrono::milliseconds(800);
constexpr auto kFrame = std::chrono::milliseconds(16);
// With no packets (nothing playing) the window is fed this much silence per frame, so the
// bars fall instead of freezing on the last sound.
constexpr int kSilencePerFrame = 800;

} // namespace

struct AudioSpectrum::Impl {
    std::mutex mutex;
    std::thread thread;
    std::atomic<bool> stop{false};
    std::atomic<long long> lastAskMs{0};
    float bands[core::kSpectrumBands]{};

    static long long NowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
    }

    void Publish(const float* values) {
        std::lock_guard<std::mutex> lock(mutex);
        std::copy(values, values + core::kSpectrumBands, bands);
    }

    void Run() {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        ComPtr<IAudioClient> client;
        ComPtr<IAudioCaptureClient> capture;
        WAVEFORMATEX* format = nullptr;
        bool isFloat = true;
        int channels = 2;
        int bits = 32;
        int rate = 48000;
        std::vector<float> ring(core::kSpectrumWindow * 2, 0.0f);
        size_t filled = 0; // samples held in the ring, at its tail

        const auto close = [&] {
            if (client) client->Stop();
            capture.Reset();
            client.Reset();
            if (format) {
                CoTaskMemFree(format);
                format = nullptr;
            }
        };
        const auto push = [&](float sample) {
            if (filled < ring.size()) {
                ring[filled++] = sample;
            } else {
                std::memmove(ring.data(), ring.data() + 1, (ring.size() - 1) * sizeof(float));
                ring.back() = sample;
            }
        };
        const auto open = [&]() -> bool {
            ComPtr<IMMDeviceEnumerator> enumerator;
            ComPtr<IMMDevice> device;
            if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))) ||
                FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
                FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) ||
                FAILED(client->GetMixFormat(&format))) {
                close();
                return false;
            }
            // 200 ms of buffer is plenty: it is drained every few milliseconds.
            if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, format,
                                          nullptr)) ||
                FAILED(client->GetService(IID_PPV_ARGS(&capture))) || FAILED(client->Start())) {
                close();
                return false;
            }
            channels = std::max<int>(1, format->nChannels);
            bits = format->wBitsPerSample;
            rate = static_cast<int>(format->nSamplesPerSec);
            isFloat = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
            if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->cbSize >= 22) {
                isFloat = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format)->SubFormat ==
                          KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
            }
            return true;
        };

        while (!stop.load()) {
            const bool wanted = NowMs() - lastAskMs.load() < kKeepAliveMs;
            if (!wanted) {
                if (client) {
                    close();
                    filled = 0;
                    const float zeros[core::kSpectrumBands] = {};
                    Publish(zeros);
                }
                std::this_thread::sleep_for(kIdleSleep);
                continue;
            }
            if (!client && !open()) {
                std::this_thread::sleep_for(kRetrySleep);
                continue;
            }

            bool gotAudio = false;
            bool broken = false;
            UINT32 packet = 0;
            while (SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                    broken = true;
                    break;
                }
                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                for (UINT32 f = 0; f < frames; ++f) {
                    float sum = 0.0f;
                    if (!silent) {
                        for (int c = 0; c < channels; ++c) {
                            const size_t at = static_cast<size_t>(f) * channels + c;
                            if (isFloat && bits == 32) {
                                sum += reinterpret_cast<const float*>(data)[at];
                            } else if (bits == 16) {
                                sum += reinterpret_cast<const short*>(data)[at] / 32768.0f;
                            } else if (bits == 32) {
                                sum += reinterpret_cast<const int*>(data)[at] / 2147483648.0f;
                            }
                        }
                    }
                    push(sum / static_cast<float>(channels));
                }
                capture->ReleaseBuffer(frames);
                gotAudio = true;
            }
            // The device went away (unplugged, default changed): reopen on the next turn.
            if (broken || FAILED(capture->GetNextPacketSize(&packet))) {
                close();
                continue;
            }
            if (!gotAudio) {
                for (int i = 0; i < kSilencePerFrame; ++i) push(0.0f);
            }

            float values[core::kSpectrumBands];
            core::ComputeSpectrum(ring.data(), static_cast<int>(filled), rate, values);
            Publish(values);
            std::this_thread::sleep_for(kFrame);
        }
        close();
        if (com) CoUninitialize();
    }
};

AudioSpectrum::AudioSpectrum() : impl_(std::make_unique<Impl>()) {}

AudioSpectrum::~AudioSpectrum() { Stop(); }

void AudioSpectrum::Start() {
    if (impl_->thread.joinable()) return;
    impl_->stop = false;
    impl_->thread = std::thread([this] { impl_->Run(); });
}

void AudioSpectrum::Stop() {
    impl_->stop = true;
    if (impl_->thread.joinable()) impl_->thread.join();
}

void AudioSpectrum::Bands(float out[core::kSpectrumBands]) {
    impl_->lastAskMs = Impl::NowMs();
    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::copy(impl_->bands, impl_->bands + core::kSpectrumBands, out);
}

} // namespace bruma::platform
