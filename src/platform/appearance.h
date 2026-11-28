#pragma once

namespace bruma::platform {

// The Windows app theme (Settings > Personalization > Colors). Both read and write
// go through the per-user Personalize key, so no elevation is needed.
bool AppsUseDarkTheme();

// Switches apps and the system chrome together and tells running apps to reload.
// False when the registry refuses the write.
bool SetDarkTheme(bool dark);

// Windows' "Animation effects" switch. Panels that animate honour it, so reduced
// motion is respected.
bool AnimationsEnabled();

// Asks every visible window of this process to paint again (a theme change, for one). Works from any thread.
void InvalidateOwnWindows();

} // namespace bruma::platform
