#pragma once
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "core/audio_output.h"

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
    // Also follows the default output: when Windows (or another app) switches it,
    // the volume and mute state move to the new device.
    bool Poll();

    // Active playback devices, the current default marked. Enumerates on the
    // calling thread; a few milliseconds, so call it on open, not per frame.
    std::vector<core::AudioOutput> Outputs() const;

    // Makes `id` the default output for every role. Windows has no public API for
    // this: it goes through IPolicyConfig, the interface the Sound settings page
    // itself uses, which Microsoft does not document and could change.
    bool SetDefaultOutput(const std::wstring& id);

    // Bumped whenever the default output changed, so a panel can tell its list of
    // outputs is stale.
    unsigned OutputRevision() const { return outputRevision_; }

private:
    // Binds endpoint_ to the current default render device.
    bool BindOutput();

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator_;
    std::wstring boundId_;
    unsigned outputRevision_ = 0;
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
