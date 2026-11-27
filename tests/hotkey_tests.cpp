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
}
