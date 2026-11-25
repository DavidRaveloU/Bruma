#pragma once

namespace bruma::shell {

// What a click on the bar's right side lands on. Every slot but Mic owns a panel;
// Mic has none and toggles capture mute instead. Power is the button after the
// system pill, not one of its icons.
enum class Slot { None, Volume, Network, Mic, Bluetooth, Settings, Power };

constexpr int kSlotCount = 7;

} // namespace bruma::shell
