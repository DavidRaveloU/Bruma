#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bruma::core {

// An opaque handle (a window or an icon). The registry only stores and compares
// them; whoever made them owns what they point to.
using TrayHandle = std::uintptr_t;

// What names a tray icon: the app's window and its own id for the icon, or a GUID
// when the app gave one (a GUID survives the app's window being recreated).
struct TrayId {
    TrayHandle window = 0;
    unsigned id = 0;
    std::array<unsigned char, 16> guid{};

    bool HasGuid() const;
    // Two GUIDs decide when both icons have one; otherwise window and id do.
    bool Matches(const TrayId& other) const;
};

struct TrayIcon {
    TrayId id;
    unsigned callback = 0; // the message the app wants clicks as
    unsigned version = 0;  // NOTIFYICON_VERSION the app asked for
    TrayHandle icon = 0;
    std::wstring tip;
    bool hidden = false; // the app asked not to be shown (NIS_HIDDEN)
};

enum class TrayMessage { Add, Modify, Delete, SetVersion };

// What a Shell_NotifyIcon call carries. Each `has` flag says the matching field is
// being set, like the NIF_* flags it comes from.
struct TrayUpdate {
    TrayId id;
    bool hasCallback = false;
    bool hasIcon = false;
    bool hasTip = false;
    bool hasHidden = false;
    unsigned callback = 0;
    TrayHandle icon = 0;
    std::wstring tip;
    bool hidden = false;
    unsigned version = 0;
};

// The icons apps have put in the tray, in the order they arrived. Pure state: it
// follows the Shell_NotifyIcon protocol and leaves windows and bitmaps to the caller.
class TrayRegistry {
public:
    struct Result {
        bool ok = false;      // the message made sense (an unknown icon cannot be modified)
        bool changed = false; // something the bar shows is different now
        // Icon handles this call stopped using; the caller destroys them.
        std::vector<TrayHandle> release;
    };

    Result Notify(TrayMessage message, const TrayUpdate& update);

    // Drops the icons whose window is gone: an app that crashed never says
    // NIM_DELETE. Returns their icon handles for the caller to destroy.
    std::vector<TrayHandle> Prune(const std::function<bool(TrayHandle window)>& alive);

    const std::vector<TrayIcon>& Icons() const { return icons_; }
    const TrayIcon* Find(const TrayId& id) const;

private:
    int IndexOf(const TrayId& id) const;

    std::vector<TrayIcon> icons_;
};

// The name that stays the same for an icon between runs, so a choice made about it
// can be remembered: the tooltip up to its first line break or colon (which cuts
// "Volume: 40%" down to "Volume"), or the program's name when it has no tooltip.
std::wstring TrayStableName(const std::wstring& tip, const std::wstring& program);

} // namespace bruma::core
