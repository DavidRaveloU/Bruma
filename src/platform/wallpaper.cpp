#include "platform/wallpaper.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "core/cover.h"
#include "core/wallpaper.h"

namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;

constexpr int kThumbWidth = 320;
constexpr int kThumbHeight = 180;
// More than a few pages of thumbnails are dropped, so a huge folder does not fill memory.
constexpr size_t kMaxThumbs = 96;

std::shared_ptr<WallpaperThumb> Decode(IWICImagingFactory* factory, const std::wstring& path) {
    auto thumb = std::make_shared<WallpaperThumb>();
    thumb->failed = true;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder))) {
        return thumb;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT width = 0;
    UINT height = 0;
    if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || width == 0 ||
        height == 0) {
        return thumb;
    }
    const core::CoverCrop crop = core::ComputeFillCrop(width, height, kThumbWidth, kThumbHeight);

    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapClipper> clipper;
    ComPtr<IWICFormatConverter> converter;
    const WICRect rect{crop.x, crop.y, kThumbWidth, kThumbHeight};
    if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(frame.Get(), static_cast<UINT>(crop.scaledWidth),
                                  static_cast<UINT>(crop.scaledHeight), WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateBitmapClipper(&clipper)) || FAILED(clipper->Initialize(scaler.Get(), &rect)) ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(clipper.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return thumb;
    }
    thumb->bgra.resize(static_cast<size_t>(kThumbWidth) * kThumbHeight * 4);
    if (FAILED(converter->CopyPixels(nullptr, kThumbWidth * 4, static_cast<UINT>(thumb->bgra.size()),
                                     thumb->bgra.data()))) {
        thumb->bgra.clear();
        return thumb;
    }
    thumb->width = kThumbWidth;
    thumb->height = kThumbHeight;
    thumb->failed = false;
    return thumb;
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
    return !a.empty() && _wcsicmp(a.c_str(), b.c_str()) == 0;
}

} // namespace

struct Wallpapers::Impl {
    std::mutex mutex;
    std::condition_variable wake;
    bool stop = false;
    std::thread thread;
    std::deque<std::wstring> queue;
    std::set<std::wstring> asked; // queued, running or done: never asked twice
    std::map<std::wstring, std::shared_ptr<const WallpaperThumb>> thumbs;
    unsigned revision = 0;

    void Run() {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        ComPtr<IWICImagingFactory> factory;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        for (;;) {
            std::wstring path;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [this] { return stop || !queue.empty(); });
                if (stop) break;
                path = std::move(queue.front());
                queue.pop_front();
            }
            std::shared_ptr<WallpaperThumb> thumb;
            if (factory) thumb = Decode(factory.Get(), path);
            if (!thumb) {
                thumb = std::make_shared<WallpaperThumb>();
                thumb->failed = true;
            }
            std::lock_guard<std::mutex> lock(mutex);
            if (thumbs.size() >= kMaxThumbs) {
                thumbs.clear();
                asked.clear();
                asked.insert(path);
            }
            thumbs[path] = std::move(thumb);
            ++revision;
        }
        factory.Reset();
        if (com) CoUninitialize();
    }
};

Wallpapers::Wallpapers() : impl_(std::make_unique<Impl>()) {}

Wallpapers::~Wallpapers() { Stop(); }

void Wallpapers::Start() {
    if (impl_->thread.joinable()) return;
    impl_->stop = false;
    impl_->thread = std::thread([this] { impl_->Run(); });
}

void Wallpapers::Stop() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stop = true;
    }
    impl_->wake.notify_all();
    if (impl_->thread.joinable()) impl_->thread.join();
}

std::wstring Wallpapers::DefaultFolder() {
    PWSTR known = nullptr;
    std::wstring pictures;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &known)) && known) pictures = known;
    CoTaskMemFree(known);
    if (pictures.empty()) return pictures;
    std::error_code ec;
    const std::filesystem::path wallpapers = std::filesystem::path(pictures) / L"Wallpapers";
    return std::filesystem::is_directory(wallpapers, ec) ? wallpapers.wstring() : pictures;
}

void Wallpapers::SetFolder(const std::wstring& folder) { folder_ = folder; }

void Wallpapers::Refresh() {
    std::vector<std::wstring> names;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(folder_, ec);
         !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        std::error_code fileError;
        if (!it->is_regular_file(fileError)) continue;
        const std::wstring name = it->path().filename().wstring();
        if (core::IsWallpaperFile(name)) names.push_back(name);
    }
    core::SortWallpaperNames(names);
    items_.clear();
    for (const std::wstring& name : names) {
        items_.push_back({(std::filesystem::path(folder_) / name).wstring(), name});
    }

    current_.clear();
    ComPtr<IDesktopWallpaper> desktop;
    if (SUCCEEDED(CoCreateInstance(__uuidof(DesktopWallpaper), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktop)))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(desktop->GetWallpaper(nullptr, &path)) && path) current_ = path;
        CoTaskMemFree(path);
    }
}

int Wallpapers::CurrentIndex() const {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (SamePath(current_, items_[i].path)) return static_cast<int>(i);
    }
    return -1;
}

bool Wallpapers::Apply(const std::wstring& path) {
    ComPtr<IDesktopWallpaper> desktop;
    if (FAILED(CoCreateInstance(__uuidof(DesktopWallpaper), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktop)))) {
        return false;
    }
    if (FAILED(desktop->SetWallpaper(nullptr, path.c_str()))) return false;
    current_ = path;
    return true;
}

void Wallpapers::Request(const std::wstring& path) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (!impl_->asked.insert(path).second) return;
        impl_->queue.push_back(path);
    }
    impl_->wake.notify_one();
}

std::shared_ptr<const WallpaperThumb> Wallpapers::Thumb(const std::wstring& path) const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const auto it = impl_->thumbs.find(path);
    return it == impl_->thumbs.end() ? nullptr : it->second;
}

unsigned Wallpapers::Revision() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->revision;
}

} // namespace bruma::platform
