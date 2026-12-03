#pragma once
#include "core/hotkey.h"

#include <optional>
#include <string>
#include <string_view>

namespace bruma::core {

// A shortcut as the settings keep it: "Ctrl+Alt+K", modifiers in the order Ctrl, Alt, Shift, Win and then the key.
// The parse is case-insensitive and returns nothing for text that is not one modifier set plus one known key
// (letters, digits, F1-F24, Space, Enter, Tab, the arrows, Home, End, PageUp, PageDown, Insert, Delete).
std::optional<Chord> ParseChordText(std::string_view text);
std::string FormatChordText(const Chord& chord);

// A shortcut the user may give Spotlight: Ctrl, Alt or Win plus a key (Shift alone does not count, it would
// swallow capital letters), and not one that Bruma already uses (Win+E, Win+I, Win+Shift+S).
bool IsValidSpotlightChord(const Chord& chord);

} // namespace bruma::core
