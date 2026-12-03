#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace bruma::core {

// The icons of the bar's system pill, as the user arranges them. The numbers are the bar's own item
// indexes (shell/bar/bar.cpp): they name an icon, they are not positions.
enum SystemItem {
    kItemVolume = 0,
    kItemNetwork = 1,
    kItemMic = 2,
    kItemBluetooth = 3,
    kItemSettings = 4,
    kItemBattery = 5,
    kItemInput = 6,  // the keyboard layout
    kItemPicker = 7, // the colour picker
    kSystemItemCount = 8,
};

// An item's name as the settings file spells it ("volume", "network", ...), and back; -1 for an unknown word.
const char* SystemItemName(int item);
int SystemItemFromName(std::string_view name);

// The setting: the shown icons in order, comma separated. Unknown words and repeats are ignored.
std::vector<int> ParseSystemIcons(std::string_view text);
std::string SerializeSystemIcons(const std::vector<int>& items);
std::string DefaultSystemIcons(); // every icon, in the order the bar always had

// All eight items for the settings list: the shown ones in their order, then the hidden ones.
std::vector<int> AllSystemItems(const std::vector<int>& shown);

// Moves the item at `position` of `shown` one place (-1 earlier, +1 later); false at the ends.
bool MoveSystemIcon(std::vector<int>& shown, int position, int delta);

// Takes the icon at `from` and puts it at `to` (the others shift), as a drag does. False when either place
// is outside the list or they are the same.
bool MoveSystemIconTo(std::vector<int>& shown, int from, int to);
// Shows an item (at the end) or hides it; the last icon cannot be hidden, so the pill never empties.
bool SetSystemIconShown(std::vector<int>& shown, int item, bool visible);

// What the pill holds at a given width: the user's icons, the least important dropped one by one until at
// most `fit` remain. Drop order (the bar's own): colour picker, keyboard layout, battery, control centre,
// Bluetooth, microphone, network, volume.
struct SystemIconPlan {
    std::vector<int> shown;
    int batteryPosition = -1; // where the battery sits in `shown`, or -1
};
SystemIconPlan PlanSystemIcons(const std::vector<int>& wanted, int fit);

} // namespace bruma::core
