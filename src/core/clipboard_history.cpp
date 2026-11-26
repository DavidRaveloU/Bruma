#include "core/clipboard_history.h"

#include <algorithm>
#include <cwctype>

namespace bruma::core {

namespace {

bool Blank(const std::wstring& text) {
    return std::all_of(text.begin(), text.end(), [](wchar_t c) { return std::iswspace(c) != 0; });
}

} // namespace

bool ClipboardHistory::Add(const std::wstring& text) {
    if (Blank(text) || text.size() > kMaxChars) return false;

    const auto same = std::find_if(items_.begin(), items_.end(),
                                   [&](const ClipboardItem& item) { return item.text == text; });
    if (same == items_.begin() && same != items_.end()) return false; // already the newest
    if (same != items_.end()) {
        std::rotate(items_.begin(), same, same + 1);
    } else {
        items_.insert(items_.begin(), ClipboardItem{nextId_++, text});
        if (items_.size() > kMaxItems) items_.pop_back();
    }
    ++revision_;
    return true;
}

bool ClipboardHistory::Remove(unsigned long long id) {
    const auto it = std::find_if(items_.begin(), items_.end(),
                                 [&](const ClipboardItem& item) { return item.id == id; });
    if (it == items_.end()) return false;
    items_.erase(it);
    ++revision_;
    return true;
}

void ClipboardHistory::Clear() {
    if (items_.empty()) return;
    items_.clear();
    ++revision_;
}

std::wstring ClipboardPreview(const std::wstring& text, size_t maxChars) {
    std::wstring line;
    bool pendingSpace = false;
    for (const wchar_t c : text) {
        if (std::iswspace(c)) {
            pendingSpace = !line.empty();
            continue;
        }
        if (pendingSpace) line.push_back(L' ');
        pendingSpace = false;
        line.push_back(c);
    }
    if (line.size() > maxChars) {
        line.resize(maxChars > 0 ? maxChars - 1 : 0);
        line.push_back(L'…');
    }
    return line;
}

} // namespace bruma::core
