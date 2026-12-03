#include <set>
#include <string>

#include "check.h"
#include "core/settings.h"
#include "core/settings_schema.h"

void RunSettingsSchemaTests() {
    using namespace bruma::core;

    // The table itself: unique keys, every default valid for its own kind, every group one the window knows.
    std::set<std::string> keys;
    const std::set<std::string> groups = {"general", "appearance", "bar", "island", "dock", "spotlight", "files", "services"};
    bool defaultsValid = true, groupsKnown = true;
    for (const SettingDef& def : SettingSchema()) {
        CHECK(keys.insert(def.key).second); // no key twice
        defaultsValid = defaultsValid && ValidSetting(def.key, def.def);
        groupsKnown = groupsKnown && groups.count(def.group) != 0;
    }
    CHECK(defaultsValid);
    CHECK(groupsKnown);
    CHECK(FindSetting("mic.dot") != nullptr && FindSetting("no.such.key") == nullptr);

    // Reads: the default when nothing is stored, the stored value when it is valid, the default when it is not.
    Settings s;
    CHECK(SettingBool(s, "mic.dot") == true);
    CHECK(SettingBool(s, "quiet") == false);
    CHECK(SettingInt(s, "lyrics.offset") == 0);
    CHECK(SettingText(s, "language") == "system");
    CHECK(SettingText(s, "appearance.theme") == "system");
    s.Set("mic.dot", "0");
    CHECK(SettingBool(s, "mic.dot") == false);
    s.Set("mic.dot", "banana");
    CHECK(SettingBool(s, "mic.dot") == true);            // a hand-edited value that is not a bool: the default
    s.Set("lyrics.offset", "250");
    CHECK(SettingInt(s, "lyrics.offset") == 250);
    s.Set("lyrics.offset", "99999");
    CHECK(SettingInt(s, "lyrics.offset") == 10000);       // out of range: clamped
    s.Set("lyrics.offset", "-99999");
    CHECK(SettingInt(s, "lyrics.offset") == -10000);
    s.Set("lyrics.offset", "12x");
    CHECK(SettingInt(s, "lyrics.offset") == 0);           // not a number: the default
    s.Set("appearance.theme", "sepia");
    CHECK(SettingText(s, "appearance.theme") == "system"); // not one of its choices: the default
    s.Set("appearance.theme", "dark");
    CHECK(SettingText(s, "appearance.theme") == "dark");
    CHECK(!SettingBool(s, "no.such.key") && SettingInt(s, "no.such.key") == 0 && SettingText(s, "no.such.key").empty());

    // Writes are checked against the kind.
    Settings w;
    CHECK(ChangeSetting(w, "dock.enabled", "0"));
    CHECK(!ChangeSetting(w, "dock.enabled", "0"));        // already that: nothing changed
    CHECK(!ChangeSetting(w, "dock.enabled", "yes"));
    CHECK(!ChangeSetting(w, "nope", "1"));
    CHECK(!ChangeSetting(w, "lyrics.offset", "20000"));
    CHECK(ChangeSetting(w, "lyrics.offset", "+40"));
    CHECK(SettingInt(w, "lyrics.offset") == 40);
    CHECK(!ChangeSetting(w, "language", "a\nb"));          // one line only
    CHECK(ChangeSetting(w, "language", "es"));
    CHECK(!ValidSetting("appearance.theme", "") && ValidSetting("appearance.theme", "light"));

    // Restoring defaults removes what the user set, but not what they built up or secrets.
    Settings r;
    r.Set("dock.enabled", "0");
    r.Set("lyrics.offset", "300");
    r.Set("appearance.theme", "dark");
    r.Set("dock.pinned", "C:\\a.exe");
    r.Set("spotify.client_id", "abc");
    r.Set("tray.shown", "x");
    r.Set("quiet", "1");
    r.Set("not.in.the.schema", "keep");
    r.Set("explorer.dialog_scope", "listed"); // mirrors the registry, which Restore does not touch
    const std::vector<std::string> changed = ResetSettings(r, "dock");
    CHECK(changed == std::vector<std::string>{"dock.enabled"}); // one group: only its resettable keys
    CHECK(SettingBool(r, "dock.enabled") && r.Get("dock.pinned") == "C:\\a.exe" && r.Get("lyrics.offset") == "300");
    const std::vector<std::string> all = ResetSettings(r);
    CHECK(all.size() == 2);                                // lyrics.offset and appearance.theme were left
    CHECK(SettingInt(r, "lyrics.offset") == 0 && SettingText(r, "appearance.theme") == "system");
    CHECK(r.Get("dock.pinned") == "C:\\a.exe");            // the pins stay
    CHECK(r.Get("spotify.client_id") == "abc");            // the credential stays
    CHECK(r.Get("tray.shown") == "x" && r.Get("quiet") == "1");
    CHECK(r.Get("explorer.dialog_scope") == "listed");
    CHECK(r.Get("not.in.the.schema") == "keep");           // a key we do not know is not ours to remove
    CHECK(ResetSettings(r).empty());                       // already at the defaults: nothing to report
    CHECK(ResetSettings(r, "no.such.group").empty());
}
