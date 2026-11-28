#include "core/theme_mode.h"

namespace bruma::core {

ThemeMode ParseThemeMode(std::string_view text) {
    if (text == "light") return ThemeMode::Light;
    if (text == "dark") return ThemeMode::Dark;
    return ThemeMode::System;
}

const char* ThemeModeName(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::Light: return "light";
    case ThemeMode::Dark: return "dark";
    case ThemeMode::System: break;
    }
    return "system";
}

bool UseLightTheme(ThemeMode mode, bool systemIsLight) {
    switch (mode) {
    case ThemeMode::Light: return true;
    case ThemeMode::Dark: return false;
    case ThemeMode::System: break;
    }
    return systemIsLight;
}

} // namespace bruma::core
