#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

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

// A sketch of the bar with the right-pill icons in `order` (item indexes of core/system_icons.h), drawn from the
// bar settings. Shared by the Bar page and the first-run tour.
void PaintBarPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* icon, IDWriteTextFormat* fine,
                     const platform::SettingsStore& settings, const D2D1_RECT_F& area, const std::vector<int>& order);
// The dock with app icons at the chosen size, one grown under the pointer when magnifying; `dots` adds the running
// dots. "Off" in `text` when the dock is disabled. Shared by the Dock page and the first-run tour.
void PaintDockPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* text, const platform::SettingsStore& settings,
                      const D2D1_RECT_F& area, float scale, bool dots);
// The expanded island: its tabs (only the ones that are on) and a line of what is playing. Shared like the dock.
void PaintIslandPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* text, const platform::SettingsStore& settings,
                        const D2D1_RECT_F& area);
// The name of a right-pill icon, as a TrMark'd key (translate it where it is drawn).
const wchar_t* BarIconLabel(int item);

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
    // Called when "Show the tour" is pressed.
    void SetTourHandler(std::function<void()> handler);
    // Closes Bruma, or closes it and starts it again (`restart`). Called from the UI thread of Settings.
    void SetCloseHandler(std::function<void(bool restart)> handler);
    // Asks for a folder, starting at the one given, and returns it (empty when cancelled). Called on a thread of its own,
    // so it may block until the explorer's chooser closes. Without one, Settings shows the system's dialog.
    void SetFolderChooser(std::function<std::wstring(const std::wstring& start, HWND owner)> chooser);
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
