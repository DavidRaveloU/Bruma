#include "check.h"

#include "core/chord_text.h"

using namespace bruma::core;

namespace {

bool Valid(const char* text) {
    const auto chord = ParseChordText(text);
    return chord && IsValidSpotlightChord(*chord);
}

} // namespace

void RunChordTextTests() {
    // Valid: Ctrl, Alt or Win plus one key.
    CHECK(Valid("Alt+Space"));
    CHECK(Valid("Ctrl+Alt+K"));
    CHECK(Valid("Win+Space"));
    CHECK(Valid("Ctrl+Shift+F12"));
    CHECK(Valid("alt+space")); // case-insensitive

    // Invalid: a lone key, Shift alone, only modifiers, garbage, and the shortcuts Bruma already owns.
    CHECK(ParseChordText("K") && !Valid("K"));
    CHECK(!Valid("Shift+K"));
    CHECK(!Valid("Ctrl+Alt"));
    CHECK(!ParseChordText("Ctrl+Alt+"));
    CHECK(!ParseChordText(""));
    CHECK(!ParseChordText("hello world"));
    CHECK(!ParseChordText("Ctrl+Ctrl+K"));
    CHECK(!ParseChordText("Ctrl+K+L"));
    CHECK(!ParseChordText("Ctrl+F25"));
    CHECK(!Valid("Win+E"));
    CHECK(!Valid("Win+I"));
    CHECK(!Valid("Win+Shift+S"));
    CHECK(Valid("Ctrl+Win+E"));

    // Round trip, and the canonical order whatever order was typed.
    for (const char* text : {"Alt+Space", "Ctrl+Alt+K", "Ctrl+Alt+Shift+Win+F24", "Ctrl+Left", "Alt+7"}) {
        const auto chord = ParseChordText(text);
        CHECK(chord && FormatChordText(*chord) == text);
    }
    const auto shuffled = ParseChordText("Win+shift+alt+ctrl+enter");
    CHECK(shuffled && FormatChordText(*shuffled) == "Ctrl+Alt+Shift+Win+Enter");
    const auto alt = ParseChordText("Alt+Space");
    CHECK(alt && alt->vk == 0x20 && alt->mods.alt && !alt->mods.ctrl && !alt->mods.win && !alt->mods.shift);
}
