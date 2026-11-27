#pragma once

namespace bruma::shell {

// What a click on the bar's right side lands on. Every slot but Mic owns a panel;
// Mic has none and toggles capture mute instead. Power is the button after the
// system pill, not one of its icons. Tray is the overflow button that lists the
// tray icons; the icons themselves are not slots, they belong to their apps.
// Battery is the last system icon and opens the power plans. Clock is the date and
// time text, which opens the calendar. App is the focused app's name on the left,
// which opens the menu for that app's window. Avatar is the account picture, which
// opens the profile panel. Island is the centre of the bar, which expands into the
// island panel: the music widget while something plays, a small button otherwise.
// Input is the keyboard icon after the microphone, which opens the layout menu.
// Picker is the eyedropper icon after it; it has no panel and starts the colour picker.
enum class Slot {
    None, Volume, Network, Mic, Bluetooth, Settings, Power, Tray, Battery, Clock, App, Avatar,
    Island, Input, Picker
};

constexpr int kSlotCount = 15;

} // namespace bruma::shell
