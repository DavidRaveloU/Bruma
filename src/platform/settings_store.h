#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/settings.h"
#include "core/settings_schema.h"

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

    // Typed reads through the schema (core/settings_schema.h): the default is the table's, never the caller's.
    bool Bool(const std::string& key) const { return core::SettingBool(values_, key); }
    int Int(const std::string& key) const { return core::SettingInt(values_, key); }
    std::string Text(const std::string& key) const { return core::SettingText(values_, key); }

    // A schema-checked write: false when the key is unknown or the value does not fit it. Saves, then tells
    // every listener which key changed.
    bool Change(const std::string& key, const std::string& value);
    bool ChangeBool(const std::string& key, bool value) { return Change(key, value ? "1" : "0"); }
    // Back to the defaults, for one group or for all; listeners hear about each key that changed.
    void Reset(const std::string& group = {});

    // Called on the UI thread after a value changed through Change or Reset (and Set/SetBool/Remove).
    using Listener = std::function<void(const std::string& key)>;
    void Subscribe(Listener listener) { listeners_.push_back(std::move(listener)); }

    void Set(const std::string& key, const std::string& value);
    void SetBool(const std::string& key, bool value);
    void Remove(const std::string& key);

private:
    bool Save() const;

    void Notify(const std::string& key) const;

    core::Settings values_;
    std::wstring path_;
    std::vector<Listener> listeners_;
};

} // namespace bruma::platform
