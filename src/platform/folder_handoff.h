#pragma once
#include <windows.h>

#include <functional>
#include <string>

namespace bruma::platform {

// A folder some other program asked Windows Explorer to open ("Show in folder", explorer.exe, a shell
// link ...): `folder` is a file system path, or one of the places Files shows that are not folders
// (kThisPcView, platform::kRecycleBinView); `selected` the name of the item to select ("" for none).
using FolderHandler = std::function<void(const std::wstring& folder, const std::wstring& selected)>;

// "This PC", as a place the hand-off names (the empty path means "where the settings say" to the explorer).
inline constexpr wchar_t kThisPcView[] = L"::ThisPC";

// Folder windows opened by other programs land in Bruma's explorer instead. A new Explorer folder
// window is made invisible the moment it appears, its folder and selection are read from it
// (IShellWindows), `handler` is called and the window is closed. A place Files cannot show
// (Control Panel, Applications ...) and any window that cannot be read within a few
// seconds stay Explorer's, shown again as if nothing happened. Holding Shift while the window opens
// keeps Explorer as well. Nothing is written to the registry: Stop gives everything back.
//
// UI thread (the hook needs its message loop). `handler` runs on a worker thread.
class FolderHandoff {
public:
    FolderHandoff();
    ~FolderHandoff();
    FolderHandoff(const FolderHandoff&) = delete;
    FolderHandoff& operator=(const FolderHandoff&) = delete;

    bool Start(FolderHandler handler);
    void Stop();

private:
    struct Impl;
    Impl* impl_;
};

// The next Explorer folder windows, for `milliseconds`, are left alone: Bruma opens one on purpose
// ("Open in Windows Explorer"). Safe from any thread.
void AllowExplorerFor(unsigned milliseconds);

} // namespace bruma::platform
