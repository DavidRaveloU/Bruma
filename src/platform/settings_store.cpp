#include "platform/settings_store.h"

#include <windows.h>

#include "core/log.h"
#include "core/paths.h"

namespace bruma::platform {

namespace {

// Preferences are a few lines; a file past this is not ours, and reading it whole
// would only stall the start.
constexpr DWORD kMaxBytes = 1 << 20;

std::wstring DirectoryOf(const std::wstring& file) {
    const size_t slash = file.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : file.substr(0, slash);
}

} // namespace

void SettingsStore::Load() {
    path_ = core::Join(core::Join(core::RoamingAppData(), L"Bruma"), L"settings.ini");
    if (path_.empty()) return;

    const HANDLE file = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return; // first run: nothing saved yet

    std::string text;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= kMaxBytes) {
        text.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        if (!ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr)) read = 0;
        text.resize(read);
    }
    CloseHandle(file);

    values_ = core::Settings::Parse(text);
    core::Log(L"settings: loaded from %ls", path_.c_str());
}

bool SettingsStore::Save() const {
    if (path_.empty()) return false;
    if (!core::EnsureDirectory(DirectoryOf(path_))) {
        core::Log(L"settings: cannot create the settings folder");
        return false;
    }

    // Written beside the real file and renamed over it: the rename is atomic, so a
    // crash or a full disk mid-write leaves the previous file whole.
    const std::wstring temp = path_ + L".tmp";
    const HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        core::Log(L"settings: cannot write %ls (%lu)", temp.c_str(), GetLastError());
        return false;
    }
    const std::string text = values_.Serialize();
    DWORD written = 0;
    const bool wrote = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written,
                                 nullptr) != FALSE &&
                       written == text.size();
    CloseHandle(file);

    if (!wrote || !MoveFileExW(temp.c_str(), path_.c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        core::Log(L"settings: save failed (%lu)", GetLastError());
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

void SettingsStore::Notify(const std::string& key) const {
    for (const Listener& listener : listeners_) listener(key);
}

void SettingsStore::Set(const std::string& key, const std::string& value) {
    if (values_.Set(key, value)) {
        Save();
        Notify(key);
    }
}

void SettingsStore::SetBool(const std::string& key, bool value) {
    if (values_.SetBool(key, value)) {
        Save();
        Notify(key);
    }
}

void SettingsStore::Remove(const std::string& key) {
    if (values_.Remove(key)) {
        Save();
        Notify(key);
    }
}

bool SettingsStore::Change(const std::string& key, const std::string& value) {
    if (!core::ValidSetting(key, value)) return false;
    if (values_.Set(key, value)) {
        Save();
        Notify(key);
    }
    return true;
}

void SettingsStore::Reset(const std::string& group) {
    const std::vector<std::string> changed = core::ResetSettings(values_, group);
    if (changed.empty()) return;
    Save();
    for (const std::string& key : changed) Notify(key);
}

} // namespace bruma::platform
