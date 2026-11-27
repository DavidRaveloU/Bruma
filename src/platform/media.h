#pragma once
#include <cstdint>
#include <memory>
#include <string>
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

    // Every app with a media session. The island follows the last one to start
    // playing; Select makes it follow another one instead (an index into this list)
    // until a different app starts playing.
    std::vector<core::MediaSource> Sources() const;
    void Select(int index);

    // Where the track is now. While it plays the position runs on from the app's last
    // report, so the progress bar moves smoothly between polls.
    core::MediaTimeline Timeline() const;

    // The cover last handed over by TakeArt, kept for the panel that draws it large.
    const std::vector<std::uint8_t>& Art() const { return heldArt_; }
    int ArtPx() const { return heldArtPx_; }
    // Counts the covers handed over, so a panel can tell a new one from the same one even
    // when the buffer was reused.
    unsigned ArtVersion() const { return heldArtVersion_; }

    // Controls for the current session; they do nothing when there is none or the
    // app does not offer them.
    void PlayPause();
    // Jumps to `positionMs` in the track. The position shown follows at once instead of
    // waiting for the app to report it.
    void Seek(long long positionMs);
    void Next();
    void Previous();
    // The same for the session of one app, by its id, whether or not the island follows it.
    void PlayPause(const std::wstring& sourceId);
    void Next(const std::wstring& sourceId);
    void Previous(const std::wstring& sourceId);
    void SetShuffle(bool on);
    // One of core::kRepeat*.
    void SetRepeat(int mode);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::vector<std::uint8_t> heldArt_;
    int heldArtPx_ = 0;
    unsigned heldArtVersion_ = 0;
};

} // namespace bruma::platform
