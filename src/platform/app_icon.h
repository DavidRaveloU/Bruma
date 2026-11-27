#pragma once
#include <memory>
#include <string>
#include <vector>

namespace bruma::platform {

// An app's icon as premultiplied BGRA pixels, square.
struct AppIconPixels {
    int size = 0;
    std::vector<unsigned char> bgra;
};

// Cleans a bitmap the shell drew an icon into: premultiplies straight alpha, and drops the faint
// plate and one-pixel frame some old icons come with. `bgra` is `size` x `size`.
void NormaliseIconAlpha(std::vector<unsigned char>& bgra, int size);

// The icon of the app behind a media session id (an AppUserModelID such as "Spotify.exe" or
// a packaged app's). Looked up in the Start menu's apps folder first, then through the
// running process of that name; null when neither gives one. Answers, misses included, are
// cached for the life of the process. Call from the UI thread (it uses the shell).
std::shared_ptr<const AppIconPixels> AppIconFor(const std::wstring& sourceId);

// The icon of a shell item by its parsing name ("shell:AppsFolder\<AUMID>" or a path), not
// cached, asked of the shell at `px` square (it may hand back a larger one). Needs COM on the
// calling thread.
std::shared_ptr<const AppIconPixels> AppIconForItem(const std::wstring& parsingName, int px = 48);

} // namespace bruma::platform
