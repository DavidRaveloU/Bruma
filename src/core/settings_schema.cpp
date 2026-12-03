#include "core/settings_schema.h"

#include <algorithm>
#include <charconv>

namespace bruma::core {
namespace {

using K = SettingKind;

// One row per preference. A new option is a new row here, then a read through SettingBool/Int/Text.
const std::vector<SettingDef> kSchema = {
    // general
    {"language", K::Text, "system", "general", true},
    {"settings.win_i", K::Bool, "1", "general", true},
    {"updates.check", K::Bool, "1", "general", true},
    {"tour.done", K::Bool, "0", "general", true},                      // the first-run tour was finished or skipped
    {"startup.run", K::Bool, "0", "general", true},                    // a scheduled task starts Bruma at sign-in
    {"quiet", K::Bool, "0", "general", false}, // the Do Not Disturb switch is a state, not a preference
    // appearance
    {"appearance.theme", K::Choice, "system", "appearance", true, 0, 0, "system|light|dark"},
    {"appearance.accent", K::Choice, "default", "appearance", true, 0, 0, "default|blue|violet|green|orange|rose|windows"},
    {"appearance.surfaces", K::Choice, "solid", "appearance", true, 0, 0, "solid|soft|glass"},
    {"appearance.corners", K::Choice, "normal", "appearance", true, 0, 0, "sharp|normal|round"},
    // island and what it shows
    {"island.enabled", K::Bool, "1", "island", true},               // the whole island
    {"notice.seconds", K::Int, "3", "island", true, 1, 10},         // how long a notice stays
    {"mic.dot", K::Bool, "1", "island", true},
    {"lyrics", K::Bool, "1", "island", true},
    {"lyrics.bar", K::Bool, "1", "island", true},    // the line of lyrics in the collapsed island
    {"lyrics.button", K::Bool, "1", "island", true}, // the lyrics button on the expanded Media tab
    {"lyrics.offset", K::Int, "0", "island", true, -10000, 10000},
    {"weather", K::Bool, "1", "island", true},
    {"island.media", K::Bool, "1", "island", true}, // the pages of the expanded island
    {"island.weather", K::Bool, "1", "island", true},
    {"island.timers", K::Bool, "1", "island", true},
    {"island.clipboard", K::Bool, "1", "island", true},
    {"island.wallpaper", K::Bool, "1", "island", true},
    {"notice.clipboard", K::Bool, "1", "island", true}, // the collapsed island says "Copied"
    {"notice.drives", K::Bool, "1", "island", true},    // a drive or USB stick connected or removed
    {"notice.bluetooth", K::Bool, "1", "island", true}, // a Bluetooth device connected or lost
    {"weather.lat", K::Text, "", "island", true},
    {"weather.lon", K::Text, "", "island", true},
    {"wallpaper.dir", K::Text, "", "island", true},
    {"bar.enabled", K::Bool, "1", "bar", true},       // the bar itself; off hides it and gives its strip back
    {"bar.icons", K::Text, "network,volume,battery,settings", "bar", true}, // the right pill, in order
    {"bar.spacing", K::Choice, "normal", "bar", true, 0, 0, "compact|normal|wide"},
    {"bar.maximized_margin", K::Bool, "0", "bar", true}, // maximised windows keep the bar's side margins
    {"bar.app_name", K::Bool, "1", "bar", true},     // the name of the app in focus, in the left pill
    {"bar.desktop_dots", K::Bool, "1", "bar", true}, // the dots that show the virtual desktops
    // the tray choice is what the user picked on the bar
    {"cc.wifi", K::Bool, "1", "bar", true},
    {"cc.bluetooth", K::Bool, "1", "bar", true},
    {"cc.dark_mode", K::Bool, "1", "bar", true},
    {"cc.mic", K::Bool, "1", "bar", true},
    {"cc.quiet", K::Bool, "1", "bar", true},
    {"cc.brightness", K::Bool, "1", "bar", true},
    {"cc.volume", K::Bool, "1", "bar", true},
    {"tray.shown", K::Text, "", "bar", false},
    // dock
    {"dock.enabled", K::Bool, "1", "dock", true},
    {"dock.size", K::Int, "38", "dock", true, 32, 72},                 // icon size in DIPs
    {"dock.magnify_amount", K::Int, "150", "dock", true, 110, 180},    // how big the icon under the pointer gets, in percent
    {"dock.trash", K::Bool, "1", "dock", true},
    {"dock.uniform_icons", K::Bool, "0", "dock", true},                // every icon in the same rounded square
    {"dock.separator", K::Bool, "0", "dock", true},                    // a line between pinned apps and the others
    {"dock.lock_drag", K::Bool, "0", "dock", true},                    // pinned icons cannot be dragged to a new place
    {"dock.magnify", K::Bool, "1", "dock", true},      // icons grow under the pointer
    {"dock.running_apps", K::Bool, "1", "dock", true}, // apps that are open but not pinned
    {"dock.previews", K::Bool, "1", "dock", true},     // the window cards over a running app
    {"dock.pinned", K::Text, "", "dock", false}, // the pins are the user's own list
    // spotlight
    {"spotlight.enabled", K::Bool, "1", "spotlight", true},
    {"spotlight.hotkey", K::Text, "Alt+Space", "spotlight", true}, // a chord, used only while the Win key is off
    {"spotlight.win_key", K::Bool, "1", "spotlight", true},
    {"spotlight.calculator", K::Bool, "1", "spotlight", true}, // the answer to a sum typed in the box
    {"spotlight.web", K::Bool, "1", "spotlight", true},        // the "Search the web" row
    // files
    {"explorer.enabled", K::Bool, "1", "files", true}, // Bruma's file explorer: Win+E, folders other programs open, Open and Save dialogs
    {"explorer.view", K::Choice, "details", "files", true, 0, 0, "details|icons|large|xl|carousel"}, // what a new window or tab opens in
    {"explorer.dialog_scope", K::Choice, "all", "files", false, 0, 0, "listed|all"},
    {"explorer.restore_session", K::Bool, "0", "files", true}, // reopen the tabs the last window had; off starts fresh
    {"explorer.start_at", K::Choice, "home", "files", true, 0, 0, "home|thispc"}, // where a fresh start opens
    // services
    {"snip.folder", K::Text, "", "services", true}, // where screenshots are saved; empty is Pictures\Screenshots
    {"snip.clipboard", K::Bool, "1", "services", true}, // copy each screenshot to the clipboard
    {"snip.save", K::Bool, "1", "services", true},
    {"snip.thumbnail", K::Bool, "1", "services", true},
    {"snip.intercept", K::Bool, "1", "services", true},
    {"spotify.client_id", K::Text, "", "services", false}, // a credential: never wiped by a reset
    {"debug.battery", K::Text, "", "services", false},
};

bool ParseInt(std::string_view text, int& out) {
    if (text.empty()) return false;
    const char* first = text.data();
    const char* last = first + text.size();
    if (*first == '+') ++first;
    const auto result = std::from_chars(first, last, out);
    return result.ec == std::errc() && result.ptr == last;
}

bool InChoices(const SettingDef& def, std::string_view value) {
    std::string_view rest = def.choices;
    for (;;) {
        const std::size_t bar = rest.find('|');
        if (rest.substr(0, bar) == value) return true;
        if (bar == std::string_view::npos) return false;
        rest.remove_prefix(bar + 1);
    }
}

bool Valid(const SettingDef& def, std::string_view value) {
    switch (def.kind) {
    case K::Bool: return value == "0" || value == "1";
    case K::Int: {
        int n = 0;
        return ParseInt(value, n) && n >= def.min && n <= def.max;
    }
    case K::Choice: return InChoices(def, value);
    case K::Text: return value.find_first_of("\r\n") == std::string_view::npos;
    }
    return false;
}

} // namespace

const std::vector<SettingDef>& SettingSchema() { return kSchema; }

const SettingDef* FindSetting(std::string_view key) {
    for (const SettingDef& def : kSchema) {
        if (key == def.key) return &def;
    }
    return nullptr;
}

bool SettingBool(const Settings& settings, std::string_view key) {
    const SettingDef* def = FindSetting(key);
    if (!def) return false;
    return settings.GetBool(std::string(key), std::string_view(def->def) == "1");
}

int SettingInt(const Settings& settings, std::string_view key) {
    const SettingDef* def = FindSetting(key);
    if (!def) return 0;
    int fallback = 0;
    ParseInt(def->def, fallback);
    int n = fallback;
    if (!ParseInt(settings.Get(std::string(key), def->def), n)) n = fallback;
    return std::clamp(n, def->min, def->max);
}

std::string SettingText(const Settings& settings, std::string_view key) {
    const SettingDef* def = FindSetting(key);
    if (!def) return {};
    std::string value = settings.Get(std::string(key), def->def);
    if (def->kind == K::Choice && !InChoices(*def, value)) return def->def;
    return value;
}

bool ValidSetting(std::string_view key, std::string_view value) {
    const SettingDef* def = FindSetting(key);
    return def && Valid(*def, value);
}

bool ChangeSetting(Settings& settings, std::string_view key, std::string_view value) {
    if (!ValidSetting(key, value)) return false;
    return settings.Set(std::string(key), std::string(value));
}

std::vector<std::string> ResetSettings(Settings& settings, std::string_view group) {
    std::vector<std::string> changed;
    for (const SettingDef& def : kSchema) {
        if (!def.resettable || (!group.empty() && group != def.group)) continue;
        if (settings.Remove(def.key)) changed.push_back(def.key);
    }
    return changed;
}

} // namespace bruma::core
