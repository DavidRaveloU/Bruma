#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace bruma::core {

using TimerId = unsigned;

// One countdown. Times are wall-clock milliseconds (the Windows epoch does not
// matter, only that it is the same one across calls), so a timer keeps counting
// through sleep and through a restart of Bruma.
struct Timer {
    TimerId id = 0;
    std::wstring label;
    long long totalMs = 0; // what the ring measures the remaining time against
    long long endMs = 0;   // when it fires, while running
    long long leftMs = 0;  // what remains, while paused
    bool paused = false;
    bool ringing = false;  // fired and not yet dismissed
};

// The island's timer widget: several countdowns at once, each with an optional label.
// A timer is running, paused or ringing; a ringing one stays until it is dismissed or
// snoozed. Pure logic: the caller passes the time in, so everything is testable.
class TimerSet {
public:
    static constexpr size_t kMaxTimers = 8;
    static constexpr long long kMaxMs = 100LL * 3600 * 1000 - 1000; // 99:59:59
    static constexpr size_t kMaxLabel = 40;

    // Starts a timer. Returns its id, or 0 when `durationMs` is not in (0, kMaxMs]
    // or there are already kMaxTimers. A label is trimmed and cut to kMaxLabel.
    TimerId Add(const std::wstring& label, long long durationMs, long long nowMs);

    bool Pause(TimerId id, long long nowMs);
    bool Resume(TimerId id, long long nowMs);
    // Removes a timer, ringing or not.
    bool Remove(TimerId id);
    // Adds (or, negative, takes away) time on a running or paused timer. A timer
    // never drops below one second by this: it is stopped with Remove instead.
    bool AddTime(TimerId id, long long deltaMs, long long nowMs);
    // A ringing timer starts over with `ms` instead of being removed.
    bool Snooze(TimerId id, long long ms, long long nowMs);

    // Moves running timers whose time is up to ringing and returns their ids.
    std::vector<TimerId> Tick(long long nowMs);

    long long Remaining(const Timer& timer, long long nowMs) const;
    // The share of the timer still to go, 0..1.
    float Fraction(const Timer& timer, long long nowMs) const;

    const std::vector<Timer>& Items() const { return items_; }
    const Timer* Find(TimerId id) const;
    bool AnyRinging() const;
    // The timer the collapsed island shows: a ringing one first, then the running one
    // that ends soonest, then a paused one. Null with no timers.
    const Timer* Foremost(long long nowMs) const;

    // Changes whenever the list or a timer's state does (not with the passing time),
    // so a view knows when to repaint beyond the clock.
    unsigned Revision() const { return revision_; }

    // Text form for disk: one timer per line. Load replaces the contents; a running
    // timer whose time passed while Bruma was away comes back ringing. Lines it cannot
    // read are skipped. Returns how many timers it kept.
    std::wstring Serialize() const;
    size_t Load(const std::wstring& text, long long nowMs);

private:
    Timer* FindMutable(TimerId id);

    std::vector<Timer> items_;
    TimerId nextId_ = 1;
    unsigned revision_ = 0;
};

// The remaining time as shown: whole seconds rounded up, so the display reads 0:01
// until the very moment it fires. "m:ss", or "h:mm:ss" from an hour.
std::wstring FormatRemaining(long long remainingMs);

// Entry like a microwave: digits typed from the right fill seconds, then minutes, then
// hours ("90" is 1:30, "10000" is 1:00:00). At most six digits count. Non-digits are
// ignored. Returns milliseconds, clamped to TimerSet::kMaxMs.
long long DurationFromDigits(const std::wstring& digits);

} // namespace bruma::core
