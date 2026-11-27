#include "core/island_notice.h"

#include <algorithm>
#include <cwctype>

namespace bruma::core {

std::vector<std::wstring> ConnectionTracker::Observe(const std::vector<BluetoothDeviceInfo>& devices) {
    std::vector<Link> now;
    std::vector<std::wstring> arrived;
    const auto has = [](const std::vector<Link>& links, const std::wstring& key) {
        return std::any_of(links.begin(), links.end(), [&](const Link& l) { return l.key == key; });
    };
    for (const BluetoothDeviceInfo& device : devices) {
        if (!device.connected) continue;
        std::wstring key = DeviceKeyFromId(device.id);
        if (has(now, key)) continue;
        if (primed_ && !device.name.empty() && !has(connected_, key)) arrived.push_back(device.name);
        now.push_back({std::move(key), device.name});
    }
    left_.clear();
    for (const Link& link : connected_) {
        if (!link.name.empty() && !has(now, link.key)) left_.push_back(link.name);
    }
    connected_ = std::move(now);
    primed_ = true;
    return arrived;
}

std::wstring DriveLettersFromMask(unsigned long mask) {
    std::wstring letters;
    for (int bit = 0; bit < 26; ++bit) {
        if (mask & (1ul << bit)) letters += static_cast<wchar_t>(L'A' + bit);
    }
    return letters;
}

std::wstring ClipboardGlance(const std::wstring& text, std::size_t maxChars) {
    std::wstring line;
    bool gap = false;
    for (const wchar_t c : text) {
        if (std::iswspace(c) || c == 0) {
            gap = !line.empty();
            continue;
        }
        if (gap) line += L' ';
        gap = false;
        line += c;
    }
    if (line.size() > maxChars) {
        line.resize(maxChars > 0 ? maxChars - 1 : 0);
        line += L'…';
    }
    return line;
}

} // namespace bruma::core
