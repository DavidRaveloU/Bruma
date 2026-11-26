#pragma once

namespace bruma::shell {

// What a click on the bar's right side lands on. Every slot but Mic owns a panel;
// Mic has none and toggles capture mute instead. Power is the button after the
// system pill, not one of its icons. Tray is the overflow button that lists the
// tray icons; the icons themselves are not slots, they belong to their apps.
enum class Slot { None, Volume, Network, Mic, Bluetooth, Settings, Power, Tray };

constexpr int kSlotCount = 8;

} // namespace bruma::shell
