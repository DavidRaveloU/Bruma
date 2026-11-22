#pragma once
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

namespace bruma::platform {

// Default render endpoint, used for the volume control in the bar.
// Requires COM to be initialized on the calling thread (apartment threaded).
class Audio {
public:
    bool Init();

    bool Muted() const { return muted_; }
    bool ToggleMute();

    // Explicit mute state, e.g. to unmute when the user asks for sound elsewhere.
    bool SetMuted(bool muted);

    // Master volume, 0..1. Cached; refreshed by Poll().
    float Level() const { return level_; }
    bool SetLevel(float scalar);

    // Re-reads the endpoint state. Returns true when the visible state changed.
    bool Poll();

private:
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint_;
    bool muted_ = false;
    float level_ = 0.0f;
    bool valid_ = false;
};

} // namespace bruma::platform
