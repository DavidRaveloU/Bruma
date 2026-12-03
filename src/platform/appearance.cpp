#include "platform/appearance.h"

#include <windows.h>

namespace bruma::platform {

namespace {

constexpr wchar_t kPersonalizeKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t kAppsValue[] = L"AppsUseLightTheme";
constexpr wchar_t kSystemValue[] = L"SystemUsesLightTheme";

bool WriteLight(const wchar_t* name, DWORD light) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, kPersonalizeKey, name, REG_DWORD, &light,
                           sizeof(light)) == ERROR_SUCCESS;
}

BOOL CALLBACK InvalidateIfOurs(HWND window, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(window)) InvalidateRect(window, nullptr, FALSE);
    return TRUE;
}

} // namespace

void InvalidateOwnWindows() { EnumWindows(InvalidateIfOurs, 0); }

bool AppsUseDarkTheme() {
    DWORD light = 1;
    DWORD size = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER, kPersonalizeKey, kAppsValue, RRF_RT_REG_DWORD, nullptr,
                     &light, &size) != ERROR_SUCCESS) {
        return false;
    }
    return light == 0;
}

bool SetDarkTheme(bool dark) {
    const DWORD light = dark ? 0 : 1;
    const bool apps = WriteLight(kAppsValue, light);
    const bool system = WriteLight(kSystemValue, light);
    if (!apps && !system) return false;

    // Apps reload their theme on this broadcast; a hung window must not stall us.
    DWORD_PTR result = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                        reinterpret_cast<LPARAM>(L"ImmersiveColorSet"), SMTO_ABORTIFHUNG, 100,
                        &result);
    return true;
}

bool AnimationsEnabled() {
    BOOL enabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    return enabled != FALSE;
}

} // namespace bruma::platform
