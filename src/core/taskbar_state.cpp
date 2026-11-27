#include "core/taskbar_state.h"

#include <cstdlib>
#include <cwchar>

namespace bruma::core {

namespace {

// The value after "key=" on its own line, or kUntouched when the line is missing or not a number.
int ReadField(const std::string& text, const std::string& key, int lowest) {
    const std::string prefix = key + "=";
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        if (text.compare(at, prefix.size(), prefix) == 0) {
            const std::string value = text.substr(at + prefix.size(), end - at - prefix.size());
            char* stop = nullptr;
            const long number = std::strtol(value.c_str(), &stop, 10);
            const bool numeric = !value.empty() && stop && (*stop == '\0' || *stop == '\r');
            return numeric && number >= lowest && number < 1000000 ? static_cast<int>(number)
                                                                                    : TaskbarState::kUntouched;
        }
        at = end + 1;
    }
    return TaskbarState::kUntouched;
}

} // namespace

std::string FormatTaskbarState(const TaskbarState& state) {
    return "autohide=" + std::to_string(state.autohide) + "\nmonitors=" + std::to_string(state.monitors) + "\n";
}

TaskbarState ParseTaskbarState(const std::string& text) {
    TaskbarState state;
    // autohide is a set of flag bits, never "absent"; monitors can be absent (the value did not exist).
    state.autohide = ReadField(text, "autohide", 0);
    state.monitors = ReadField(text, "monitors", TaskbarState::kAbsent);
    return state;
}

bool IsExplorerTaskbarClass(const wchar_t* className) {
    return className && (wcscmp(className, L"Shell_TrayWnd") == 0 || wcscmp(className, L"Shell_SecondaryTrayWnd") == 0);
}

} // namespace bruma::core
