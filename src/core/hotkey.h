#pragma once
#include <vector>

namespace bruma::core {

// The decision logic of the global shortcut service, with no hook and no window so it can be
// tested: given one key event and which modifiers are really held, say whether Windows still
// gets the event and whether a shortcut fired. The hook in platform/hotkeys only feeds it.

struct Modifiers {
    bool win = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool mouse = false; // a mouse button is down: Win is held for dragging, not tapped
};

// A Win press longer than this is Win being held (AltSnap-style drags, other tools), not a tap.
inline constexpr unsigned kMaxTapMs = 350;

// A shortcut: a key with the exact set of modifiers. `id` is what a feature gets told when
// it fires, and must not be 0.
struct Chord {
    int id = 0;
    unsigned vk = 0;
    Modifiers mods;
};

struct KeyOutcome {
    // The event is not passed on to Windows (or to the focused app).
    bool swallow = false;
    // The id of the shortcut that fired, 0 for none. Fires once per press: holding the key
    // down repeats it, and the repeats are swallowed without firing again.
    int fired = 0;
    // Win is held and the shortcut was swallowed: Windows would open the Start menu when Win
    // comes up with nothing typed in between, so the caller types a key nobody uses
    // (injected, and ignored by the hook) to make the press count as a combination.
    bool maskWin = false;
};

class HotkeyMachine {
public:
    // Chords are added before the hook starts; the table is never changed while it runs.
    void Add(const Chord& chord) { chords_.push_back(chord); }
    void Clear() { chords_.clear(); tapId_ = 0; } // only while the hook is stopped

    // A tap of the Win key: pressed and released with no other key in between (Win+E and the
    // like are not taps). It fires when Win comes up, never swallows the Win events (Windows
    // must still see both, or it would think Win is held), and asks for the Start menu to be
    // masked, which is what keeps Windows' own search from opening.
    void AddWinTap(int id) { tapId_ = id; }

    // `mods` is the state of the modifiers right now (GetAsyncKeyState), not what the
    // machine remembers: a Win release that never reached the hook (a UAC prompt, the secure
    // desktop) must not leave a shortcut stuck on.
    // `nowMs` is the event time in milliseconds (wraps; only differences are used); 0 skips the
    // duration check.
    KeyOutcome OnKey(unsigned vk, bool down, const Modifiers& mods, unsigned nowMs = 0);

private:
    std::vector<Chord> chords_;
    // The key of the shortcut being held, so its repeats and its release are swallowed too.
    unsigned held_ = 0;

    int tapId_ = 0;
    bool winDown_ = false;  // a Win key is down and the hook has seen it
    bool winClean_ = false; // nothing else was pressed since
    unsigned winSince_ = 0; // when it went down
};

} // namespace bruma::core
