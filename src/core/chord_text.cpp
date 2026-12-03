#include "core/chord_text.h"

#include <cctype>
#include <vector>

namespace bruma::core {

namespace {

struct NamedKey {
    const char* name;
    unsigned vk;
};

constexpr NamedKey kNamedKeys[] = {
    {"Space", 0x20}, {"Enter", 0x0D}, {"Tab", 0x09},   {"Left", 0x25},   {"Up", 0x26},     {"Right", 0x27},
    {"Down", 0x28},  {"Home", 0x24},  {"End", 0x23},   {"PageUp", 0x21}, {"PageDown", 0x22}, {"Insert", 0x2D},
    {"Delete", 0x2E},
};

bool SameText(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

// 0 for a name that is not a key.
unsigned KeyFromName(std::string_view name) {
    if (name.size() == 1) {
        const char ch = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) return static_cast<unsigned>(ch);
    }
    if (name.size() >= 2 && name.size() <= 3 && (name[0] == 'F' || name[0] == 'f')) {
        unsigned number = 0;
        for (size_t i = 1; i < name.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(name[i]))) return 0;
            number = number * 10 + static_cast<unsigned>(name[i] - '0');
        }
        if (number >= 1 && number <= 24 && name[1] != '0') return 0x70 + number - 1; // VK_F1..VK_F24
    }
    for (const NamedKey& key : kNamedKeys) {
        if (SameText(name, key.name)) return key.vk;
    }
    return 0;
}

std::string NameOfKey(unsigned vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
    if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x70 + 1);
    for (const NamedKey& key : kNamedKeys) {
        if (key.vk == vk) return key.name;
    }
    return "";
}

} // namespace

std::optional<Chord> ParseChordText(std::string_view text) {
    Chord chord;
    size_t start = 0;
    while (true) {
        const size_t plus = text.find('+', start);
        const std::string_view part = text.substr(start, plus == std::string_view::npos ? plus : plus - start);
        if (plus == std::string_view::npos) { // the last part is the key
            chord.vk = KeyFromName(part);
            return chord.vk ? std::optional<Chord>(chord) : std::nullopt;
        }
        bool& flag = SameText(part, "Ctrl")    ? chord.mods.ctrl
                     : SameText(part, "Alt")   ? chord.mods.alt
                     : SameText(part, "Shift") ? chord.mods.shift
                     : SameText(part, "Win")   ? chord.mods.win
                                               : chord.mods.mouse; // not a modifier name: rejected below
        if (&flag == &chord.mods.mouse || flag) return std::nullopt; // unknown or repeated modifier
        flag = true;
        start = plus + 1;
    }
}

std::string FormatChordText(const Chord& chord) {
    const std::string key = NameOfKey(chord.vk);
    if (key.empty()) return "";
    return std::string(chord.mods.ctrl ? "Ctrl+" : "") + (chord.mods.alt ? "Alt+" : "") + (chord.mods.shift ? "Shift+" : "") +
           (chord.mods.win ? "Win+" : "") + key;
}

bool IsValidSpotlightChord(const Chord& chord) {
    if (NameOfKey(chord.vk).empty()) return false;
    const Modifiers& m = chord.mods;
    if (!(m.ctrl || m.alt || m.win)) return false;
    const bool onlyWin = m.win && !m.ctrl && !m.alt;
    if (onlyWin && !m.shift && (chord.vk == 'E' || chord.vk == 'I')) return false;
    return !(onlyWin && m.shift && chord.vk == 'S');
}

} // namespace bruma::core
