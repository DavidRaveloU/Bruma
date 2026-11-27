#include "platform/media.h"

#include "core/cover.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include "core/log.h"

namespace bruma::platform {

namespace wmc = winrt::Windows::Media::Control;
namespace wgi = winrt::Windows::Graphics::Imaging;

namespace {

constexpr int kArtPx = 128;
constexpr int kCoverRechecks = 8; // at the poll rate, a few seconds
constexpr auto kPollEvery = std::chrono::milliseconds(500);

// The cover decoded to premultiplied BGRA at kArtPx; empty when it cannot be read.
std::vector<std::uint8_t> ReadArt(const wmc::GlobalSystemMediaTransportControlsSessionMediaProperties&
                                      properties) {
    std::vector<std::uint8_t> out;
    const auto thumbnail = properties.Thumbnail();
    if (!thumbnail) return out;
    const auto stream = thumbnail.OpenReadAsync().get();
    const auto decoder = wgi::BitmapDecoder::CreateAsync(stream).get();

    wgi::BitmapTransform transform;
    // Fill the square and crop the middle, so a wide or tall cover keeps its proportions.
    const core::CoverCrop crop = core::ComputeCoverCrop(decoder.PixelWidth(), decoder.PixelHeight(), kArtPx);
    transform.ScaledWidth(static_cast<uint32_t>(crop.scaledWidth));
    transform.ScaledHeight(static_cast<uint32_t>(crop.scaledHeight));
    transform.Bounds({static_cast<uint32_t>(crop.x), static_cast<uint32_t>(crop.y),
                      static_cast<uint32_t>(kArtPx), static_cast<uint32_t>(kArtPx)});
    transform.InterpolationMode(wgi::BitmapInterpolationMode::Fant);
    const auto data = decoder
                          .GetPixelDataAsync(wgi::BitmapPixelFormat::Bgra8,
                                             wgi::BitmapAlphaMode::Premultiplied, transform,
                                             wgi::ExifOrientationMode::IgnoreExifOrientation,
                                             wgi::ColorManagementMode::DoNotColorManage)
                          .get();
    const winrt::com_array<std::uint8_t> bytes = data.DetachPixelData();
    if (bytes.size() == static_cast<size_t>(kArtPx) * kArtPx * 4) out.assign(bytes.begin(), bytes.end());
    return out;
}

} // namespace

struct Media::Impl {
    mutable std::mutex mutex;
    std::condition_variable wake;
    bool stop = false;
    bool kick = false; // the UI asks for a poll now
    std::thread worker;

    core::MediaState state;
    std::vector<core::MediaSource> sources;
    std::wstring pinned; // the app the user picked, empty for none
    core::MediaClock clock; // where the track is, between the reports of the app
    wmc::GlobalSystemMediaTransportControlsSession session{nullptr};
    std::map<std::wstring, wmc::GlobalSystemMediaTransportControlsSession> byId; // every app's session
    std::vector<std::uint8_t> art;
    bool artReady = false;

    void Run() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment {
            ~Apartment() { winrt::uninit_apartment(); }
        } apartment;

        wmc::GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
        try {
            manager = wmc::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        } catch (...) {
            core::Log(L"media: no session manager");
            return;
        }

        std::unique_lock<std::mutex> lock(mutex);
        while (!stop) {
            kick = false;
            lock.unlock();
            Poll(manager);
            lock.lock();
            wake.wait_for(lock, kPollEvery, [this] { return stop || kick; });
        }
    }

    // What the worker knows between polls.
    std::wstring trackKey;
    int lastShuffleKey = -1; // logs a change of shuffle or repeat, to see what an app reports
    int coverRechecks = 0; // polls left in which the cover is read again after a track change
    unsigned long long startCounter = 0;
    std::map<std::wstring, unsigned long long> startedAt; // by app id
    std::map<std::wstring, bool> wasPlaying;
    std::wstring lastListing;

    void Poll(const wmc::GlobalSystemMediaTransportControlsSessionManager& manager) {
        std::vector<wmc::GlobalSystemMediaTransportControlsSession> everySession;
        core::MediaState next;
        long long reportedMs = 0;
        long long ageMs = 0;
        long long durationMs = 0;
        std::wstring clockKey;
        std::vector<std::uint8_t> cover;
        std::vector<core::MediaSource> list;
        bool coverRead = false;
        bool coverReread = false;
        wmc::GlobalSystemMediaTransportControlsSession current{nullptr};
        try {
            // Every app with a session, and which of them started playing last.
            std::vector<wmc::GlobalSystemMediaTransportControlsSession> sessions;
            bool newPlayer = false;
            for (const auto& candidate : manager.GetSessions()) {
                core::MediaSource source;
                source.id = candidate.SourceAppUserModelId().c_str();
                source.name = core::SourceName(source.id);
                source.playing =
                    candidate.GetPlaybackInfo().PlaybackStatus() ==
                    wmc::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                if (source.playing && !wasPlaying[source.id]) {
                    startedAt[source.id] = ++startCounter;
                    newPlayer = true;
                }
                wasPlaying[source.id] = source.playing;
                try {
                    const auto properties = candidate.TryGetMediaPropertiesAsync().get();
                    source.title = properties.Title().c_str();
                    source.artist = properties.Artist().c_str();
                } catch (...) {
                    // an app that does not answer is listed without a title
                }
                source.startedAt = startedAt[source.id];
                list.push_back(source);
                sessions.push_back(candidate);
                everySession.push_back(candidate);
            }

            // An app that closed is forgotten, so starting it again counts as a new start.
            for (auto it = wasPlaying.begin(); it != wasPlaying.end();) {
                const bool alive = std::any_of(list.begin(), list.end(), [&](const auto& source) {
                    return source.id == it->first;
                });
                if (alive) {
                    ++it;
                } else {
                    startedAt.erase(it->first);
                    it = wasPlaying.erase(it);
                }
            }

            std::wstring pinnedId;
            {
                std::lock_guard<std::mutex> guard(mutex);
                // Something new started playing: the user's pick no longer stands.
                if (newPlayer) pinned.clear();
                pinnedId = pinned;
            }
            int systemChoice = -1;
            const auto systemCurrent = manager.GetCurrentSession();
            if (systemCurrent) {
                const std::wstring id = systemCurrent.SourceAppUserModelId().c_str();
                for (size_t i = 0; i < list.size(); ++i) {
                    if (list[i].id == id) systemChoice = static_cast<int>(i);
                }
            }
            const int chosen = core::ChooseSource(list, pinnedId, systemChoice);
            next.sources = static_cast<int>(list.size());
            next.selected = chosen < 0 ? 0 : chosen;

            // Log the listing when it changes, which is how a missing app shows up.
            std::wstring listing;
            for (const auto& source : list) listing += source.id + (source.playing ? L"*," : L",");
            if (listing != lastListing) {
                lastListing = listing;
                core::Log(L"media: sessions %s", listing.empty() ? L"(none)" : listing.c_str());
            }

            if (chosen >= 0) current = sessions[static_cast<size_t>(chosen)];
            if (current) {
                next.active = true;
                next.playing = list[static_cast<size_t>(chosen)].playing;
                {
                    const auto info = current.GetPlaybackInfo();
                    const auto controls = info.Controls();
                    next.shuffleAvailable = controls.IsShuffleEnabled();
                    const auto shuffle = info.IsShuffleActive();
                    next.shuffleOn = shuffle && shuffle.Value();
                    const auto repeat = info.AutoRepeatMode();
                    next.repeatMode = controls.IsRepeatEnabled() && repeat
                                          ? static_cast<int>(repeat.Value())
                                          : core::kRepeatUnavailable;
                    const int shuffleKey = (next.shuffleAvailable ? 1 : 0) | (next.shuffleOn ? 2 : 0) |
                                           ((next.repeatMode + 1) << 2);
                    if (shuffleKey != lastShuffleKey) {
                        lastShuffleKey = shuffleKey;
                        core::Log(L"media: shuffle available=%d on=%d repeat=%d (raw shuffle %s)",
                                  next.shuffleAvailable, next.shuffleOn, next.repeatMode,
                                  shuffle ? L"set" : L"null");
                    }
                }
                const auto properties = current.TryGetMediaPropertiesAsync().get();
                const auto line = current.GetTimelineProperties();
                durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 line.EndTime() - line.StartTime())
                                 .count();
                reportedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 line.Position() - line.StartTime())
                                 .count();
                // Position() is where the track was when the app last updated it, not
                // now: how long ago that was is what the clock adds back.
                ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            winrt::clock::now() - line.LastUpdatedTime())
                            .count();
                next.title = properties.Title().c_str();
                next.artist = properties.Artist().c_str();
                // The cover is decoded when the track changes, and again for a few polls
                // after it: an app (a browser above all) often sets the thumbnail a moment
                // after the title, and the first read can still be the previous cover.
                const std::wstring key = list[static_cast<size_t>(chosen)].id + L"\n" + next.title +
                                         L"\n" + next.artist;
                clockKey = key;
                if (key != trackKey) {
                    cover = ReadArt(properties);
                    coverRead = true;
                    trackKey = key;
                    coverRechecks = kCoverRechecks;
                } else if (coverRechecks > 0) {
                    --coverRechecks;
                    cover = ReadArt(properties);
                    coverReread = true;
                }
            } else {
                trackKey.clear();
            }
        } catch (const winrt::hresult_error& error) {
            core::Log(L"media: read failed (0x%08X)", static_cast<unsigned>(error.code()));
            // A transient failure keeps what was shown; the next poll tries again.
            return;
        } catch (...) {
            return;
        }

        std::lock_guard<std::mutex> guard(mutex);
        state = next;
        sources = list;
        const long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch())
                                    .count();
        if (next.active) {
            clock.Update(reportedMs, ageMs, durationMs, next.playing, clockKey, nowMs);
        } else {
            clock.Reset();
        }
        session = current;
        byId.clear();
        for (size_t i = 0; i < list.size() && i < everySession.size(); ++i) byId.insert_or_assign(list[i].id, everySession[i]);
        // A re-read only counts when it found a cover that differs from the one shown.
        if (coverReread && !coverRead && !cover.empty() && cover != art) coverRead = true;
        // A new cover, or no session any more and a stale cover to drop.
        if (coverRead || (!next.active && !art.empty())) {
            art = std::move(cover);
            artReady = true;
        }
    }

    // Control calls are fire and forget: the app answers on its own time and the
    // bar never waits for it.
    // The same for the session of one app, by its id (what core::MediaSource::id holds).
    template <class Call>
    void ControlSource(const std::wstring& id, Call&& call) {
        wmc::GlobalSystemMediaTransportControlsSession target{nullptr};
        {
            std::lock_guard<std::mutex> lock(mutex);
            const auto found = byId.find(id);
            if (found != byId.end()) target = found->second;
        }
        if (!target) return;
        try {
            call(target);
        } catch (...) {
            core::Log(L"media: control failed");
        }
    }

    template <class Call>
    void Control(Call&& call) {
        wmc::GlobalSystemMediaTransportControlsSession current{nullptr};
        {
            std::lock_guard<std::mutex> lock(mutex);
            current = session;
        }
        if (!current) return;
        try {
            call(current);
        } catch (...) {
            core::Log(L"media: control failed");
        }
    }
};

Media::Media() : impl_(std::make_unique<Impl>()) {}

Media::~Media() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stop = true;
    }
    impl_->wake.notify_all();
    if (impl_->worker.joinable()) impl_->worker.join();
}

void Media::Start() {
    if (impl_->worker.joinable()) return;
    impl_->worker = std::thread([this] { impl_->Run(); });
}

core::MediaState Media::State() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->state;
}

std::vector<core::MediaSource> Media::Sources() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->sources;
}

void Media::Select(int index) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (index < 0 || index >= static_cast<int>(impl_->sources.size())) return;
        impl_->pinned = impl_->sources[static_cast<size_t>(index)].id;
        impl_->kick = true;
    }
    impl_->wake.notify_all();
}

core::MediaTimeline Media::Timeline() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count();
    core::MediaTimeline line;
    line.durationMs = impl_->clock.Duration();
    line.positionMs = impl_->clock.Position(nowMs);
    return line;
}

bool Media::TakeArt(std::vector<std::uint8_t>& bgra, int& px) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->artReady) return false;
    bgra = std::move(impl_->art);
    impl_->art.clear();
    px = bgra.empty() ? 0 : kArtPx;
    impl_->artReady = false;
    heldArt_ = bgra;
    heldArtPx_ = px;
    ++heldArtVersion_;
    return true;
}

void Media::PlayPause(const std::wstring& sourceId) {
    impl_->ControlSource(sourceId, [](auto& session) { session.TryTogglePlayPauseAsync(); });
}

void Media::Next(const std::wstring& sourceId) {
    impl_->ControlSource(sourceId, [](auto& session) { session.TrySkipNextAsync(); });
}

void Media::Previous(const std::wstring& sourceId) {
    impl_->ControlSource(sourceId, [](auto& session) { session.TrySkipPreviousAsync(); });
}

void Media::PlayPause() {
    impl_->Control([](auto& session) { session.TryTogglePlayPauseAsync(); });
}

void Media::Seek(long long positionMs) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        const long long duration = impl_->clock.Duration();
        if (duration <= 0) return;
        positionMs = std::clamp<long long>(positionMs, 0, duration);
        impl_->clock.SeekTo(positionMs, std::chrono::duration_cast<std::chrono::milliseconds>(
                                            std::chrono::steady_clock::now().time_since_epoch())
                                            .count());
    }
    // The request is in 100 ns ticks, like the timeline's own times.
    impl_->Control([positionMs](auto& session) {
        session.TryChangePlaybackPositionAsync(positionMs * 10000);
    });
}

void Media::Next() {
    impl_->Control([](auto& session) { session.TrySkipNextAsync(); });
}

void Media::SetShuffle(bool on) {
    impl_->Control([on](auto& session) { session.TryChangeShuffleActiveAsync(on); });
}

void Media::SetRepeat(int mode) {
    impl_->Control([mode](auto& session) {
        session.TryChangeAutoRepeatModeAsync(
            static_cast<winrt::Windows::Media::MediaPlaybackAutoRepeatMode>(mode));
    });
}

void Media::Previous() {
    impl_->Control([](auto& session) { session.TrySkipPreviousAsync(); });
}

} // namespace bruma::platform
