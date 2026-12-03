#include "platform/file_icons.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <cwchar>

#include "platform/app_icon.h"

namespace bruma::platform {
namespace {

using Microsoft::WRL::ComPtr;

constexpr int kRetries = 3;
constexpr std::size_t kCacheMax = 4000; // shortcut: the whole cache is dropped when full, ok while folders stay under it

std::wstring ExtensionOf(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L'\\');
    const std::size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash) || dot + 1 == path.size()) return {};
    std::wstring ext = path.substr(dot + 1);
    for (wchar_t& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    return ext;
}

bool In(const std::wstring& ext, std::initializer_list<const wchar_t*> list) {
    for (const wchar_t* e : list) {
        if (ext == e) return true;
    }
    return false;
}

// Types whose icon is their own: a program, a shortcut, an icon file.
bool OwnIcon(const std::wstring& ext) { return In(ext, {L"exe", L"lnk", L"ico", L"url", L"scr", L"cpl", L"msc", L"appref-ms"}); }

// Types the shell can draw a picture for.
bool HasThumbnail(const std::wstring& ext) {
    return In(ext, {L"jpg", L"jpeg", L"png", L"gif", L"bmp", L"webp", L"tif", L"tiff", L"heic", L"avif", L"jfif", L"mp4",
                    L"mkv", L"avi", L"mov", L"wmv", L"webm", L"m4v", L"pdf", L"svg", L"psd", L"ico"});
}

bool IsDriveRoot(const std::wstring& path) { return path.size() <= 3 && path.size() >= 2 && path[1] == L':'; }

// Scales a picture down so its longer side is `side`: the shell hands back its cache sizes (96, 256
// or more), and keeping thousands of those would cost gigabytes. A box average, on premultiplied pixels.
void ShrinkTo(FileImage& image, int side) {
    const int longest = std::max(image.width, image.height);
    if (side <= 0 || longest <= side) return;
    const int w = std::max(1, image.width * side / longest), h = std::max(1, image.height * side / longest);
    std::vector<unsigned char> out(static_cast<std::size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        const int y0 = y * image.height / h, y1 = std::max(y0 + 1, (y + 1) * image.height / h);
        for (int x = 0; x < w; ++x) {
            const int x0 = x * image.width / w, x1 = std::max(x0 + 1, (x + 1) * image.width / w);
            unsigned sum[4] = {0, 0, 0, 0};
            for (int sy = y0; sy < y1; ++sy) {
                for (int sx = x0; sx < x1; ++sx) {
                    const unsigned char* p = &image.bgra[(static_cast<std::size_t>(sy) * image.width + sx) * 4];
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                }
            }
            const unsigned n = static_cast<unsigned>((y1 - y0) * (x1 - x0));
            for (int c = 0; c < 4; ++c) out[(static_cast<std::size_t>(y) * w + x) * 4 + c] = static_cast<unsigned char>(sum[c] / n);
        }
    }
    image.width = w;
    image.height = h;
    image.bgra = std::move(out);
}

// CLSID_FileSystemBindData: the shell's holder of made-up file attributes (the SDK headers do not declare it).
const CLSID kFileSystemBindData = {0x3ACF075F, 0x71DB, 0x4AFA, {0x81, 0xF0, 0x3F, 0xC4, 0xFD, 0xF2, 0xA5, 0xB8}};

std::shared_ptr<FileImage> Extract(const std::wstring& path, int px, bool thumbnail, bool dir) {
    // A network path can hold a worker (and the shutdown that joins it) for the length of an SMB
    // timeout, so the shell is not asked about one: the row keeps its glyph. shortcut: mapped drive
    // letters are not covered; give the worker a deadline if that ever bites.
    if (path.rfind(L"\\\\", 0) == 0) return nullptr;
    // A Recycle Bin item is no longer on disk, so the shell is asked for the icon of its type: a file or
    // folder of that name, with made-up attributes, as if it existed.
    constexpr wchar_t kBin[] = L"::RecycleBin\\";
    std::wstring target = path;
    ComPtr<IBindCtx> bind;
    if (path.rfind(kBin, 0) == 0) {
        target = L"C:\\" + path.substr(wcslen(kBin));
        ComPtr<IFileSystemBindData> data;
        if (SUCCEEDED(CoCreateInstance(kFileSystemBindData, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&data)))) {
            WIN32_FIND_DATAW find{};
            find.dwFileAttributes = dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
            data->SetFindData(&find);
            if (SUCCEEDED(CreateBindCtx(0, &bind))) bind->RegisterObjectParam(const_cast<LPOLESTR>(STR_FILE_SYS_BIND_DATA), data.Get());
        }
    }
    ComPtr<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(target.c_str(), bind.Get(), IID_PPV_ARGS(&factory)))) return nullptr;
    HBITMAP bitmap = nullptr;
    bool gotThumbnail = false;
    if (thumbnail && SUCCEEDED(factory->GetImage(SIZE{px, px}, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &bitmap)) && bitmap) {
        gotThumbnail = true;
    } else if (FAILED(factory->GetImage(SIZE{px, px}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap)) || !bitmap) {
        return nullptr;
    }
    BITMAP info{};
    GetObjectW(bitmap, sizeof(info), &info);
    std::shared_ptr<FileImage> image;
    if (info.bmWidth > 0 && info.bmHeight > 0) {
        BITMAPINFO header{};
        header.bmiHeader.biSize = sizeof(header.bmiHeader);
        header.bmiHeader.biWidth = info.bmWidth;
        header.bmiHeader.biHeight = -info.bmHeight; // top-down
        header.bmiHeader.biPlanes = 1;
        header.bmiHeader.biBitCount = 32;
        header.bmiHeader.biCompression = BI_RGB;
        image = std::make_shared<FileImage>();
        image->width = info.bmWidth;
        image->height = info.bmHeight;
        image->bgra.resize(static_cast<std::size_t>(info.bmWidth) * info.bmHeight * 4);
        HDC dc = GetDC(nullptr);
        const int rows = GetDIBits(dc, bitmap, 0, static_cast<UINT>(info.bmHeight), image->bgra.data(), &header, DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
        if (rows == 0) {
            image.reset();
        } else if (gotThumbnail) {
            // A picture with no alpha channel comes back with alpha 0 everywhere: it is opaque.
            bool anyAlpha = false;
            for (std::size_t i = 3; i < image->bgra.size() && !anyAlpha; i += 4) anyAlpha = image->bgra[i] != 0;
            if (!anyAlpha) {
                for (std::size_t i = 3; i < image->bgra.size(); i += 4) image->bgra[i] = 255;
            }
            ShrinkTo(*image, px);
        } else if (info.bmWidth == info.bmHeight) {
            NormaliseIconAlpha(image->bgra, info.bmWidth);
        }
    }
    DeleteObject(bitmap);
    return image;
}

} // namespace

std::wstring IconKey(const std::wstring& path, bool dir, int px, bool thumbnail, long long stamp) {
    // A Recycle Bin item is asked for with made-up attributes and can fail where a real file would not: its
    // answers (and failures) are kept apart so they never stand in for the real files of that type.
    const std::wstring size = (path.rfind(L"::RecycleBin\\", 0) == 0 ? L"|bin|" : L"|") + std::to_wstring(px);
    if (dir) return (IsDriveRoot(path) ? L"d:" + path : std::wstring(L"dir")) + size;
    const std::wstring ext = ExtensionOf(path);
    if (thumbnail && HasThumbnail(ext)) return L"t:" + path + L"|" + std::to_wstring(stamp) + size;
    if (OwnIcon(ext)) return L"p:" + path + size;
    return L"." + ext + size;
}

void FileIcons::Start(std::function<void()> onReady, int workers) {
    if (!workers_.empty()) return;
    onReady_ = std::move(onReady);
    stopping_ = false;
    for (int i = 0; i < std::max(1, workers); ++i) workers_.emplace_back([this] { Work(); });
}

void FileIcons::Stop() {
    {
        std::lock_guard<std::mutex> guard(lock_);
        stopping_ = true;
        queue_.clear();
        queued_.clear();
    }
    wake_.notify_all();
    for (std::thread& t : workers_) t.join();
    workers_.clear();
}

std::shared_ptr<const FileImage> FileIcons::Get(const std::wstring& path, bool dir, int px, bool thumbnail, long long stamp) {
    const std::wstring key = IconKey(path, dir, px, thumbnail, stamp);
    std::lock_guard<std::mutex> guard(lock_);
    const auto hit = cache_.find(key);
    if (hit != cache_.end()) return hit->second; // may be null: the shell had nothing, do not ask again
    if (!stopping_ && !workers_.empty() && queued_.insert(key).second) {
        queue_.push_back({key, path, px, thumbnail && !dir, dir});
        wake_.notify_one();
    }
    return nullptr;
}

void FileIcons::Cancel() {
    std::lock_guard<std::mutex> guard(lock_);
    queue_.clear();
    queued_.clear();
}

void FileIcons::Work() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> guard(lock_);
            wake_.wait(guard, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_) break;
            job = std::move(queue_.back());
            queue_.pop_back();
        }
        std::shared_ptr<FileImage> image = Extract(job.path, job.px, job.thumbnail, job.dir);
        if (image) image->id = nextId_++;
        {
            std::lock_guard<std::mutex> guard(lock_);
            queued_.erase(job.key);
            // The shell sometimes fails the first call of a kind; a key shared by every folder must not
            // stay empty for good because of it, so a miss is asked again a few times before it is kept.
            if (image || ++failures_[job.key] >= kRetries) {
                failures_.erase(job.key);
                if (cache_.size() >= kCacheMax) cache_.clear();
                cache_[job.key] = image;
            }
        }
        if (onReady_) onReady_();
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

} // namespace bruma::platform
