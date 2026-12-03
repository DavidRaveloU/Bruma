#pragma once

namespace bruma::platform {

// Starts Bruma when the user signs in, through a scheduled task of their own (no administrator needed;
// a logon task is not held back by the delay Windows puts on the Startup folder and the Run key).
// Turning it on also removes the older Run entry the installer wrote, so Bruma never starts twice;
// turning it off removes both. Blocks until Task Scheduler answers, so call it off the UI thread.
// Returns false when the task could not be written or removed.
bool SetStartWithSystem(bool enable);

} // namespace bruma::platform
