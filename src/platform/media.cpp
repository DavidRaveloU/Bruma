#include "platform/media.h"

#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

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
    transform.ScaledWidth(kArtPx);
    transform.ScaledHeight(kArtPx);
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
    std::thread worker;

    core::MediaState state;
    core::MediaTimeline timeline;
    bool timelineRunning = false;
    std::chrono::steady_clock::time_point timelineAt;
    wmc::GlobalSystemMediaTransportControlsSession session{nullptr};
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

        std::wstring trackKey;
        std::unique_lock<std::mutex> lock(mutex);
        while (!stop) {
            lock.unlock();
            Poll(manager, trackKey);
            lock.lock();
            wake.wait_for(lock, kPollEvery, [this] { return stop; });
        }
    }

    void Poll(const wmc::GlobalSystemMediaTransportControlsSessionManager& manager,
              std::wstring& trackKey) {
        core::MediaState next;
        core::MediaTimeline timelineNext;
        std::vector<std::uint8_t> cover;
        bool coverRead = false;
        wmc::GlobalSystemMediaTransportControlsSession current{nullptr};
        try {
            current = manager.GetCurrentSession();
            if (current) {
                next.active = true;
                next.playing = current.GetPlaybackInfo().PlaybackStatus() ==
                               wmc::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                const auto properties = current.TryGetMediaPropertiesAsync().get();
                const auto line = current.GetTimelineProperties();
                timelineNext.durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                              line.EndTime() - line.StartTime())
                                              .count();
                timelineNext.positionMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                              line.Position() - line.StartTime())
                                              .count();
                next.title = properties.Title().c_str();
                next.artist = properties.Artist().c_str();
                // The cover is decoded only when the track changes.
                const std::wstring key = next.title + L"\n" + next.artist;
                if (key != trackKey) {
                    cover = ReadArt(properties);
                    coverRead = true;
                    trackKey = key;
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
        timeline = timelineNext;
        timelineRunning = next.playing;
        timelineAt = std::chrono::steady_clock::now();
        session = current;
        // A new cover, or no session any more and a stale cover to drop.
        if (coverRead || (!next.active && !art.empty())) {
            art = std::move(cover);
            artReady = true;
        }
    }

    // Control calls are fire and forget: the app answers on its own time and the
    // bar never waits for it.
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

core::MediaTimeline Media::Timeline() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    core::MediaTimeline line = impl_->timeline;
    if (impl_->timelineRunning) {
        line.positionMs += std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - impl_->timelineAt)
                               .count();
    }
    if (line.durationMs > 0 && line.positionMs > line.durationMs) line.positionMs = line.durationMs;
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
    return true;
}

void Media::PlayPause() {
    impl_->Control([](auto& session) { session.TryTogglePlayPauseAsync(); });
}

void Media::Next() {
    impl_->Control([](auto& session) { session.TrySkipNextAsync(); });
}

void Media::Previous() {
    impl_->Control([](auto& session) { session.TrySkipPreviousAsync(); });
}

} // namespace bruma::platform
