#include "core/timers.h"

#include <algorithm>
#include <cwchar>

namespace bruma::core {

namespace {

constexpr wchar_t kHeader[] = L"bruma-timers 1";
constexpr wchar_t kSeparator = L'|';
constexpr long long kMinMs = 1000;

// A label lives on one line of a '|'-separated file, so those characters become
// spaces, and the ends are trimmed.
std::wstring CleanLabel(const std::wstring& label) {
    std::wstring clean = label;
    for (wchar_t& c : clean) {
        if (c == kSeparator || c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
    }
    const size_t first = clean.find_first_not_of(L' ');
    if (first == std::wstring::npos) return {};
    const size_t last = clean.find_last_not_of(L' ');
    clean = clean.substr(first, last - first + 1);
    if (clean.size() > TimerSet::kMaxLabel) clean.resize(TimerSet::kMaxLabel);
    return clean;
}

bool ParseNumber(const std::wstring& text, long long& out) {
    if (text.empty() || text.size() > 18) return false;
    long long value = 0;
    for (wchar_t c : text) {
        if (c < L'0' || c > L'9') return false;
        value = value * 10 + (c - L'0');
    }
    out = value;
    return true;
}

} // namespace

Timer* TimerSet::FindMutable(TimerId id) {
    for (Timer& timer : items_) {
        if (timer.id == id) return &timer;
    }
    return nullptr;
}

const Timer* TimerSet::Find(TimerId id) const {
    for (const Timer& timer : items_) {
        if (timer.id == id) return &timer;
    }
    return nullptr;
}

TimerId TimerSet::Add(const std::wstring& label, long long durationMs, long long nowMs) {
    if (durationMs <= 0 || durationMs > kMaxMs || items_.size() >= kMaxTimers) return 0;
    Timer timer;
    timer.id = nextId_++;
    timer.label = CleanLabel(label);
    timer.totalMs = durationMs;
    timer.endMs = nowMs + durationMs;
    items_.push_back(std::move(timer));
    ++revision_;
    return items_.back().id;
}

long long TimerSet::Remaining(const Timer& timer, long long nowMs) const {
    if (timer.ringing) return 0;
    if (timer.paused) return timer.leftMs;
    return std::max(0LL, timer.endMs - nowMs);
}

float TimerSet::Fraction(const Timer& timer, long long nowMs) const {
    if (timer.totalMs <= 0) return 0.0f;
    const float fraction =
        static_cast<float>(Remaining(timer, nowMs)) / static_cast<float>(timer.totalMs);
    return std::clamp(fraction, 0.0f, 1.0f);
}

bool TimerSet::Pause(TimerId id, long long nowMs) {
    Timer* timer = FindMutable(id);
    if (!timer || timer->paused || timer->ringing) return false;
    timer->leftMs = Remaining(*timer, nowMs);
    timer->paused = true;
    ++revision_;
    return true;
}

bool TimerSet::Resume(TimerId id, long long nowMs) {
    Timer* timer = FindMutable(id);
    if (!timer || !timer->paused) return false;
    timer->endMs = nowMs + timer->leftMs;
    timer->paused = false;
    ++revision_;
    return true;
}

bool TimerSet::Remove(TimerId id) {
    const auto it = std::find_if(items_.begin(), items_.end(),
                                 [id](const Timer& timer) { return timer.id == id; });
    if (it == items_.end()) return false;
    items_.erase(it);
    ++revision_;
    return true;
}

bool TimerSet::AddTime(TimerId id, long long deltaMs, long long nowMs) {
    Timer* timer = FindMutable(id);
    if (!timer || timer->ringing) return false;
    const long long next = Remaining(*timer, nowMs) + deltaMs;
    if (next < kMinMs || next > kMaxMs) return false;
    if (timer->paused) {
        timer->leftMs = next;
    } else {
        timer->endMs = nowMs + next;
    }
    // The ring must never show more than a full circle.
    timer->totalMs = std::max(timer->totalMs, next);
    ++revision_;
    return true;
}

bool TimerSet::Snooze(TimerId id, long long ms, long long nowMs) {
    Timer* timer = FindMutable(id);
    if (!timer || !timer->ringing || ms <= 0 || ms > kMaxMs) return false;
    timer->ringing = false;
    timer->paused = false;
    timer->totalMs = ms;
    timer->endMs = nowMs + ms;
    ++revision_;
    return true;
}

std::vector<TimerId> TimerSet::Tick(long long nowMs) {
    std::vector<TimerId> fired;
    for (Timer& timer : items_) {
        if (timer.paused || timer.ringing || timer.endMs > nowMs) continue;
        timer.ringing = true;
        timer.leftMs = 0;
        fired.push_back(timer.id);
    }
    if (!fired.empty()) ++revision_;
    return fired;
}

bool TimerSet::AnyRinging() const {
    return std::any_of(items_.begin(), items_.end(), [](const Timer& t) { return t.ringing; });
}

const Timer* TimerSet::Foremost(long long nowMs) const {
    const Timer* soonest = nullptr;
    const Timer* paused = nullptr;
    for (const Timer& timer : items_) {
        if (timer.ringing) return &timer;
        if (timer.paused) {
            if (!paused) paused = &timer;
        } else if (!soonest || Remaining(timer, nowMs) < Remaining(*soonest, nowMs)) {
            soonest = &timer;
        }
    }
    return soonest ? soonest : paused;
}

std::wstring TimerSet::Serialize() const {
    std::wstring text = kHeader;
    text += L"\n";
    for (const Timer& timer : items_) {
        const wchar_t state = timer.ringing ? L'g' : (timer.paused ? L'p' : L'r');
        const long long time = timer.ringing ? 0 : (timer.paused ? timer.leftMs : timer.endMs);
        wchar_t head[96];
        swprintf_s(head, L"%u|%lc|%lld|%lld|", timer.id, state, timer.totalMs, time);
        text += head;
        text += timer.label;
        text += L"\n";
    }
    return text;
}

size_t TimerSet::Load(const std::wstring& text, long long nowMs) {
    items_.clear();
    nextId_ = 1;
    ++revision_;

    size_t start = 0;
    bool first = true;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (first) {
            first = false;
            if (line != kHeader) return 0; // not ours, or a newer format
            continue;
        }
        if (line.empty() || items_.size() >= kMaxTimers) continue;

        // id | state | total | time | label
        std::wstring field[4];
        size_t from = 0;
        bool whole = true;
        for (std::wstring& part : field) {
            const size_t bar = line.find(kSeparator, from);
            if (bar == std::wstring::npos) {
                whole = false;
                break;
            }
            part = line.substr(from, bar - from);
            from = bar + 1;
        }
        long long id = 0, total = 0, time = 0;
        if (!whole || !ParseNumber(field[0], id) || id <= 0 || id > 0x7fffffffLL ||
            !ParseNumber(field[2], total) || total <= 0 || total > kMaxMs ||
            !ParseNumber(field[3], time) || field[1].size() != 1) {
            continue;
        }
        const wchar_t state = field[1][0];
        if (state != L'r' && state != L'p' && state != L'g') continue;
        if (Find(static_cast<TimerId>(id))) continue;

        Timer timer;
        timer.id = static_cast<TimerId>(id);
        timer.label = CleanLabel(line.substr(from));
        timer.totalMs = total;
        if (state == L'g') {
            timer.ringing = true;
        } else if (state == L'p') {
            timer.paused = true;
            timer.leftMs = std::min(time, kMaxMs);
        } else {
            timer.endMs = time;
            // Time that ran out while Bruma was away: it rings now.
            if (time <= nowMs) timer.ringing = true;
        }
        nextId_ = std::max(nextId_, timer.id + 1);
        items_.push_back(std::move(timer));
    }
    return items_.size();
}

std::wstring FormatRemaining(long long remainingMs) {
    long long seconds = remainingMs > 0 ? (remainingMs + 999) / 1000 : 0;
    const long long hours = seconds / 3600;
    const long long minutes = (seconds / 60) % 60;
    seconds %= 60;
    wchar_t text[32];
    if (hours > 0) {
        swprintf_s(text, L"%lld:%02lld:%02lld", hours, minutes, seconds);
    } else {
        swprintf_s(text, L"%lld:%02lld", minutes, seconds);
    }
    return text;
}

// A part is done when it has two digits, or when, for minutes and seconds, its one digit
// is 6 to 9: no second digit could keep it under 60.
bool TimeEntry::Complete(int index) const {
    const std::wstring& part = part_[index];
    return part.size() == 2 || (index >= 1 && part.size() == 1 && part[0] >= L'6');
}

bool TimeEntry::Type(wchar_t ch) {
    if (ch == L' ' || ch == L':' || ch == L'.' || ch == L',') {
        if (active_ + 1 >= kParts) return false;
        ++active_;
        replace_ = true;
        return true;
    }
    if (ch < L'0' || ch > L'9') return false;
    if (replace_) {
        // A part chosen by hand is overwritten by what is typed.
        part_[active_].clear();
        replace_ = false;
    } else if (Complete(active_)) {
        // Typed after it was done: on to the next part, or nowhere to go.
        if (active_ + 1 >= kParts) return false;
        ++active_;
        part_[active_].clear();
    }
    part_[active_] += ch;
    if (Complete(active_) && active_ + 1 < kParts) {
        ++active_;
        replace_ = true;
    }
    return true;
}

void TimeEntry::Backspace() {
    replace_ = false;
    if (part_[active_].empty() && active_ > 0) --active_;
    if (!part_[active_].empty()) part_[active_].pop_back();
}

void TimeEntry::Select(int index) {
    active_ = std::clamp(index, 0, kParts - 1);
    replace_ = true;
}

void TimeEntry::Clear() {
    for (std::wstring& part : part_) part.clear();
    active_ = 0;
    replace_ = false;
}

int TimeEntry::Value(int index) const {
    int value = 0;
    for (wchar_t c : part_[index]) value = value * 10 + (c - L'0');
    return value;
}

bool TimeEntry::Empty() const {
    for (const std::wstring& part : part_) {
        if (!part.empty()) return false;
    }
    return true;
}

long long TimeEntry::DurationMs() const {
    const long long seconds = Value(0) * 3600LL + Value(1) * 60LL + Value(2);
    return std::min(seconds * 1000, TimerSet::kMaxMs);
}

} // namespace bruma::core
