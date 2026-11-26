#pragma once
#include <string>

namespace bruma::core {

// %LOCALAPPDATA% for the current user, empty on failure.
std::wstring LocalAppData();

// %APPDATA% (roaming) for the current user, empty on failure. Where preferences go.
std::wstring RoamingAppData();

std::wstring Join(const std::wstring& base, const wchar_t* leaf);

// Ensures the directory exists (recursively). Returns false on failure.
bool EnsureDirectory(const std::wstring& path);

} // namespace bruma::core
