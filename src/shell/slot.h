#pragma once

namespace bruma::shell {

// What a click on the bar's system pill lands on. Volume, Network and Bluetooth
// own a panel; Mic has none and toggles capture mute instead.
enum class Slot { None, Volume, Network, Mic, Bluetooth, Settings };

constexpr int kSlotCount = 6;

} // namespace bruma::shell
