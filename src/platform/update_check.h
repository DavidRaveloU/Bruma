#pragma once
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "core/release_info.h"

namespace bruma::platform {

// What the last check found.
struct UpdateStatus {
    bool checked = false;   // a check finished (found or not)
    bool available = false; // a newer final release exists
    bool checking = false;  // a request is out right now
    bool failed = false;    // the last try got no usable answer (no network, rate limit)
    long long checkedAt = 0; // when the last answer came (seconds since 1970); 0 before the first
    unsigned revision = 0;  // goes up each time anything above changes, so a window knows to redraw
    core::ReleaseInfo release;
};

// Looks for a newer Bruma on GitHub ("releases/latest"): 90 seconds after start, then every 6
// hours while the automatic check is on, and whenever CheckNow asks, on a thread of its own so a
// dead network never stalls the shell. Does nothing else; the download and the install belong to
// BrumaSetup.
class UpdateChecker {
public:
    ~UpdateChecker() { Stop(); }

    void Start();
    void Stop();

    // The setting "Check for updates automatically". Off, only CheckNow looks. Safe from any thread.
    void SetAutomatic(bool on);

    // Asks for a check now (the first one still waits for the shell to settle otherwise).
    void CheckNow();

    UpdateStatus Status() const;

private:
    void Run();
    bool Fetch(UpdateStatus& out);

    mutable std::mutex lock_;
    std::condition_variable wake_;
    std::thread thread_;
    bool stop_ = false;
    bool now_ = false;
    bool automatic_ = true;
    UpdateStatus status_;
};

// Starts "<folder of Bruma.exe>\BrumaSetup.exe --update". False when the installer is not beside
// the running exe (a build tree, a portable copy), so the caller can say so.
bool LaunchUpdater();

} // namespace bruma::platform
