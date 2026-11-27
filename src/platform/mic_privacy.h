#pragma once
#include <string>

namespace bruma::platform {

// Whether some app is using the microphone right now, read from Windows' own record of
// it (CapabilityAccessManager\ConsentStore\microphone, in the user's hive and the
// machine's). Windows writes a stop time when an app lets go of the device; when the
// power is cut or the app is killed it never does, and the entry says "in use" for ever.
// So an entry counts only when it started in this logon session (core::CapabilityInUse)
// and, for a desktop app, when that program is still running. Nothing is sent anywhere.
class MicPrivacy {
public:
    // Reads the registry. Returns true when the answer changed. Cheap enough for a
    // timer of a second or so; the process list is only walked for an entry that already
    // looks in use.
    bool Poll();

    bool InUse() const { return inUse_; }
    // The app using it ("obs64", "MSTeams"), empty when none.
    const std::wstring& App() const { return app_; }

private:
    unsigned long long since_ = 0;
    bool sinceKnown_ = false;
    bool inUse_ = false;
    std::wstring app_;
};

} // namespace bruma::platform
