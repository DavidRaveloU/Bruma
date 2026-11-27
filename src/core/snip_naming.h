#pragma once
#include <functional>
#include <string>

namespace bruma::core {

// "Screenshot 2026-11-27 143205.png": local time, sortable, no characters Windows rejects.
std::wstring SnipFileName(int year, int month, int day, int hour, int minute, int second);

// `name` itself, or "Screenshot 2026-11-27 143205 (2).png" and on, the first one `exists` says
// is free, so two shots in the same second never overwrite each other.
std::wstring UniqueSnipName(const std::wstring& name, const std::function<bool(const std::wstring&)>& exists);

} // namespace bruma::core
