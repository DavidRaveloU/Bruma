#pragma once
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/lyrics.h"

namespace bruma::platform {

// What the lyrics of the song on show look like right now.
struct LyricsState {
    enum class Kind {
        Idle,     // no song, or lyrics are off
        Fetching, // looking them up
        Found,    // `lines` holds them
        NotFound, // the service has none for this song
        Failed,   // the lookup could not reach the service; it tries again
    };
    Kind kind = Kind::Idle;
    // Whether the lines carry timings (karaoke) or are plain text.
    bool synced = false;
    std::shared_ptr<const std::vector<core::LyricLine>> lines;
};

// Looks up the lyrics of the song that is playing on LRCLIB (lrclib.net, a free open
// database, no key), on a worker so the bar never waits on the network. The title,
// artist and length of the song are sent to it, and nothing else. Answers are kept in
// memory for the session, so replaying a song costs nothing; a lookup that could not
// reach the service is retried a few times a little later.
class LyricsService {
public:
    LyricsService() = default;
    ~LyricsService();
    LyricsService(const LyricsService&) = delete;
    LyricsService& operator=(const LyricsService&) = delete;

    void Start();

    // The song now playing (UI thread, cheap, called as often as is convenient). A
    // different song than the last call starts a lookup; `active` false means nothing
    // is playing.
    void Follow(bool active, const std::wstring& title, const std::wstring& artist,
                long long durationMs);

    LyricsState Current() const;
    // Changes whenever Current() would return something different.
    unsigned Revision() const;

private:
    struct Request {
        unsigned long long generation = 0;
        std::wstring title;
        std::wstring artist;
        int durationSec = 0;
    };

    void Run();
    // The lookup itself, off the lock. `generation` lets it give up when the song changed.
    LyricsState Lookup(const Request& request);
    bool Superseded(unsigned long long generation) const;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    std::thread worker_;

    std::wstring key_; // the song followed
    unsigned long long generation_ = 0;
    Request pending_;
    bool hasPending_ = false;
    LyricsState state_;
    unsigned revision_ = 0;
    std::map<std::wstring, LyricsState> cache_; // by song, found or not found
};

} // namespace bruma::platform
