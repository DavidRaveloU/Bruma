#include "check.h"
#include "core/system_icons.h"

void RunSystemIconsTests() {
    using namespace bruma::core;

    // The default row is every icon, in the order the bar always had, and it round-trips.
    const std::vector<int> all = ParseSystemIcons(DefaultSystemIcons());
    const std::vector<int> original = {kItemVolume, kItemNetwork, kItemMic,       kItemInput,
                                       kItemPicker, kItemBluetooth, kItemBattery, kItemSettings};
    CHECK(all == original);
    CHECK(SerializeSystemIcons(all) == DefaultSystemIcons());

    // Unknown words, repeats and spaces are ignored; the order the file gives is kept.
    CHECK(ParseSystemIcons(" battery , mic,nothing,mic,volume") == (std::vector<int>{kItemBattery, kItemMic, kItemVolume}));
    CHECK(ParseSystemIcons("").empty());

    // Hidden icons follow the shown ones in the settings list.
    const std::vector<int> listed = AllSystemItems({kItemMic, kItemVolume});
    CHECK(listed.size() == kSystemItemCount && listed[0] == kItemMic && listed[1] == kItemVolume);

    // Moving swaps with the neighbour and stops at the ends.
    std::vector<int> order = {kItemVolume, kItemMic, kItemBattery};
    CHECK(MoveSystemIcon(order, 1, -1) && order[0] == kItemMic && order[1] == kItemVolume);
    CHECK(!MoveSystemIcon(order, 0, -1));
    CHECK(!MoveSystemIcon(order, 2, +1));

    // A drag takes one icon to any place; the others close the gap.
    std::vector<int> dragged = {kItemVolume, kItemMic, kItemBattery, kItemSettings};
    CHECK(MoveSystemIconTo(dragged, 0, 2) && dragged == (std::vector<int>{kItemMic, kItemBattery, kItemVolume, kItemSettings}));
    CHECK(MoveSystemIconTo(dragged, 3, 0) && dragged == (std::vector<int>{kItemSettings, kItemMic, kItemBattery, kItemVolume}));
    CHECK(!MoveSystemIconTo(dragged, 1, 1) && !MoveSystemIconTo(dragged, -1, 2) && !MoveSystemIconTo(dragged, 0, 4));

    // Hiding and showing; the pill never empties.
    CHECK(SetSystemIconShown(order, kItemMic, false) && order.size() == 2);
    CHECK(SetSystemIconShown(order, kItemMic, true) && order.back() == kItemMic);
    std::vector<int> single = {kItemVolume};
    CHECK(!SetSystemIconShown(single, kItemVolume, false) && single.size() == 1);

    // At every width the default row drops icons in the order the bar always did.
    CHECK(PlanSystemIcons(all, 8).shown == all);
    CHECK(PlanSystemIcons(all, 7).shown.size() == 7 && PlanSystemIcons(all, 7).batteryPosition == 5);
    const SystemIconPlan six = PlanSystemIcons(all, 6);
    CHECK(six.shown == (std::vector<int>{kItemVolume, kItemNetwork, kItemMic, kItemBluetooth, kItemBattery, kItemSettings}));
    CHECK(six.batteryPosition == 4);
    CHECK(PlanSystemIcons(all, 5).batteryPosition == -1);
    CHECK(PlanSystemIcons(all, 2).shown == (std::vector<int>{kItemVolume, kItemNetwork}));

    // The user's own order survives dropping, and a short list is never padded.
    const std::vector<int> mine = {kItemSettings, kItemVolume, kItemBattery};
    CHECK(PlanSystemIcons(mine, 8).shown == mine);
    CHECK(PlanSystemIcons(mine, 2).shown == (std::vector<int>{kItemVolume, kItemSettings}) ||
          PlanSystemIcons(mine, 2).shown == (std::vector<int>{kItemSettings, kItemVolume}));
    CHECK(PlanSystemIcons(mine, 0).shown.size() == 1); // at least one stays
}
