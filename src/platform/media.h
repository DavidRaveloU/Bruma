#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/media.h"

namespace bruma::platform {

// What the system's media session is playing (the one Windows shows in its own
// volume flyout) and the controls for it. Reading goes through WinRT and can be
// slow, so a worker polls twice a second and hands over snapshots; the UI thread
// owns the object and never waits on the session.
class Media {
public:
    Media();
    ~Media();
    Media(const Media&) = delete;
    Media& operator=(const Media&) = delete;

    void Start();

    // The latest snapshot.
    core::MediaState State() const;

    // True once per new cover. `bgra` is premultiplied BGRA, `px` x `px`; a track
    // without a cover gives an empty buffer and px 0, so the old one is dropped.
    bool TakeArt(std::vector<std::uint8_t>& bgra, int& px);

    // Controls for the current session; they do nothing when there is none or the
    // app does not offer them.
    void PlayPause();
    void Next();
    void Previous();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
