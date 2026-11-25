#pragma once

namespace bruma::platform {

// The Windows app theme (Settings > Personalization > Colors). Both read and write
// go through the per-user Personalize key, so no elevation is needed.
bool AppsUseDarkTheme();

// Switches apps and the system chrome together and tells running apps to reload.
// False when the registry refuses the write.
bool SetDarkTheme(bool dark);

} // namespace bruma::platform
