#pragma once
#include <string_view>

namespace bruma::core {

// The user's choice of look. "System" follows Windows' own app theme.
enum class ThemeMode { System, Light, Dark };

// "system" / "light" / "dark"; anything else is System.
ThemeMode ParseThemeMode(std::string_view text);
const char* ThemeModeName(ThemeMode mode);

// Whether the light palette is the one to use, given what Windows is set to.
bool UseLightTheme(ThemeMode mode, bool systemIsLight);

} // namespace bruma::core
