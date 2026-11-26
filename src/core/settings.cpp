#include "core/settings.h"

#include <algorithm>

namespace bruma::core {

namespace {

std::string Trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

bool ValidKey(const std::string& key) {
    return !key.empty() && key.find_first_of("=\r\n") == std::string::npos;
}

} // namespace

Settings Settings::Parse(const std::string& text) {
    Settings settings;
    size_t start = 0;
    // A UTF-8 byte order mark is not part of the first key.
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) start = 3;

    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string line =
            Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        start = end == std::string::npos ? text.size() + 1 : end + 1;

        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;

        const std::string key = Trim(line.substr(0, equals));
        if (!ValidKey(key)) continue;
        settings.values_[key] = Trim(line.substr(equals + 1));
    }
    return settings;
}

std::string Settings::Serialize() const {
    std::string text;
    for (const auto& [key, value] : values_) {
        text += key;
        text += '=';
        text += value;
        text += '\n';
    }
    return text;
}

std::string Settings::Get(const std::string& key, const std::string& fallback) const {
    const auto found = values_.find(key);
    return found == values_.end() ? fallback : found->second;
}

bool Settings::GetBool(const std::string& key, bool fallback) const {
    const auto found = values_.find(key);
    if (found == values_.end()) return fallback;
    if (found->second == "1" || found->second == "true") return true;
    if (found->second == "0" || found->second == "false") return false;
    return fallback;
}

bool Settings::Set(const std::string& key, const std::string& value) {
    if (!ValidKey(key)) return false;

    std::string clean = value;
    std::replace(clean.begin(), clean.end(), '\n', ' ');
    std::replace(clean.begin(), clean.end(), '\r', ' ');
    clean = Trim(clean);

    const auto found = values_.find(key);
    if (found != values_.end() && found->second == clean) return false;
    values_[key] = clean;
    return true;
}

bool Settings::SetBool(const std::string& key, bool value) {
    return Set(key, value ? "1" : "0");
}

bool Settings::Remove(const std::string& key) { return values_.erase(key) > 0; }

} // namespace bruma::core
