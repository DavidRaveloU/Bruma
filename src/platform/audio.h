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

    // Re-reads the endpoint state. Returns true when the visible state changed.
    bool Poll();

private:
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint_;
    bool muted_ = false;
    bool valid_ = false;
};

} // namespace bruma::platform
