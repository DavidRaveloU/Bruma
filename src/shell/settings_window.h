#pragma once
#include <windows.h>

#include <functional>
#include <memory>

namespace bruma::gfx {
struct Device;
}
namespace bruma::platform {
class SettingsStore;
}

namespace bruma::platform {
class UpdateChecker;
}

namespace bruma::shell {

// The settings window (Win+I): a sidebar of pages and, beside it, one row per preference of the page.
// Rows come from a table in the .cpp, so a new option is one line there plus its key in
// core/settings_schema. Changes go through SettingsStore::Change, which saves and tells the listeners,
// so the window itself applies nothing.
//
// UI thread only (the thread that created the Device).
class SettingsWindow {
public:
    SettingsWindow();
    ~SettingsWindow();
    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    bool Start(HINSTANCE instance, gfx::Device& device, platform::SettingsStore& settings);
    // Where the Updates page reads what was found, and what its "Check now" asks. May be null.
    void SetUpdates(platform::UpdateChecker* updates);
    // Called when "Report a problem" is pressed; the app gathers the report and opens GitHub.
    void SetReportHandler(std::function<void()> handler);
    void Stop();

    // Opens the window, or closes it when it is already the open one.
    void Toggle();
    // Opens the window on the Updates page (it comes to the front if it was open elsewhere).
    void OpenUpdates();
    // Draws again: after the theme or the language changed.
    void Repaint();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
