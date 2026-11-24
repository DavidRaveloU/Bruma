#pragma once
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

namespace bruma::platform {

// Default render endpoint (volume control) and default capture endpoint (the
// microphone icon in the bar).
// Requires COM to be initialized on the calling thread (apartment threaded).
class Audio {
public:
    bool Init();

    // The default capture endpoint. A missing microphone is not fatal: it is
    // logged once, MicMuted() stays false and ToggleMic() reports failure.
    bool InitCapture();
    // One definition of silence for every consumer: a hard mute or the bottom
    // of the scale, which the endpoint reports as ~0.008 rather than 0.0.
    static constexpr float kSilentLevel = 0.012f;

    bool Silent() const { return muted_ || level_ <= kSilentLevel; }

    bool Muted() const { return muted_; }
    bool ToggleMute();

    // Explicit mute state, e.g. to unmute when the user asks for sound elsewhere.
    bool SetMuted(bool muted);

    bool MicMuted() const { return micMuted_; }
    bool ToggleMic();

    // Master volume, 0..1. Cached; refreshed by Poll().
    float Level() const { return level_; }
    bool SetLevel(float scalar);

    // Re-reads both endpoints. Returns true when either visible state changed.
    bool Poll();

private:
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint_;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> capture_;
    bool muted_ = false;
    float level_ = 0.0f;
    bool valid_ = false;

    // Set from the setters so a change made through us is still reported by Poll:
    // the cache is already updated, so a comparison alone would see no change.
    bool pendingChange_ = false;
    bool micMuted_ = false;
    bool captureValid_ = false;
};

} // namespace bruma::platform
