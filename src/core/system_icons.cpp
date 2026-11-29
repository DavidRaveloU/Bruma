#include "core/system_icons.h"

#include <algorithm>

namespace bruma::core {

namespace {
constexpr const char* kNames[kSystemItemCount] = {"volume",   "network", "mic",   "bluetooth",
                                                  "settings", "battery", "input", "picker"};
// The order the bar always had: the same one the pill showed before it was configurable.
constexpr int kDefaultOrder[kSystemItemCount] = {kItemVolume,    kItemNetwork, kItemMic,
                                                 kItemInput,     kItemPicker,  kItemBluetooth,
                                                 kItemBattery,   kItemSettings};
// Most expendable first.
constexpr int kDropOrder[kSystemItemCount] = {kItemPicker,    kItemInput,   kItemBattery,
                                              kItemSettings,  kItemBluetooth, kItemMic,
                                              kItemNetwork,   kItemVolume};
} // namespace

const char* SystemItemName(int item) {
    return item >= 0 && item < kSystemItemCount ? kNames[item] : "";
}

int SystemItemFromName(std::string_view name) {
    for (int i = 0; i < kSystemItemCount; ++i) {
        if (name == kNames[i]) return i;
    }
    return -1;
}

std::vector<int> ParseSystemIcons(std::string_view text) {
    std::vector<int> out;
    while (!text.empty()) {
        const size_t comma = text.find(',');
        std::string_view word = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        while (!word.empty() && word.front() == ' ') word.remove_prefix(1);
        while (!word.empty() && word.back() == ' ') word.remove_suffix(1);
        const int item = SystemItemFromName(word);
        if (item >= 0 && std::find(out.begin(), out.end(), item) == out.end()) out.push_back(item);
    }
    return out;
}

std::string SerializeSystemIcons(const std::vector<int>& items) {
    std::string out;
    for (const int item : items) {
        if (!out.empty()) out += ',';
        out += SystemItemName(item);
    }
    return out;
}

std::string DefaultSystemIcons() {
    return SerializeSystemIcons(std::vector<int>(std::begin(kDefaultOrder), std::end(kDefaultOrder)));
}

std::vector<int> AllSystemItems(const std::vector<int>& shown) {
    std::vector<int> out = shown;
    for (int i = 0; i < kSystemItemCount; ++i) {
        if (std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
    }
    return out;
}

bool MoveSystemIcon(std::vector<int>& shown, int position, int delta) {
    const int to = position + delta;
    if (position < 0 || position >= static_cast<int>(shown.size())) return false;
    if (to < 0 || to >= static_cast<int>(shown.size())) return false;
    std::swap(shown[position], shown[to]);
    return true;
}

bool MoveSystemIconTo(std::vector<int>& shown, int from, int to) {
    const int count = static_cast<int>(shown.size());
    if (from < 0 || from >= count || to < 0 || to >= count || from == to) return false;
    const int item = shown[from];
    shown.erase(shown.begin() + from);
    shown.insert(shown.begin() + to, item);
    return true;
}

bool SetSystemIconShown(std::vector<int>& shown, int item, bool visible) {
    const auto at = std::find(shown.begin(), shown.end(), item);
    if (visible) {
        if (at != shown.end() || item < 0 || item >= kSystemItemCount) return false;
        shown.push_back(item);
        return true;
    }
    if (at == shown.end() || shown.size() <= 1) return false;
    shown.erase(at);
    return true;
}

SystemIconPlan PlanSystemIcons(const std::vector<int>& wanted, int fit) {
    SystemIconPlan plan;
    plan.shown = wanted;
    for (const int drop : kDropOrder) {
        if (static_cast<int>(plan.shown.size()) <= (std::max)(fit, 1)) break;
        const auto at = std::find(plan.shown.begin(), plan.shown.end(), drop);
        if (at != plan.shown.end()) plan.shown.erase(at);
    }
    const auto battery = std::find(plan.shown.begin(), plan.shown.end(), kItemBattery);
    if (battery != plan.shown.end()) plan.batteryPosition = static_cast<int>(battery - plan.shown.begin());
    return plan;
}

} // namespace bruma::core
