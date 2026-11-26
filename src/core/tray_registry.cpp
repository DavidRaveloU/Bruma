#include "core/tray_registry.h"

#include <algorithm>

namespace bruma::core {

bool TrayId::HasGuid() const {
    return std::any_of(guid.begin(), guid.end(), [](unsigned char byte) { return byte != 0; });
}

bool TrayId::Matches(const TrayId& other) const {
    if (HasGuid() && other.HasGuid()) return guid == other.guid;
    return window == other.window && id == other.id;
}

int TrayRegistry::IndexOf(const TrayId& id) const {
    for (size_t i = 0; i < icons_.size(); ++i) {
        if (icons_[i].id.Matches(id)) return static_cast<int>(i);
    }
    return -1;
}

const TrayIcon* TrayRegistry::Find(const TrayId& id) const {
    const int index = IndexOf(id);
    return index < 0 ? nullptr : &icons_[static_cast<size_t>(index)];
}

TrayRegistry::Result TrayRegistry::Notify(TrayMessage message, const TrayUpdate& update) {
    Result result;
    int index = IndexOf(update.id);

    switch (message) {
    case TrayMessage::Add:
        // An app that adds an icon it already has (it does, after TaskbarCreated)
        // updates it rather than showing it twice.
        if (index < 0) {
            TrayIcon fresh;
            fresh.id = update.id;
            icons_.push_back(fresh);
            index = static_cast<int>(icons_.size()) - 1;
            result.changed = true;
        }
        break;
    case TrayMessage::Modify:
        if (index < 0) return result;
        break;
    case TrayMessage::Delete:
        if (index < 0) return result;
        if (icons_[static_cast<size_t>(index)].icon) {
            result.release.push_back(icons_[static_cast<size_t>(index)].icon);
        }
        icons_.erase(icons_.begin() + index);
        result.ok = true;
        result.changed = true;
        return result;
    case TrayMessage::SetVersion:
        if (index < 0) return result;
        icons_[static_cast<size_t>(index)].version = update.version;
        result.ok = true;
        return result;
    }

    TrayIcon& icon = icons_[static_cast<size_t>(index)];
    if (update.hasCallback) icon.callback = update.callback;
    if (update.hasIcon && update.icon != icon.icon) {
        if (icon.icon) result.release.push_back(icon.icon);
        icon.icon = update.icon;
        result.changed = true;
    }
    if (update.hasTip && update.tip != icon.tip) {
        icon.tip = update.tip;
        result.changed = true;
    }
    if (update.hasHidden && update.hidden != icon.hidden) {
        icon.hidden = update.hidden;
        result.changed = true;
    }
    // Once an icon is known by a GUID, later calls that omit it still match.
    if (update.id.HasGuid()) icon.id.guid = update.id.guid;

    result.ok = true;
    return result;
}

std::vector<TrayHandle> TrayRegistry::Prune(const std::function<bool(TrayHandle)>& alive) {
    std::vector<TrayHandle> release;
    for (auto it = icons_.begin(); it != icons_.end();) {
        if (alive(it->id.window)) {
            ++it;
            continue;
        }
        if (it->icon) release.push_back(it->icon);
        it = icons_.erase(it);
    }
    return release;
}

std::wstring TrayStableName(const std::wstring& tip, const std::wstring& program) {
    std::wstring name = tip.substr(0, tip.find_first_of(L"\r\n:"));
    while (!name.empty() && name.back() == L' ') name.pop_back();
    while (!name.empty() && name.front() == L' ') name.erase(name.begin());
    return name.empty() ? program : name;
}

} // namespace bruma::core
