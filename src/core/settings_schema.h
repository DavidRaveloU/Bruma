#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/settings.h"

namespace bruma::core {

// Every preference the program reads, in one table: its kind, its default and where the settings window
// lists it. The default lives only here, so a read never carries its own and "restore defaults" is one
// operation. Pure data and rules: no file, no Windows.
enum class SettingKind {
    Bool,   // "1" / "0"
    Int,    // a whole number inside [min, max]
    Choice, // one of the words in `choices`, separated by '|'
    Text,   // anything on one line
};

struct SettingDef {
    const char* key;
    SettingKind kind;
    const char* def;     // the default, written the way the file holds it
    const char* group;   // "general", "appearance", "bar", "island", "dock", "spotlight", "files", "services"
    bool resettable;     // false for what the user built up (pins, tray choices) or secrets: restoring defaults leaves it
    int min = 0;         // Int only
    int max = 0;
    const char* choices = ""; // Choice only
};

const std::vector<SettingDef>& SettingSchema();
const SettingDef* FindSetting(std::string_view key); // null for a key that is not in the table

// The stored value when it is valid for its kind, else the default. An unknown key reads as empty / false / 0.
bool SettingBool(const Settings& settings, std::string_view key);
int SettingInt(const Settings& settings, std::string_view key); // clamped into the range
std::string SettingText(const Settings& settings, std::string_view key); // a Choice that is not one of its words reads as the default

// Whether `value` is acceptable for the key (known key, right kind, in range).
bool ValidSetting(std::string_view key, std::string_view value);

// Stores a value only when it is valid and different from what is there; true when something changed.
bool ChangeSetting(Settings& settings, std::string_view key, std::string_view value);

// Back to the defaults: removes the stored value of every resettable setting (of one group, or of all).
// Returns the keys that changed, so a caller can apply each one.
std::vector<std::string> ResetSettings(Settings& settings, std::string_view group = {});

} // namespace bruma::core
