#include "core/tray_choice.h"

#include <algorithm>
#include <cctype>

namespace bruma::core {

namespace {

// shortcut: only ASCII letters fold case, which covers the app names that differ
// between runs by capitalisation; upgrade when a non-Latin name needs it.
bool SameName(const std::string& a, const std::string& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
               return std::tolower(x) == std::tolower(y);
           });
}

} // namespace

// A name cannot carry the separator or a line break, or the line could not be read back.
std::string TrayChoices::Clean(const std::string& name) {
    std::string out;
    for (const char c : name) out += (c == '|' || c == '\r' || c == '\n') ? ' ' : c;
    const size_t first = out.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    return out.substr(first, out.find_last_not_of(' ') - first + 1);
}

int TrayChoices::IndexOf(const std::string& name) const {
    for (size_t i = 0; i < names_.size(); ++i) {
        if (SameName(names_[i], name)) return static_cast<int>(i);
    }
    return -1;
}

TrayChoices TrayChoices::Parse(const std::string& line) {
    TrayChoices choices;
    size_t start = 0;
    while (start <= line.size()) {
        size_t end = line.find('|', start);
        if (end == std::string::npos) end = line.size();
        const std::string name = Clean(line.substr(start, end - start));
        if (!name.empty() && choices.IndexOf(name) < 0) choices.names_.push_back(name);
        start = end + 1;
    }
    return choices;
}

std::string TrayChoices::Serialize() const {
    std::string line;
    for (const std::string& name : names_) {
        if (!line.empty()) line += '|';
        line += name;
    }
    return line;
}

bool TrayChoices::Shown(const std::string& name) const {
    const std::string clean = Clean(name);
    return !clean.empty() && IndexOf(clean) >= 0;
}

bool TrayChoices::SetShown(const std::string& name, bool shown) {
    const std::string clean = Clean(name);
    if (clean.empty()) return false;
    const int index = IndexOf(clean);
    if (shown && index < 0) {
        names_.push_back(clean);
        return true;
    }
    if (!shown && index >= 0) {
        names_.erase(names_.begin() + index);
        return true;
    }
    return false;
}

} // namespace bruma::core
