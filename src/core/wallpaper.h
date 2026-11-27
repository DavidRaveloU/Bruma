#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// Whether a file name is an image Windows can take as a wallpaper (by its extension).
bool IsWallpaperFile(const std::wstring& name);

// Orders file names for the grid: case-insensitive, then as written.
void SortWallpaperNames(std::vector<std::wstring>& names);

// The wallpaper grid shows a few images per page. These keep a page number honest as the
// folder changes: at least one page, and the page that holds a given image.
int WallpaperPageCount(int items, int perPage);
int ClampWallpaperPage(int page, int items, int perPage);
int WallpaperPageOf(int index, int perPage);

} // namespace bruma::core
