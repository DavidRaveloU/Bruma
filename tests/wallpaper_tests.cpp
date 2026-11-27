#include "check.h"

#include "core/wallpaper.h"
#include "ui/wallpaper_layout.h"

using namespace bruma;

void RunWallpaperTests() {
    // Image files by extension, in any case; nothing else, and no hidden files.
    CHECK(core::IsWallpaperFile(L"sunset.jpg"));
    CHECK(core::IsWallpaperFile(L"Sunset.JPEG"));
    CHECK(core::IsWallpaperFile(L"a.b.png"));
    CHECK(core::IsWallpaperFile(L"scan.TIFF"));
    CHECK(!core::IsWallpaperFile(L"notes.txt"));
    CHECK(!core::IsWallpaperFile(L"movie.mp4"));
    CHECK(!core::IsWallpaperFile(L"jpg"));
    CHECK(!core::IsWallpaperFile(L"noext."));
    CHECK(!core::IsWallpaperFile(L".hidden.png"));
    CHECK(!core::IsWallpaperFile(L""));

    std::vector<std::wstring> names = {L"b.png", L"B.png", L"a.png", L"C.png"};
    core::SortWallpaperNames(names);
    CHECK(names[0] == L"a.png");
    CHECK(names[1] == L"B.png"); // equal when folded: upper case first as written
    CHECK(names[2] == L"b.png");
    CHECK(names[3] == L"C.png");

    // Pages: always one, rounded up, and a page number stays inside them.
    CHECK(core::WallpaperPageCount(0, 6) == 1);
    CHECK(core::WallpaperPageCount(6, 6) == 1);
    CHECK(core::WallpaperPageCount(7, 6) == 2);
    CHECK(core::WallpaperPageCount(13, 6) == 3);
    CHECK(core::ClampWallpaperPage(5, 7, 6) == 1);
    CHECK(core::ClampWallpaperPage(-3, 7, 6) == 0);
    CHECK(core::ClampWallpaperPage(2, 0, 6) == 0);
    CHECK(core::WallpaperPageOf(0, 6) == 0);
    CHECK(core::WallpaperPageOf(6, 6) == 1);
    CHECK(core::WallpaperPageOf(-1, 6) == 0);

    // The grid's geometry, for every number of images on a page.
    for (int count = 0; count <= ui::kWallpaperPerPage; ++count) {
        const ui::WallpaperLayout layout = ui::ComputeWallpaperLayout(count);
        CHECK(layout.cellCount == count);
        CHECK(layout.widthDip == ui::kIslandWidthDip);
        CHECK(layout.heightDip > layout.title.bottom);
        for (int i = 0; i < count; ++i) {
            const D2D1_RECT_F& cell = layout.cell[i];
            // Inside the page, 16:9, and clear of every other cell and of the header.
            CHECK(cell.left >= 0.0f && cell.right <= layout.widthDip);
            CHECK(cell.top >= layout.title.bottom && cell.bottom <= layout.heightDip);
            CHECK_NEAR((cell.right - cell.left) * 9.0f / 16.0f, cell.bottom - cell.top, 1.0);
            for (int j = i + 1; j < count; ++j) {
                const D2D1_RECT_F& other = layout.cell[j];
                const bool apart = cell.right <= other.left || other.right <= cell.left ||
                                   cell.bottom <= other.top || other.bottom <= cell.top;
                CHECK(apart);
            }
        }
        if (count > 0) CHECK(layout.caption.top >= layout.cell[count - 1].bottom);
        // Two per row, so the height never shrinks as images are added.
        if (count >= 1) {
            CHECK(layout.heightDip >= ui::ComputeWallpaperLayout(count - 1).heightDip - 0.01f);
        }
    }
    // The header's buttons stay inside the page and apart from each other.
    const ui::WallpaperLayout full = ui::ComputeWallpaperLayout(ui::kWallpaperPerPage);
    CHECK(full.prev.right <= full.next.left);
    CHECK(full.next.right <= full.widthDip);
    CHECK(full.counter.right <= full.prev.left);
    CHECK(full.title.right <= full.counter.left);
}
