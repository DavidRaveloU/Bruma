#pragma once

namespace bruma::shell {

// What a click on the bar's right side lands on. Every slot but Mic owns a panel;
// Mic has none and toggles capture mute instead. Power is the button after the
// system pill, not one of its icons. Tray is the overflow button that lists the
// tray icons; the icons themselves are not slots, they belong to their apps.
// Battery is the last system icon and opens the power plans. Clock is the date and
// time text, which opens the calendar. App is the focused app's name on the left,
// which opens the menu for that app's window. Avatar is the account picture, which
// opens the profile panel. Media is the island in the centre while something plays,
// which expands into the media panel.
enum class Slot {
    None, Volume, Network, Mic, Bluetooth, Settings, Power, Tray, Battery, Clock, App, Avatar,
    Media
};

constexpr int kSlotCount = 13;

} // namespace bruma::shell
