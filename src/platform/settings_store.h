#pragma once
#include <string>

#include "core/settings.h"

namespace bruma::platform {

// The user's preferences, kept in %APPDATA%\Bruma\settings.ini (roaming: they are
// the user's, not the machine's). Reads once at start; every change that alters a
// value is written straight away, through a temporary file renamed over the real
// one so a crash mid-write leaves the old file intact. UI thread only.
class SettingsStore {
public:
    // Reads the file if there is one. A missing or unreadable file is not an error:
    // everything then reads as its default.
    void Load();

    std::string Get(const std::string& key, const std::string& fallback = {}) const {
        return values_.Get(key, fallback);
    }
    bool GetBool(const std::string& key, bool fallback) const {
        return values_.GetBool(key, fallback);
    }

    void Set(const std::string& key, const std::string& value);
    void SetBool(const std::string& key, bool value);
    void Remove(const std::string& key);

private:
    bool Save() const;

    core::Settings values_;
    std::wstring path_;
};

} // namespace bruma::platform
