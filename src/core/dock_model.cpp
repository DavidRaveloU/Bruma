#include "core/dock_model.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>

#include "core/lyrics.h"

namespace bruma::core {

namespace {

constexpr wchar_t kAppsFolder[] = L"shell:AppsFolder\\";
constexpr wchar_t kSeparator = L'|';

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

std::string ToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), size, nullptr, nullptr);
    return out;
}

} // namespace

std::wstring EntryOf(const DockWindow& window) {
    if (!window.packaged.empty()) return std::wstring(kAppsFolder) + window.packaged;
    return window.exePath;
}

std::wstring LabelOf(const std::wstring& entry) {
    const std::wstring folder = kAppsFolder;
    if (entry.size() > folder.size() && Lower(entry.substr(0, folder.size())) == Lower(folder)) {
        // "Microsoft.WindowsTerminal_8wekyb3d8bbwe!App" names the app before the '_' or '!'.
        std::wstring id = entry.substr(folder.size());
        const size_t cut = id.find_first_of(L"_!");
        if (cut != std::wstring::npos && cut > 0) id.resize(cut);
        const size_t dot = id.find_last_of(L'.');
        return dot != std::wstring::npos && dot + 1 < id.size() ? id.substr(dot + 1) : id;
    }
    const size_t slash = entry.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? entry : entry.substr(slash + 1);
    if (name.size() > 4 && Lower(name.substr(name.size() - 4)) == L".exe") name.resize(name.size() - 4);
    return name;
}

bool SameEntry(const std::wstring& a, const std::wstring& b) { return !a.empty() && Lower(a) == Lower(b); }

std::vector<DockItem> BuildDockItems(const std::vector<std::wstring>& pins, const std::vector<DockWindow>& windows,
                                     std::vector<std::wstring>& openOrder) {
    std::vector<DockItem> items;
    for (const std::wstring& pin : pins) {
        DockItem item;
        item.entry = pin;
        item.label = LabelOf(pin);
        item.pinned = true;
        items.push_back(std::move(item));
    }
    const size_t pinned = items.size();

    // Windows go to the pinned item that names their app; the rest start an item of their own.
    std::vector<std::wstring> openNow;
    std::vector<DockItem> unpinned;
    for (const DockWindow& window : windows) {
        const std::wstring entry = EntryOf(window);
        if (entry.empty()) continue;
        DockItem* target = nullptr;
        for (size_t i = 0; i < pinned && !target; ++i) {
            if (SameEntry(items[i].entry, entry)) target = &items[i];
        }
        for (DockItem& item : unpinned) {
            if (!target && SameEntry(item.entry, entry)) target = &item;
        }
        if (!target) {
            DockItem item;
            item.entry = entry;
            item.label = LabelOf(entry);
            unpinned.push_back(std::move(item));
            target = &unpinned.back();
            openNow.push_back(entry);
        }
        target->windows.push_back(window.handle);
        target->active = target->active || window.active;
    }

    // Order of first sight: forget what closed, then add what is new at the end.
    openOrder.erase(std::remove_if(openOrder.begin(), openOrder.end(),
                                   [&](const std::wstring& known) {
                                       return std::none_of(openNow.begin(), openNow.end(),
                                                           [&](const std::wstring& now) { return SameEntry(now, known); });
                                   }),
                    openOrder.end());
    for (const std::wstring& entry : openNow) {
        if (std::none_of(openOrder.begin(), openOrder.end(),
                         [&](const std::wstring& known) { return SameEntry(known, entry); })) {
            openOrder.push_back(entry);
        }
    }
    for (const std::wstring& known : openOrder) {
        for (DockItem& item : unpinned) {
            if (SameEntry(item.entry, known)) items.push_back(std::move(item));
        }
    }
    return items;
}

std::string FormatDockPins(const std::vector<std::wstring>& pins) {
    std::string text;
    std::vector<std::wstring> seen;
    for (const std::wstring& pin : pins) {
        if (pin.empty() || pin.find(kSeparator) != std::wstring::npos || seen.size() >= kMaxDockPins) continue;
        if (std::any_of(seen.begin(), seen.end(), [&](const std::wstring& s) { return SameEntry(s, pin); })) continue;
        seen.push_back(pin);
        if (!text.empty()) text += '|';
        text += ToUtf8(pin);
    }
    return text;
}

std::vector<std::wstring> ParseDockPins(const std::string& utf8) {
    std::vector<std::wstring> pins;
    size_t at = 0;
    while (at <= utf8.size()) {
        size_t end = utf8.find('|', at);
        if (end == std::string::npos) end = utf8.size();
        const std::wstring entry = Utf8ToWide(std::string_view(utf8).substr(at, end - at));
        if (!entry.empty() && pins.size() < kMaxDockPins &&
            std::none_of(pins.begin(), pins.end(), [&](const std::wstring& p) { return SameEntry(p, entry); })) {
            pins.push_back(entry);
        }
        at = end + 1;
    }
    return pins;
}

std::vector<std::wstring> TogglePin(std::vector<std::wstring> pins, const std::wstring& entry) {
    const auto found = std::find_if(pins.begin(), pins.end(), [&](const std::wstring& p) { return SameEntry(p, entry); });
    if (found != pins.end()) {
        pins.erase(found);
    } else if (!entry.empty() && pins.size() < kMaxDockPins) {
        pins.push_back(entry);
    }
    return pins;
}

std::vector<std::wstring> MovePin(std::vector<std::wstring> pins, int from, int to) {
    const int count = static_cast<int>(pins.size());
    if (from < 0 || from >= count || to < 0 || to >= count || from == to) return pins;
    std::wstring moved = std::move(pins[static_cast<size_t>(from)]);
    pins.erase(pins.begin() + from);
    pins.insert(pins.begin() + to, std::move(moved));
    return pins;
}

DockClick ClickAction(const DockItem& item) {
    if (!item.running()) return DockClick::Launch;
    if (!item.active) return DockClick::Activate;
    return item.windows.size() > 1 ? DockClick::Cycle : DockClick::Minimise;
}

} // namespace bruma::core
