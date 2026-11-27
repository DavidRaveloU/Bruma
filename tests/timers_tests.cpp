#include "check.h"

#include <string>

#include "core/timers.h"

using bruma::core::TimeEntry;
using bruma::core::FormatRemaining;
using bruma::core::Timer;
using bruma::core::TimerSet;

namespace {
constexpr long long kSecond = 1000;
constexpr long long kMinute = 60 * kSecond;
constexpr long long kT0 = 1'000'000'000'000LL; // an arbitrary "now"
} // namespace

void RunTimersTests() {
    // Add: bounds, count, label cleaning.
    {
        TimerSet set;
        CHECK(set.Add(L"", 0, kT0) == 0);
        CHECK(set.Add(L"", -5, kT0) == 0);
        CHECK(set.Add(L"", TimerSet::kMaxMs + 1, kT0) == 0);
        CHECK(set.Items().empty());

        const auto id = set.Add(L"  pasta | now\n ", 5 * kMinute, kT0);
        CHECK(id != 0);
        CHECK(set.Find(id) != nullptr);
        CHECK(set.Find(id)->label == L"pasta   now");
        CHECK(set.Remaining(*set.Find(id), kT0) == 5 * kMinute);
        CHECK(set.Remaining(*set.Find(id), kT0 + 2 * kMinute) == 3 * kMinute);
        CHECK(set.Add(std::wstring(100, L'x'), kMinute, kT0) != 0);
        CHECK(set.Items().back().label.size() == TimerSet::kMaxLabel);

        for (size_t i = set.Items().size(); i < TimerSet::kMaxTimers; ++i) {
            CHECK(set.Add(L"", kMinute, kT0) != 0);
        }
        CHECK(set.Add(L"", kMinute, kT0) == 0); // full
        CHECK(set.Items().size() == TimerSet::kMaxTimers);
    }

    // Ids are never reused.
    {
        TimerSet set;
        const auto a = set.Add(L"", kMinute, kT0);
        CHECK(set.Remove(a));
        const auto b = set.Add(L"", kMinute, kT0);
        CHECK(b != a);
        CHECK(!set.Remove(a));
    }

    // Pause keeps the remaining time; resume counts from the moment of resuming.
    {
        TimerSet set;
        const auto id = set.Add(L"", 10 * kMinute, kT0);
        CHECK(set.Pause(id, kT0 + 4 * kMinute));
        CHECK(!set.Pause(id, kT0 + 4 * kMinute)); // already paused
        CHECK(set.Remaining(*set.Find(id), kT0 + 99 * kMinute) == 6 * kMinute);
        CHECK(set.Tick(kT0 + 99 * kMinute).empty()); // a paused timer never fires
        CHECK(set.Resume(id, kT0 + 50 * kMinute));
        CHECK(!set.Resume(id, kT0 + 50 * kMinute));
        CHECK(set.Remaining(*set.Find(id), kT0 + 52 * kMinute) == 4 * kMinute);
    }

    // Tick: fires once, at the deadline, and rings until it is dismissed.
    {
        TimerSet set;
        const auto id = set.Add(L"", kMinute, kT0);
        CHECK(set.Tick(kT0 + kMinute - 1).empty());
        CHECK(!set.AnyRinging());
        const auto fired = set.Tick(kT0 + kMinute);
        CHECK(fired.size() == 1 && fired[0] == id);
        CHECK(set.AnyRinging());
        CHECK(set.Tick(kT0 + 5 * kMinute).empty()); // not announced twice
        CHECK(set.Remaining(*set.Find(id), kT0 + 5 * kMinute) == 0);
        CHECK(set.Fraction(*set.Find(id), kT0 + 5 * kMinute) == 0.0f);
        CHECK(!set.Pause(id, kT0 + 5 * kMinute));  // a ringing timer is not paused
        CHECK(!set.AddTime(id, kMinute, kT0 + 5 * kMinute));
        CHECK(set.Remove(id));
        CHECK(!set.AnyRinging());
    }

    // Snooze restarts a ringing timer with the new length; only a ringing one.
    {
        TimerSet set;
        const auto id = set.Add(L"tea", kMinute, kT0);
        CHECK(!set.Snooze(id, 5 * kMinute, kT0)); // not ringing yet
        set.Tick(kT0 + kMinute);
        CHECK(!set.Snooze(id, 0, kT0 + kMinute));
        CHECK(set.Snooze(id, 5 * kMinute, kT0 + 2 * kMinute));
        const Timer* timer = set.Find(id);
        CHECK(timer && !timer->ringing && !timer->paused);
        CHECK(timer->label == L"tea");
        CHECK(set.Remaining(*timer, kT0 + 2 * kMinute) == 5 * kMinute);
        CHECK(set.Fraction(*timer, kT0 + 2 * kMinute) == 1.0f);
        CHECK(set.Tick(kT0 + 6 * kMinute).empty());
        CHECK(set.Tick(kT0 + 7 * kMinute).size() == 1); // rings again
    }

    // AddTime: running and paused, the one-second floor, the ceiling, the ring.
    {
        TimerSet set;
        const auto id = set.Add(L"", 2 * kMinute, kT0);
        CHECK(set.AddTime(id, kMinute, kT0 + kMinute)); // 1:00 left -> 2:00
        CHECK(set.Remaining(*set.Find(id), kT0 + kMinute) == 2 * kMinute);
        CHECK(set.Fraction(*set.Find(id), kT0 + kMinute) == 1.0f);

        CHECK(set.AddTime(id, 2 * kMinute, kT0 + kMinute)); // 4:00 left, ring stays a circle
        CHECK(set.Fraction(*set.Find(id), kT0 + kMinute) == 1.0f);
        CHECK(set.Find(id)->totalMs == 4 * kMinute);

        CHECK(!set.AddTime(id, -4 * kMinute, kT0 + kMinute));            // would reach 0
        CHECK(!set.AddTime(id, -(4 * kMinute - 500), kT0 + kMinute));    // under a second
        CHECK(set.AddTime(id, -(4 * kMinute - kSecond), kT0 + kMinute)); // exactly a second
        CHECK(set.Remaining(*set.Find(id), kT0 + kMinute) == kSecond);

        CHECK(set.Pause(id, kT0 + kMinute));
        CHECK(set.AddTime(id, kMinute, kT0 + 9 * kMinute)); // paused: touches what is left
        CHECK(set.Remaining(*set.Find(id), kT0 + 9 * kMinute) == kMinute + kSecond);
        CHECK(!set.AddTime(id, TimerSet::kMaxMs, kT0));
        CHECK(!set.AddTime(9999, kMinute, kT0)); // no such timer
    }

    // Foremost: ringing, then the soonest running one, then a paused one.
    {
        TimerSet set;
        CHECK(set.Foremost(kT0) == nullptr);
        const auto slow = set.Add(L"slow", 10 * kMinute, kT0);
        const auto fast = set.Add(L"fast", 2 * kMinute, kT0);
        const auto held = set.Add(L"held", kMinute, kT0);
        set.Pause(held, kT0);
        CHECK(set.Foremost(kT0)->id == fast);
        set.Pause(fast, kT0);
        CHECK(set.Foremost(kT0)->id == slow);
        set.Pause(slow, kT0);
        CHECK(set.Foremost(kT0)->id == slow); // only paused ones left: the first
        set.Resume(fast, kT0);
        set.Tick(kT0 + 3 * kMinute);
        CHECK(set.Foremost(kT0 + 3 * kMinute)->id == fast); // ringing wins
    }

    // Revision moves with changes, not with time.
    {
        TimerSet set;
        const unsigned start = set.Revision();
        const auto id = set.Add(L"", kMinute, kT0);
        CHECK(set.Revision() != start);
        const unsigned afterAdd = set.Revision();
        set.Tick(kT0 + 1);
        CHECK(set.Revision() == afterAdd);
        set.Pause(id, kT0 + 1);
        CHECK(set.Revision() != afterAdd);
        const unsigned afterPause = set.Revision();
        CHECK(!set.Pause(id, kT0 + 2)); // refused: nothing changed
        CHECK(set.Revision() == afterPause);
    }

    // Disk round trip: running, paused and ringing, labels intact, nothing lost.
    {
        TimerSet set;
        const auto running = set.Add(L"run", 10 * kMinute, kT0);
        const auto paused = set.Add(L"hold", 5 * kMinute, kT0);
        const auto ringing = set.Add(L"done", kMinute, kT0);
        set.Pause(paused, kT0 + kMinute);
        set.Tick(kT0 + 2 * kMinute);
        const std::wstring text = set.Serialize();

        TimerSet back;
        CHECK(back.Load(text, kT0 + 3 * kMinute) == 3);
        CHECK(back.Find(running) && back.Find(running)->label == L"run");
        CHECK(back.Remaining(*back.Find(running), kT0 + 3 * kMinute) == 7 * kMinute);
        CHECK(back.Find(paused)->paused);
        CHECK(back.Remaining(*back.Find(paused), kT0 + 9 * kMinute) == 4 * kMinute);
        CHECK(back.Find(ringing)->ringing);
        CHECK(back.Find(ringing)->label == L"done");
        // Saving what was loaded gives the same text.
        TimerSet again;
        again.Load(text, kT0 + 3 * kMinute);
        CHECK(again.Serialize() == text);
        // New timers carry on after the highest id, so no id comes back.
        CHECK(back.Add(L"", kMinute, kT0) > ringing);
    }

    // A running timer whose time passed while Bruma was away comes back ringing.
    {
        TimerSet set;
        const auto id = set.Add(L"late", 5 * kMinute, kT0);
        TimerSet back;
        CHECK(back.Load(set.Serialize(), kT0 + 6 * kMinute) == 1);
        CHECK(back.Find(id)->ringing);
        CHECK(back.AnyRinging());
    }

    // Load is forgiving: wrong header, junk lines, duplicates and bad numbers are
    // skipped, never fatal.
    {
        TimerSet set;
        CHECK(set.Load(L"", kT0) == 0);
        CHECK(set.Load(L"something else\n1|r|1000|5|x\n", kT0) == 0);
        CHECK(set.Items().empty());

        const std::wstring text =
            L"bruma-timers 1\r\n"
            L"1|r|60000|1000000060000|ok\r\n"
            L"junk\r\n"
            L"2|x|60000|5|bad state\r\n"
            L"3|r|abc|5|bad number\r\n"
            L"4|r|0|5|zero total\r\n"
            L"1|r|60000|1000000060000|duplicate id\r\n"
            L"0|r|60000|5|zero id\r\n"
            L"5|p|60000|30000|\r\n";
        CHECK(set.Load(text, kT0) == 2);
        CHECK(set.Find(1) && set.Find(1)->label == L"ok");
        CHECK(set.Find(5) && set.Find(5)->paused && set.Find(5)->label.empty());
        CHECK(set.Add(L"", kMinute, kT0) == 6);
    }

    // Loading replaces what was there.
    {
        TimerSet set;
        set.Add(L"old", kMinute, kT0);
        const std::wstring text = L"bruma-timers 1\n7|p|60000|1000|new\n";
        CHECK(set.Load(text, kT0) == 1);
        CHECK(set.Items().size() == 1 && set.Items()[0].id == 7);
    }

    // Display: whole seconds rounded up, hours only when there are some.
    CHECK(FormatRemaining(0) == L"0:00");
    CHECK(FormatRemaining(-50) == L"0:00");
    CHECK(FormatRemaining(1) == L"0:01");
    CHECK(FormatRemaining(999) == L"0:01");
    CHECK(FormatRemaining(1000) == L"0:01");
    CHECK(FormatRemaining(1001) == L"0:02");
    CHECK(FormatRemaining(59 * kSecond + 1) == L"1:00");
    CHECK(FormatRemaining(10 * kMinute) == L"10:00");
    CHECK(FormatRemaining(3600 * kSecond) == L"1:00:00");
    CHECK(FormatRemaining(3600 * kSecond + 1) == L"1:00:01");

    // Entry in three parts.
    const auto typed = [](const wchar_t* keys) {
        TimeEntry entry;
        for (const wchar_t* p = keys; *p; ++p) entry.Type(*p);
        return entry;
    };
    CHECK(typed(L"").Empty() && typed(L"").DurationMs() == 0);
    CHECK(typed(L"1").Active() == 0 && typed(L"1").Value(0) == 1);
    // Two digits fill a part and move on; the second part then takes the next ones.
    CHECK(typed(L"12").Active() == 1 && typed(L"12").Value(0) == 12);
    CHECK(typed(L"1 12 43").DurationMs() == (3600 + 12 * 60 + 43) * kSecond);
    CHECK(typed(L"11243").DurationMs() == (11 * 3600 + 24 * 60 + 3) * kSecond);
    CHECK(typed(L" 5").DurationMs() == 5 * kMinute);          // skip the hours
    CHECK(typed(L"  30").DurationMs() == 30 * kSecond);       // skip hours and minutes
    CHECK(typed(L"1:30:00").DurationMs() == 90 * kMinute);
    CHECK(typed(L"1.5").DurationMs() == 3600 * kSecond + 5 * kMinute);
    // Minutes and seconds stop at 59: a first digit of 6 to 9 is a whole part on its own.
    CHECK(typed(L" 7").Active() == 2 && typed(L" 7").Value(1) == 7);
    CHECK(typed(L" 75").DurationMs() == 7 * kMinute + 5 * kSecond);
    CHECK(typed(L" 90").DurationMs() == 9 * kMinute);
    CHECK(typed(L"  90").DurationMs() == 9 * kSecond);
    CHECK(typed(L"  59").DurationMs() == 59 * kSecond);
    CHECK(typed(L" 59").DurationMs() == 59 * kMinute);
    CHECK(typed(L"  65").DurationMs() == 6 * kSecond);
    for (const wchar_t* keys : {L"123456789", L"999999", L"99 99 99", L"0 69 69", L"  99"}) {
        const TimeEntry entry = typed(keys);
        CHECK(entry.Value(0) <= 99 && entry.Value(1) <= 59 && entry.Value(2) <= 59);
    }
    // Hours go to 99, so the longest is 99:59:59, which is the limit of a timer.
    CHECK(typed(L"995959").DurationMs() == TimerSet::kMaxMs);
    // Nothing to type past the seconds.
    {
        TimeEntry entry = typed(L"  12");
        CHECK(!entry.Type(L'5') && !entry.Type(L' ') && !entry.Type(L'x'));
        CHECK(entry.Value(2) == 12);
    }
    // A part chosen by hand is overwritten by the next digit, and then fills as usual.
    {
        TimeEntry entry = typed(L"12");
        entry.Select(0);
        entry.Type(L'3');
        CHECK(entry.Active() == 0 && entry.Value(0) == 3);
        entry.Type(L'4');
        CHECK(entry.Active() == 1 && entry.Value(0) == 34);
        // Moving on to a part that already holds something overwrites it too.
        TimeEntry filled = typed(L"1 30 15");
        filled.Select(0);
        filled.Type(L'2'); filled.Type(L'2');
        CHECK(filled.Active() == 1 && filled.Value(0) == 22);
        filled.Type(L'4');
        CHECK(filled.Value(1) == 4 && filled.Value(2) == 15);
        // And so does the last part once it is chosen.
        filled.Select(2);
        filled.Type(L'9');
        CHECK(filled.Value(2) == 9);
    }
    // Backspace deletes, then steps back to the part before.
    {
        TimeEntry entry = typed(L"1 4");
        entry.Backspace();
        CHECK(entry.Active() == 1 && entry.Digits(1).empty());
        entry.Backspace();
        CHECK(entry.Active() == 0 && entry.Digits(0).empty());
        entry.Backspace();
        CHECK(entry.Active() == 0 && entry.Empty());
        TimeEntry full = typed(L"12");
        full.Select(0);
        full.Backspace();
        CHECK(full.Value(0) == 1);
    }
    // Select and Clear.
    {
        TimeEntry entry = typed(L"1 2");
        entry.Select(2);
        CHECK(entry.Active() == 2);
        entry.Select(7);
        CHECK(entry.Active() == 2);
        entry.Select(-1);
        CHECK(entry.Active() == 0);
        entry.Clear();
        CHECK(entry.Empty() && entry.Active() == 0);
    }
}
