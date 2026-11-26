#include "platform/timers.h"

#include <windows.h>

#include "core/log.h"
#include "core/paths.h"

namespace bruma::platform {

namespace {

// Timers are a few lines; a file past this is not ours.
constexpr DWORD kMaxBytes = 1 << 20;
// How often a ringing timer sounds again until it is dismissed.
constexpr long long kBeepEveryMs = 2000;

std::wstring DirectoryOf(const std::wstring& file) {
    const size_t slash = file.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : file.substr(0, slash);
}

} // namespace

long long TimerService::NowMs() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER ticks;
    ticks.LowPart = ft.dwLowDateTime;
    ticks.HighPart = ft.dwHighDateTime;
    return static_cast<long long>(ticks.QuadPart / 10000ULL); // 100 ns units to ms
}

void TimerService::Start() {
    path_ = core::Join(core::Join(core::LocalAppData(), L"Bruma"), L"timers.txt");
    if (path_.empty()) return;

    const HANDLE file = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return; // first run: nothing saved yet

    std::string bytes;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= kMaxBytes) {
        bytes.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        if (!ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr)) read = 0;
        bytes.resize(read);
    }
    CloseHandle(file);

    const int chars = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()),
                                          nullptr, 0);
    std::wstring text(static_cast<size_t>(chars > 0 ? chars : 0), L'\0');
    if (chars > 0) {
        MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(),
                            chars);
    }
    const size_t kept = set_.Load(text, NowMs());
    savedRevision_ = set_.Revision();
    core::Log(L"timers: loaded %zu from %ls", kept, path_.c_str());
}

bool TimerService::Save() const {
    if (path_.empty()) return false;
    if (!core::EnsureDirectory(DirectoryOf(path_))) return false;

    const std::wstring text = set_.Serialize();
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                          nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(bytes > 0 ? bytes : 0), '\0');
    if (bytes > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(),
                            bytes, nullptr, nullptr);
    }

    // Beside the real file and renamed over it, so a crash mid-write keeps the old one.
    const std::wstring temp = path_ + L".tmp";
    const HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool wrote = WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written,
                                 nullptr) != FALSE &&
                       written == utf8.size();
    CloseHandle(file);
    if (!wrote || !MoveFileExW(temp.c_str(), path_.c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        core::Log(L"timers: save failed (%lu)", GetLastError());
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

bool TimerService::Poll() {
    const long long now = NowMs();
    const bool fired = !set_.Tick(now).empty();

    if (set_.Revision() != savedRevision_ && Save()) savedRevision_ = set_.Revision();

    if (!set_.AnyRinging()) {
        nextBeepMs_ = 0;
    } else if (now >= nextBeepMs_) {
        MessageBeep(MB_ICONEXCLAMATION);
        nextBeepMs_ = now + kBeepEveryMs;
    }
    return fired;
}

} // namespace bruma::platform
