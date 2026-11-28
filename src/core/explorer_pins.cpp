#include "core/explorer_pins.h"

#include <algorithm>
#include <cwctype>

namespace bruma::core {

namespace {

// "C:\Users\Ada\" and "C:\Users\Ada" are one folder; a drive root keeps its backslash ("C:\").
std::wstring Clean(std::wstring path) {
    while (path.size() > 3 && path.back() == L'\\') path.pop_back();
    return path;
}

bool SameText(const std::wstring& a, const std::wstring& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
}

std::size_t IndexOf(const Pins& pins, const std::wstring& path) {
    for (std::size_t i = 0; i < pins.size(); ++i) {
        if (SamePath(pins[i], path)) return i;
    }
    return pins.size();
}

} // namespace

bool SamePath(const std::wstring& a, const std::wstring& b) { return SameText(Clean(a), Clean(b)); }

bool IsPinned(const Pins& pins, const std::wstring& path) { return IndexOf(pins, path) < pins.size(); }

void Unpin(Pins& pins, const std::wstring& path) {
    const std::size_t at = IndexOf(pins, path);
    if (at < pins.size()) pins.erase(pins.begin() + static_cast<std::ptrdiff_t>(at));
}

void TogglePin(Pins& pins, const std::wstring& path) {
    if (Clean(path).empty()) return;
    if (IsPinned(pins, path)) Unpin(pins, path);
    else pins.push_back(Clean(path));
}

void PinAt(Pins& pins, const std::vector<std::wstring>& paths, std::size_t at) {
    at = std::min(at, pins.size());
    Pins result;
    const auto moving = [&](const std::wstring& p) {
        return std::any_of(paths.begin(), paths.end(), [&](const std::wstring& q) { return SamePath(p, q); });
    };
    const auto insert = [&] {
        for (const std::wstring& p : paths) {
            if (!Clean(p).empty() && !IsPinned(result, p)) result.push_back(Clean(p));
        }
    };
    for (std::size_t i = 0; i <= pins.size(); ++i) {
        if (i == at) insert();
        if (i == pins.size()) break;
        if (!moving(pins[i])) result.push_back(pins[i]);
    }
    pins = std::move(result);
}

void MovePin(Pins& pins, std::size_t index, int delta) {
    if (index >= pins.size() || (delta != -1 && delta != 1)) return;
    const std::size_t to = delta < 0 ? index - 1 : index + 1;
    if (delta < 0 ? index == 0 : to >= pins.size()) return;
    std::swap(pins[index], pins[to]);
}

bool FollowMoved(Pins& pins, const std::wstring& from, const std::wstring& to) {
    const std::wstring source = Clean(from);
    if (source.empty() || Clean(to).empty()) return false;
    bool changed = false;
    for (std::wstring& pin : pins) {
        if (SamePath(pin, source)) {
            pin = Clean(to);
            changed = true;
        } else if (pin.size() > source.size() && SameText(pin.substr(0, source.size()), source) && pin[source.size()] == L'\\') {
            pin = Clean(to) + pin.substr(source.size());
            changed = true;
        }
    }
    return changed;
}

Pins ParsePins(const std::wstring& text) {
    Pins pins;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find_first_of(L"\r\n", start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        while (!line.empty() && (line.front() == L' ' || line.front() == 0xFEFF)) line.erase(line.begin());
        while (!line.empty() && line.back() == L' ') line.pop_back();
        if (!line.empty() && !IsPinned(pins, line)) pins.push_back(Clean(line));
        start = end + 1;
    }
    return pins;
}

std::wstring SerializePins(const Pins& pins) {
    std::wstring out;
    for (const std::wstring& pin : pins) out += pin + L"\n";
    return out;
}

} // namespace bruma::core
