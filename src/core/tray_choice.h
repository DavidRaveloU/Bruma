#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// Which tray icons the user put on the bar, by their stable name (see
// TrayStableName). Every icon stays off the bar until the user shows it, so the
// bar only carries what someone chose; the tray panel lists them all.
//
// Kept in the settings file as one line, names joined by '|'.
class TrayChoices {
public:
    static TrayChoices Parse(const std::string& line);
    std::string Serialize() const;

    bool Shown(const std::string& name) const;
    // Showing an icon twice, or hiding one that was never shown, changes nothing.
    // Returns whether the set changed.
    bool SetShown(const std::string& name, bool shown);

    size_t Count() const { return names_.size(); }

private:
    static std::string Clean(const std::string& name);
    int IndexOf(const std::string& name) const;

    std::vector<std::string> names_;
};

} // namespace bruma::core
