#pragma once
#include <memory>
#include <string>
#include <vector>

#include "platform/app_icon.h"

namespace bruma::platform {

// An app Windows lists in its apps folder (the Start menu's "All apps"): Win32 shortcuts and
// packaged (Store / MSIX) apps alike.
struct AppEntry {
    std::wstring name;    // as shown, "Visual Studio Code"
    std::wstring parsing; // what launches it: "shell:AppsFolder\<id>"
    std::wstring id;      // relative to the apps folder: an AUMID for a packaged app, a path for the rest
    bool packaged = false;

    // Classic programs: what the shortcut opens, and the icon it declares.
    std::wstring target;   // canonical path of the program; empty when unknown
    std::wstring args;
    std::wstring iconPath; // the shortcut's own icon location, env vars expanded
    int iconIndex = 0;

    // Packaged apps: where the package lives (its AppxManifest.xml and logos), and its full name.
    std::wstring installPath;
    std::wstring packageFullName;

    // What the program says it is: the shortcut's comment, else the file's description; for a
    // packaged app, the manifest's. Empty when there is none worth showing.
    std::wstring description;
};

// Every app, sorted by name. Slow (a second or so, mostly reading descriptions): call it from a
// worker thread. It starts COM on the calling thread when needed. Installer leftovers
// (uninstallers, readmes, web links) and shortcuts to programs that are gone are left out, and the
// same program listed twice is listed once.
std::vector<AppEntry> EnumerateApps();

// Starts the app. Returns at once (Windows starts it on its own); false when the shell
// refused.
bool LaunchApp(const std::wstring& parsing);

// An app's AppxManifest.xml as text, "" when it has none or it is not readable.
std::wstring ReadPackageManifest(const std::wstring& installPath);

// An app's icon at `px` square, as premultiplied BGRA; null when nothing gives one. Tries, in
// order, what suits the kind of app: for a classic program the shortcut's declared icon, the
// shell's image, the program's own resources and the system image list; for a packaged one the
// logo its manifest names, then the shell. Needs COM on the calling thread. Not cached: the
// caller keeps what it needs.
std::shared_ptr<const AppIconPixels> LoadAppIcon(const AppEntry& app, int px);

} // namespace bruma::platform
