#pragma once

namespace bruma::shell {

// What a click on the bar's right side lands on. Every slot but Mic owns a panel;
// Mic has none and toggles capture mute instead. Power is the button after the
// system pill, not one of its icons. Tray is the overflow button that lists the
// tray icons; the icons themselves are not slots, they belong to their apps.
// Battery is the last system icon and opens the power plans.
enum class Slot { None, Volume, Network, Mic, Bluetooth, Settings, Power, Tray, Battery };

constexpr int kSlotCount = 9;

} // namespace bruma::shell
