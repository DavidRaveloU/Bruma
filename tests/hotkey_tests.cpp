#include "check.h"

#include "core/hotkey.h"

using namespace bruma::core;

namespace {

constexpr unsigned kS = 'S';
constexpr unsigned kD = 'D';

const Modifiers kWinShift{true, true, false, false};

HotkeyMachine Snip() {
    HotkeyMachine machine;
    machine.Add({7, kS, kWinShift});
    return machine;
}

} // namespace

void RunHotkeyTests() {
    // Win+Shift+S fires once, is swallowed, and asks for the Start menu to be masked.
    {
        HotkeyMachine machine = Snip();
        const KeyOutcome down = machine.OnKey(kS, true, kWinShift);
        CHECK(down.swallow && down.fired == 7 && down.maskWin);
        // Holding the key repeats it: swallowed, no second firing, no second mask.
        const KeyOutcome repeat = machine.OnKey(kS, true, kWinShift);
        CHECK(repeat.swallow && repeat.fired == 0 && !repeat.maskWin);
        // The release is swallowed too, so the app never sees a lone key-up.
        const KeyOutcome up = machine.OnKey(kS, false, kWinShift);
        CHECK(up.swallow && up.fired == 0);
        // Pressing it again fires again.
        CHECK(machine.OnKey(kS, true, kWinShift).fired == 7);
    }

    // Anything else goes through untouched: other keys, other modifiers, extra modifiers.
    {
        HotkeyMachine machine = Snip();
        CHECK(!machine.OnKey(kD, true, kWinShift).swallow);
        CHECK(!machine.OnKey(kS, true, Modifiers{true, false, false, false}).swallow);
        CHECK(!machine.OnKey(kS, true, Modifiers{false, true, false, false}).swallow);
        CHECK(!machine.OnKey(kS, true, Modifiers{true, true, true, false}).swallow);
        CHECK(!machine.OnKey(kS, true, Modifiers{true, true, false, true}).swallow);
        CHECK(!machine.OnKey(kS, true, Modifiers{}).swallow);
        // A release that was never swallowed is not swallowed now.
        const KeyOutcome up = machine.OnKey(kS, false, kWinShift);
        CHECK(!up.swallow && up.fired == 0);
    }

    // The modifiers are read each time: if Win's release never reached the hook, the next
    // press with Win really up is a plain S, not a stuck shortcut.
    {
        HotkeyMachine machine = Snip();
        CHECK(machine.OnKey(kS, true, kWinShift).fired == 7);
        CHECK(machine.OnKey(kS, false, kWinShift).swallow);
        CHECK(!machine.OnKey(kS, true, Modifiers{false, true, false, false}).swallow);
    }

    // Only a shortcut without Win has nothing to mask.
    {
        HotkeyMachine machine;
        machine.Add({3, 'P', Modifiers{false, true, true, false}});
        const KeyOutcome down = machine.OnKey('P', true, Modifiers{false, true, true, false});
        CHECK(down.swallow && down.fired == 3 && !down.maskWin);
    }

    // Several shortcuts, each its own id.
    {
        HotkeyMachine machine;
        machine.Add({1, kS, kWinShift});
        machine.Add({2, kD, Modifiers{true, false, false, false}});
        CHECK(machine.OnKey(kD, true, Modifiers{true, false, false, false}).fired == 2);
        machine.OnKey(kD, false, Modifiers{true, false, false, false});
        CHECK(machine.OnKey(kS, true, kWinShift).fired == 1);
    }
    // A tap of Win: it fires when Win comes up, masks the Start menu, and never swallows Win.
    {
        constexpr unsigned kLWin = 0x5B;
        constexpr unsigned kRWin = 0x5C;
        const Modifiers none{};
        const Modifiers win{true, false, false, false};
        HotkeyMachine machine;
        machine.AddWinTap(9);
        const KeyOutcome down = machine.OnKey(kLWin, true, win);
        CHECK(!down.swallow && down.fired == 0);
        // Holding Win repeats the key down: still nothing.
        CHECK(machine.OnKey(kLWin, true, win).fired == 0);
        const KeyOutcome up = machine.OnKey(kLWin, false, none);
        CHECK(!up.swallow && up.fired == 9 && up.maskWin);
        // The same for the right Win key, and a second tap works.
        machine.OnKey(kRWin, true, win);
        CHECK(machine.OnKey(kRWin, false, none).fired == 9);
        // A release with no press seen is not a tap.
        CHECK(machine.OnKey(kLWin, false, none).fired == 0);
    }

    // Win held (a window drag with the mouse, AltSnap-style) is not a tap: too long, or a button down.
    {
        constexpr unsigned kLWin = 0x5B;
        const Modifiers none{};
        const Modifiers win{true, false, false, false};
        Modifiers dragging = win;
        dragging.mouse = true;
        HotkeyMachine machine;
        machine.AddWinTap(9);
        machine.OnKey(kLWin, true, win, 1000);
        CHECK(machine.OnKey(kLWin, false, none, 1000 + kMaxTapMs + 1).fired == 0);
        machine.OnKey(kLWin, true, win, 5000);
        CHECK(machine.OnKey(kLWin, false, none, 5000 + kMaxTapMs).fired == 9);
        // A button down when Win comes up, even for a short press.
        machine.OnKey(kLWin, true, win, 9000);
        CHECK(machine.OnKey(kLWin, false, dragging, 9100).fired == 0);
        // And the next quick tap still works.
        machine.OnKey(kLWin, true, win, 12000);
        CHECK(machine.OnKey(kLWin, false, none, 12100).fired == 9);
    }

    // Win used in a combination is not a tap, and the next tap still is.
    {
        constexpr unsigned kLWin = 0x5B;
        constexpr unsigned kE = 'E';
        const Modifiers none{};
        const Modifiers win{true, false, false, false};
        HotkeyMachine machine = Snip();
        machine.AddWinTap(9);
        machine.OnKey(kLWin, true, win);
        machine.OnKey(kE, true, win);
        machine.OnKey(kE, false, win);
        CHECK(machine.OnKey(kLWin, false, none).fired == 0);
        machine.OnKey(kLWin, true, win);
        CHECK(machine.OnKey(kLWin, false, none).fired == 9);

        // Win+Shift+S fires the snip and the Win release after it is not a tap.
        machine.OnKey(kLWin, true, win);
        machine.OnKey(0x10, true, kWinShift);
        CHECK(machine.OnKey(kS, true, kWinShift).fired == 7);
        machine.OnKey(kS, false, kWinShift);
        CHECK(machine.OnKey(kLWin, false, none).fired == 0);
    }

    // A Win release the hook never saw (UAC): the next key notices, so the next tap is not lost.
    {
        constexpr unsigned kLWin = 0x5B;
        const Modifiers none{};
        const Modifiers win{true, false, false, false};
        HotkeyMachine machine;
        machine.AddWinTap(9);
        machine.OnKey(kLWin, true, win);
        machine.OnKey('A', true, none); // Win is not held any more
        machine.OnKey('A', false, none);
        machine.OnKey(kLWin, true, win);
        CHECK(machine.OnKey(kLWin, false, none).fired == 9);
    }

    // Without a tap registered, Win is left entirely alone.
    {
        HotkeyMachine machine = Snip();
        CHECK(!machine.OnKey(0x5B, true, Modifiers{true, false, false, false}).swallow);
        CHECK(machine.OnKey(0x5B, false, Modifiers{}).fired == 0);
    }
}
