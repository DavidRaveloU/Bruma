#include "core/log.h"

#include <cstdarg>
#include <cstdio>
#include <windows.h>

#include "core/paths.h"

namespace bruma::core {

namespace {

std::wstring BuildLogPath() {
    const std::wstring base = LocalAppData();
    if (base.empty()) return {};

    const std::wstring dir = Join(Join(base, L"Bruma"), L"logs");
    if (!EnsureDirectory(dir)) return {};
    return Join(dir, L"bruma.log");
}

const std::wstring& ResolveLogPath() {
    static const std::wstring path = BuildLogPath();
    return path;
}

} // namespace

const wchar_t* LogPath() {
    const std::wstring& path = ResolveLogPath();
    return path.empty() ? L"" : path.c_str();
}

void Log(const wchar_t* fmt, ...) {
    const std::wstring& path = ResolveLogPath();
    if (path.empty() || !fmt) return;

    wchar_t line[512]{};
    va_list args;
    va_start(args, fmt);
    vswprintf_s(line, fmt, args);
    va_end(args);

    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"a, ccs=UTF-8") != 0 || !file) return;
    fwprintf(file, L"%s\n", line);
    fclose(file);
}

} // namespace bruma::core
