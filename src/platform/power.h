#pragma once
#include "core/power_action.h"

namespace bruma::platform {

// Whether this machine can hibernate: the hibernation file exists and the hardware
// supports S4. Hibernate is off by default on many machines.
bool HibernateAvailable();

// Runs `action` for the current session. Returns false if Windows refused it, which
// is logged. Sleep and hibernate return once the machine wakes; the others return
// as soon as Windows has accepted the request, and apps may still veto it by
// refusing to close (no force flag is used, so unsaved work is never discarded).
bool Perform(core::PowerAction action);

} // namespace bruma::platform
