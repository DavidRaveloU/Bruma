#include "shell/panel_motion.h"

#include <algorithm>

#include "platform/appearance.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace th = ui::theme;

namespace {
// Distinct from the ids the panels use for their own timers (hide check, spinner).
constexpr UINT_PTR kMotionTimerId = 0x4D4F;
constexpr UINT kMotionSlackMs = 20;
} // namespace

void PanelMotion::Prepare(gfx::Device& device, gfx::Surface& surface, float pivotX) {
    animate_ = platform::AnimationsEnabled() && surface.Valid();
    pivotX_ = std::clamp(pivotX, 0.0f, 1.0f);
    // With animations off a panel from a previous, animated opening may still hold the
    // start of the motion; put the surface back at rest.
    surface.SetMotion(device, animate_ ? 0.0f : 1.0f, animate_ ? th::motion::PanelScaleFrom : 1.0f,
                      pivotX_);
}

void PanelMotion::Open(HWND hwnd, gfx::Device& device, gfx::Surface& surface) {
    if (animate_) Begin(hwnd, device, surface, Phase::Opening);
}

bool PanelMotion::Close(HWND hwnd, gfx::Device& device, gfx::Surface& surface) {
    if (!platform::AnimationsEnabled() || !surface.Valid() || !IsWindowVisible(hwnd)) {
        Cancel(hwnd);
        return false;
    }
    Begin(hwnd, device, surface, Phase::Closing);
    return phase_ == Phase::Closing;
}

void PanelMotion::Cancel(HWND hwnd) {
    KillTimer(hwnd, kMotionTimerId);
    phase_ = Phase::Idle;
}

bool PanelMotion::OnTimer(HWND hwnd, WPARAM timerId) {
    if (timerId != kMotionTimerId) return false;
    KillTimer(hwnd, kMotionTimerId);
    const Phase finished = phase_;
    phase_ = Phase::Idle;
    if (finished == Phase::Closing) ShowWindow(hwnd, SW_HIDE);
    return true;
}

float PanelMotion::PivotFor(const RECT& iconPx, int panelLeftPx, int panelWidthPx) {
    if (panelWidthPx <= 0) return 1.0f;
    const float centre = static_cast<float>((iconPx.left + iconPx.right) / 2 - panelLeftPx);
    return std::clamp(centre / static_cast<float>(panelWidthPx), 0.0f, 1.0f);
}

void PanelMotion::Begin(HWND hwnd, gfx::Device& device, gfx::Surface& surface, Phase phase) {
    const bool opening = phase == Phase::Opening;
    const int durationMs = opening ? th::motion::PanelOpenMs : th::motion::PanelCloseMs;
    if (!surface.Animate(device, opening, durationMs, th::motion::PanelScaleFrom, pivotX_)) {
        // Without motion a closing panel must still go away (the caller hides it), and an
        // opening one is already at its resting state.
        phase_ = Phase::Idle;
        return;
    }
    phase_ = phase;
    // The compositor runs the curve; this single shot only marks where it ends, so a
    // closed panel can be hidden.
    SetTimer(hwnd, kMotionTimerId, static_cast<UINT>(durationMs) + kMotionSlackMs, nullptr);
}

} // namespace bruma::shell
