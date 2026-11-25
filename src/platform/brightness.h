#pragma once
#include <memory>

namespace bruma::platform {

// Brightness of the primary display, read and written on a worker thread: DDC/CI
// and WMI answer in tens to hundreds of milliseconds, and a slider drag would
// otherwise stall the bar.
//
// Two backends, tried in this order each time the value is read:
//  - WMI (WmiMonitorBrightness / WmiMonitorBrightnessMethods), the internal panel
//    of a laptop. Not verifiable on a desktop, so it follows the documented API
//    and has never run against real laptop hardware.
//  - DDC/CI through dxva2 (VCP brightness), an external monitor. Many monitors,
//    docks and adapters do not answer; then Available() stays false.
//
// One control for the primary display only. shortcut: a laptop with an external
// monitor as primary drives the external one; add per-monitor control when needed.
class Brightness {
public:
    Brightness();
    ~Brightness();
    Brightness(const Brightness&) = delete;
    Brightness& operator=(const Brightness&) = delete;

    bool Init();
    void Shutdown();

    // A backend answered at the last read. False until the worker has looked, and
    // for good when no display accepts brightness; callers hide the control then.
    bool Available() const;

    // 0..1 within the display's own range.
    float Level() const;

    // Bumped when the level or availability changed.
    unsigned Revision() const;

    // Applies `level` (clamped to the minimum) without waiting. Calls that arrive
    // while a write is in flight collapse into the latest one.
    void SetLevel(float level);

    // Asks the worker to read again, e.g. when the panel opens, since brightness
    // can also change from the keyboard or the monitor's buttons.
    void Refresh();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
