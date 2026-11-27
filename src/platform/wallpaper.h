#pragma once
#include <memory>
#include <string>
#include <vector>

namespace bruma::platform {

struct WallpaperItem {
    std::wstring path;
    std::wstring name; // the file name
};

// A thumbnail decoded to premultiplied BGRA, already cropped to 16:9.
struct WallpaperThumb {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> bgra;
    bool failed = false; // the file could not be read as an image
};

// The folder of wallpapers, the one Windows shows now, and a worker that decodes the
// thumbnails off the UI thread. The folder and the current wallpaper are read and set on
// the thread that calls them (the UI's); the thumbnails come from the worker.
class Wallpapers {
public:
    Wallpapers();
    ~Wallpapers();
    Wallpapers(const Wallpapers&) = delete;
    Wallpapers& operator=(const Wallpapers&) = delete;

    void Start();
    void Stop();

    // The Wallpapers folder inside Pictures when it exists, otherwise Pictures itself.
    static std::wstring DefaultFolder();
    void SetFolder(const std::wstring& folder);
    const std::wstring& Folder() const { return folder_; }

    // Reads the folder and the current wallpaper again.
    void Refresh();
    const std::vector<WallpaperItem>& Items() const { return items_; }
    // The path of the wallpaper Windows shows (empty when the screens differ or it cannot
    // be told) and the index of that file in Items(), or -1.
    const std::wstring& Current() const { return current_; }
    int CurrentIndex() const;

    // Makes `path` the wallpaper of every screen, keeping how it is fitted.
    bool Apply(const std::wstring& path);

    // Asks for a thumbnail; it lands in Thumb() later and bumps Revision().
    void Request(const std::wstring& path);
    std::shared_ptr<const WallpaperThumb> Thumb(const std::wstring& path) const;
    unsigned Revision() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::wstring folder_;
    std::wstring current_;
    std::vector<WallpaperItem> items_;
};

} // namespace bruma::platform
