#pragma once
#include <memory>
#include <string>
#include <vector>

#include "platform/app_icon.h"

namespace bruma::platform {

// An app Windows lists in its apps folder (the Start menu's "All apps"): Win32 shortcuts and
// packaged apps alike.
struct AppEntry {
    std::wstring name;    // as shown, "Visual Studio Code"
    std::wstring parsing; // what launches it and tells it apart: "shell:AppsFolder\<AUMID>" or a path
};

// Every app, sorted by name. Slow (hundreds of milliseconds): call it from a worker thread. It
// starts COM on the calling thread when needed.
std::vector<AppEntry> EnumerateApps();

// Starts the app. Returns at once (Windows starts it on its own); false when the shell
// refused.
bool LaunchApp(const std::wstring& parsing);

// An app's icon, square, as BGRA pixels; null when it has none. Needs COM on the calling
// thread. Not cached: the caller keeps what it needs.
std::shared_ptr<const AppIconPixels> LoadAppIcon(const std::wstring& parsing, int px);

} // namespace bruma::platform
