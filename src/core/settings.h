#pragma once
#include <map>
#include <string>

namespace bruma::core {

// The user's preferences as flat key=value pairs. Pure data: no file, no Windows.
// The on-disk form is one `key=value` per line, UTF-8, keys sorted so the file only
// changes when a value does. Blank lines and lines starting with # or ; are ignored,
// as is any line without a key, so a hand-edited or half-written file never
// poisons the rest.
class Settings {
public:
    static Settings Parse(const std::string& text);
    std::string Serialize() const;

    std::string Get(const std::string& key, const std::string& fallback = {}) const;

    // "1" and "true" read as true, "0" and "false" as false; anything else, and a
    // missing key, as `fallback`.
    bool GetBool(const std::string& key, bool fallback) const;

    // Return true when the stored value changed, so a caller saves only then. A key
    // must be non-empty and free of '=' and line breaks; a value's line breaks become
    // spaces. A rejected key changes nothing and returns false.
    bool Set(const std::string& key, const std::string& value);
    bool SetBool(const std::string& key, bool value);
    bool Remove(const std::string& key);

    bool operator==(const Settings& other) const { return values_ == other.values_; }

private:
    std::map<std::string, std::string> values_;
};

} // namespace bruma::core
