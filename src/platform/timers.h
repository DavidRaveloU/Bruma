#pragma once
#include <string>

#include "core/timers.h"

namespace bruma::platform {

// The island's timers, kept alive: the clock they count against, the file they
// survive a restart in (%LOCALAPPDATA%\Bruma\timers.txt, written through a temporary
// file renamed over the real one) and the sound a ringing timer makes until it is
// dismissed. UI thread only.
class TimerService {
public:
    // Wall-clock milliseconds, the time base every call below uses.
    static long long NowMs();

    // Reads the saved timers. A missing or unreadable file is not an error.
    void Start();

    // Call often (the bar's tick). Fires timers whose time is up, saves when the set
    // changed and repeats the alarm sound while one rings. Returns true when a timer
    // started ringing in this call, so the island can come to the front.
    bool Poll();

    core::TimerSet& Set() { return set_; }
    const core::TimerSet& Set() const { return set_; }

private:
    bool Save() const;

    core::TimerSet set_;
    std::wstring path_;
    unsigned savedRevision_ = 0;
    long long nextBeepMs_ = 0;
};

} // namespace bruma::platform
