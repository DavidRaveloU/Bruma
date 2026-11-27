#pragma once
#include <string>

namespace bruma::core {

// What Bruma changed to keep the Windows taskbar away, so that it can be put back exactly, also
// after a crash. Pure: the platform layer reads and writes the real settings; this only holds
// the numbers and their file format.
struct TaskbarState {
    static constexpr int kUntouched = -2; // Bruma did not change this setting
    static constexpr int kAbsent = -1;    // for `monitors`: the registry value did not exist

    // The taskbar's ABS_ flags before autohide was turned off; kUntouched if it was not on.
    int autohide = kUntouched;
    // MMTaskbarEnabled before it was set to 0 ("taskbar on all monitors"); kAbsent, 0 or 1.
    int monitors = kUntouched;

    bool Changed() const { return autohide != kUntouched || monitors != kUntouched; }
};

// "autohide=<n>\nmonitors=<n>\n". Unreadable or missing lines leave a field untouched, so a
// damaged file restores nothing rather than something wrong.
std::string FormatTaskbarState(const TaskbarState& state);
TaskbarState ParseTaskbarState(const std::string& text);

// The windows of Explorer's taskbar: one per monitor.
bool IsExplorerTaskbarClass(const wchar_t* className);

} // namespace bruma::core
