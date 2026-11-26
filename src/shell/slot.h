#pragma once

namespace bruma::shell {

// What a click on the bar's right side lands on. Every slot but Mic owns a panel;
// Mic has none and toggles capture mute instead. Power is the button after the
// system pill, not one of its icons. Tray is the overflow button that lists the
// tray icons; the icons themselves are not slots, they belong to their apps.
// Battery is the last system icon and opens the power plans. Clock is the date and
// time text, which opens the calendar.
enum class Slot { None, Volume, Network, Mic, Bluetooth, Settings, Power, Tray, Battery, Clock };

constexpr int kSlotCount = 10;

} // namespace bruma::shell
