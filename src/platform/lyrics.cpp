#include "platform/lyrics.h"

#include <windows.h>

#include <chrono>
#include <iterator>

#include "platform/http.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kHost[] = L"lrclib.net";
constexpr wchar_t kUserAgent[] = L"Bruma/1.0";
constexpr size_t kMaxBody = 1024 * 1024;
// A lookup that could not reach the service is tried again after these waits.
constexpr std::chrono::seconds kRetryAfter[] = {std::chrono::seconds(20), std::chrono::seconds(60),
                                                std::chrono::seconds(180)};
// A song shown for a moment (skipping through a playlist) is not worth a lookup.
constexpr std::chrono::milliseconds kSettle{600};
constexpr size_t kMaxCached = 64;

// Percent-encoded UTF-8, as a query component.
std::wstring Encode(const std::wstring& text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(size > 0 ? size : 0), '\0');
    if (size > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(),
                            size, nullptr, nullptr);
    }
    static const wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out;
    for (const unsigned char c : utf8) {
        const bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                          (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        if (safe) {
            out.push_back(static_cast<wchar_t>(c));
        } else {
            out.push_back(L'%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 15]);
        }
    }
    return out;
}

std::wstring KeyOf(const std::wstring& title, const std::wstring& artist) {
    return title + L"\n" + artist;
}

} // namespace

LyricsService::~LyricsService() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void LyricsService::Start() {
    if (worker_.joinable()) return;
    worker_ = std::thread([this] { Run(); });
}

LyricsState LyricsService::Current() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

unsigned LyricsService::Revision() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return revision_;
}

void LyricsService::Follow(bool active, const std::wstring& title, const std::wstring& artist,
                           long long durationMs) {
    const std::wstring key = active && !title.empty() ? KeyOf(title, artist) : std::wstring();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (key == key_) return;
        key_ = key;
        ++generation_;
        ++revision_;
        hasPending_ = false;
        state_ = LyricsState{};
        if (key.empty()) return;

        const auto cached = cache_.find(key);
        if (cached != cache_.end()) {
            state_ = cached->second;
            return;
        }
        state_.kind = LyricsState::Kind::Fetching;
        pending_ = Request{generation_, title, artist, static_cast<int>((durationMs + 500) / 1000)};
        hasPending_ = true;
    }
    wake_.notify_all();
}

bool LyricsService::Superseded(unsigned long long generation) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stop_ || generation != generation_;
}

LyricsState LyricsService::Lookup(const Request& request) {
    LyricsState result;
    result.kind = LyricsState::Kind::NotFound;
    core::LyricsPick pick;
    bool definitive = true;

    const std::wstring title = core::CleanLyricsTitle(request.title);
    const std::wstring artist = core::PrimaryLyricsArtist(request.artist);
    const std::wstring searchTitle = title.empty() ? request.title : title;
    const std::wstring searchArtist = artist.empty() ? request.artist : artist;

    // One quick retry on a transport failure before giving up on a request.
    const auto ask = [&](const std::wstring& path) {
        HttpReply reply = HttpGet(kHost, path, kUserAgent, kMaxBody);
        if (!reply.definitive() && !Superseded(request.generation)) {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait_for(lock, std::chrono::milliseconds(400), [this] { return stop_; });
            lock.unlock();
            if (!Superseded(request.generation)) {
                reply = HttpGet(kHost, path, kUserAgent, kMaxBody);
            }
        }
        return reply;
    };
    // False to stop the lookup here: the song changed, or the service did not answer.
    const auto consider = [&](const HttpReply& reply, bool trusted) {
        if (Superseded(request.generation)) return false;
        if (!reply.definitive()) {
            definitive = false;
            return false;
        }
        if (reply.ok()) {
            core::ConsiderLyricsBody(reply.body, searchTitle, searchArtist, request.durationSec,
                                     trusted, pick);
        }
        return true;
    };
    const auto haveSynced = [&] { return pick.found && pick.synced; };
    const auto duration = [&] {
        return request.durationSec > 0 ? L"&duration=" + std::to_wstring(request.durationSec)
                                       : std::wstring();
    };

    // 1) the song as reported, 2) as cleaned, 3) a search by text, 4) by title only (the
    // artist may be spelled differently, or wrong in the metadata).
    bool go = consider(ask(L"/api/get?track_name=" + Encode(request.title) + L"&artist_name=" +
                           Encode(request.artist) + duration()),
                       true);
    if (go && !haveSynced() && (searchTitle != request.title || searchArtist != request.artist)) {
        go = consider(ask(L"/api/get?track_name=" + Encode(searchTitle) + L"&artist_name=" +
                          Encode(searchArtist) + duration()),
                      true);
    }
    if (go && !haveSynced()) {
        go = consider(ask(L"/api/search?q=" + Encode(searchTitle + L" " + searchArtist)), false);
    }
    if (go && !haveSynced()) {
        go = consider(ask(L"/api/search?track_name=" + Encode(searchTitle)), false);
    }

    if (pick.found) {
        result.kind = LyricsState::Kind::Found;
        result.synced = pick.synced;
        result.lines =
            std::make_shared<const std::vector<core::LyricLine>>(std::move(pick.lines));
    } else if (!definitive) {
        result.kind = LyricsState::Kind::Failed;
    }
    return result;
}

void LyricsService::Run() {
    for (;;) {
        Request request;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || hasPending_; });
            if (stop_) return;
            // Let a song that is skipped through go by before asking about it.
            const unsigned long long seen = generation_;
            wake_.wait_for(lock, kSettle, [this, seen] { return stop_ || generation_ != seen; });
            if (stop_) return;
            if (!hasPending_ || generation_ != seen) continue;
            request = pending_;
            hasPending_ = false;
        }

        size_t attempt = 0;
        for (;;) {
            const LyricsState result = Lookup(request);
            std::unique_lock<std::mutex> lock(mutex_);
            if (stop_) return;
            if (request.generation != generation_) break; // the song changed meanwhile
            state_ = result;
            ++revision_;
            if (result.kind != LyricsState::Kind::Failed) {
                if (cache_.size() >= kMaxCached) cache_.clear();
                cache_[KeyOf(request.title, request.artist)] = result;
                break;
            }
            if (attempt >= std::size(kRetryAfter)) break;
            const auto wait = kRetryAfter[attempt++];
            const unsigned long long seen = generation_;
            wake_.wait_for(lock, wait, [this, seen] { return stop_ || generation_ != seen; });
            if (stop_) return;
            if (generation_ != seen) break;
            state_.kind = LyricsState::Kind::Fetching;
            ++revision_;
        }
    }
}

} // namespace bruma::platform
