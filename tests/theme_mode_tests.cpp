#include "check.h"
#include "core/theme_mode.h"

void RunThemeModeTests() {
    using namespace bruma::core;
    CHECK(ParseThemeMode("light") == ThemeMode::Light);
    CHECK(ParseThemeMode("dark") == ThemeMode::Dark);
    CHECK(ParseThemeMode("system") == ThemeMode::System);
    CHECK(ParseThemeMode("") == ThemeMode::System);
    CHECK(ParseThemeMode("Dark") == ThemeMode::System); // the file holds the lower-case word; anything else is the default
    for (ThemeMode m : {ThemeMode::System, ThemeMode::Light, ThemeMode::Dark}) CHECK(ParseThemeMode(ThemeModeName(m)) == m);
    // A chosen look wins over Windows; "system" follows it.
    CHECK(UseLightTheme(ThemeMode::Light, false));
    CHECK(!UseLightTheme(ThemeMode::Dark, true));
    CHECK(UseLightTheme(ThemeMode::System, true));
    CHECK(!UseLightTheme(ThemeMode::System, false));
}
