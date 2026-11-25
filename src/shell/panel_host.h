#pragma once
#include <array>

#include "shell/panel.h"
#include "shell/slot.h"

namespace bruma::shell {

// The rules every bar panel shares: one open at a time, and a click on an open
// panel's icon closes it.
//
// That click also activates the bar, and the activation deactivates the panel
// first. So both slots are recorded before the click can close anything: the open
// panel in OnMouseActivate, which arrives before the activation, and the pressed
// slot in OnPress. A new bar slot is one Register call.
class PanelHost {
public:
    void Register(Slot slot, Panel& panel) { panels_[Index(slot)] = &panel; }

    bool Has(Slot slot) const { return At(slot) != nullptr; }
    bool OnScreen(Slot slot) const {
        const Panel* panel = At(slot);
        return panel && panel->OnScreen();
    }

    // The first panel on screen, in slot order.
    Slot Open() const {
        for (int i = 1; i < kSlotCount; ++i) {
            if (OnScreen(static_cast<Slot>(i))) return static_cast<Slot>(i);
        }
        return Slot::None;
    }

    void HideAll() {
        for (Panel* panel : panels_) {
            if (panel) panel->Hide();
        }
    }

    void Tick() {
        for (Panel* panel : panels_) {
            if (panel) panel->Tick();
        }
    }

    // WM_MOUSEACTIVATE: the last point that still sees which panel the click
    // found open.
    void OnMouseActivate() {
        open_ = Open();
        pressed_ = Slot::None;
    }

    // WM_LBUTTONDOWN. A press on a bar that is already active may not have had a
    // WM_MOUSEACTIVATE; the panel is still on screen then, so trust it.
    void OnPress(Slot slot) {
        pressed_ = slot;
        if (OnScreen(slot)) open_ = slot;
    }

    // WM_LBUTTONUP. Returns false when `slot` has no panel, so the caller can
    // handle it (the microphone slot toggles mute instead).
    bool OnRelease(Slot slot, float dpi, const RECT& iconPx, const RECT& barPx) {
        // The press record is a nicety, not a requirement: Windows does not always
        // deliver WM_LBUTTONDOWN for the second click on an already-active bar.
        const bool pressed = pressed_ == Slot::None || pressed_ == slot;
        const bool closing = slot != Slot::None && pressed && (slot == open_ || OnScreen(slot));
        pressed_ = Slot::None;
        open_ = Slot::None;

        Panel* panel = At(slot);
        if (!panel) return false;
        if (closing) {
            panel->Hide();
            return true;
        }
        Show(slot, dpi, iconPx, barPx);
        return true;
    }

    // Opens `slot`'s panel and closes every other one: the slots are neighbours, so
    // only one floats at a time. Also how one panel hands over to another.
    void Show(Slot slot, float dpi, const RECT& iconPx, const RECT& barPx) {
        Panel* panel = At(slot);
        if (!panel) return;
        for (Panel* other : panels_) {
            if (other && other != panel) other->Hide();
        }
        panel->Show(dpi, iconPx, barPx);
    }

private:
    static int Index(Slot slot) { return static_cast<int>(slot); }
    Panel* At(Slot slot) const { return panels_[Index(slot)]; }

    std::array<Panel*, kSlotCount> panels_{};
    Slot open_ = Slot::None;
    Slot pressed_ = Slot::None;
};

} // namespace bruma::shell
