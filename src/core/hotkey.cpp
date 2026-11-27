#include "core/hotkey.h"

namespace bruma::core {

namespace {

bool Same(const Modifiers& a, const Modifiers& b) {
    return a.win == b.win && a.shift == b.shift && a.ctrl == b.ctrl && a.alt == b.alt;
}

} // namespace

KeyOutcome HotkeyMachine::OnKey(unsigned vk, bool down, const Modifiers& mods) {
    KeyOutcome out;
    if (!down) {
        if (held_ == vk) {
            held_ = 0;
            out.swallow = true;
        }
        return out;
    }
    if (held_ == vk) {
        out.swallow = true; // auto-repeat of a shortcut already fired
        return out;
    }
    for (const Chord& chord : chords_) {
        if (chord.vk == vk && Same(chord.mods, mods)) {
            held_ = vk;
            out.swallow = true;
            out.fired = chord.id;
            out.maskWin = mods.win;
            return out;
        }
    }
    return out;
}

} // namespace bruma::core
