#include "core/hotkey.h"

namespace bruma::core {

namespace {

bool Same(const Modifiers& a, const Modifiers& b) {
    return a.win == b.win && a.shift == b.shift && a.ctrl == b.ctrl && a.alt == b.alt;
}

bool IsWin(unsigned vk) { return vk == 0x5B || vk == 0x5C; } // VK_LWIN, VK_RWIN

} // namespace

KeyOutcome HotkeyMachine::OnKey(unsigned vk, bool down, const Modifiers& mods, unsigned nowMs) {
    KeyOutcome out;
    if (tapId_ != 0) {
        if (IsWin(vk)) {
            if (down) {
                if (!winDown_) {
                    winDown_ = true;
                    winClean_ = true;
                    winSince_ = nowMs;
                }
                if (mods.mouse) winClean_ = false;
            } else if (winDown_) {
                winDown_ = false;
                const bool quick = nowMs == 0 || nowMs - winSince_ <= kMaxTapMs;
                if (winClean_ && quick && !mods.mouse) {
                    out.fired = tapId_;
                    out.maskWin = true;
                }
                winClean_ = false;
            }
            return out;
        }
        // Another key: the press is a combination. A Win release that never reached the hook
        // (UAC, the secure desktop) is noticed here, so the next tap is not lost.
        if (winDown_) {
            if (mods.win) winClean_ = false;
            else winDown_ = false;
        }
    }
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
