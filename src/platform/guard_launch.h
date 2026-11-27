#pragma once

namespace bruma::platform {

// Starts BrumaGuard (next to the executable) to watch this process, once per run. Bruma calls it
// at startup; the toast suppressor calls it too, and the second call does nothing. The guard
// puts the notification banners back when Bruma dies and brings Bruma back after a crash.
void StartGuard();

} // namespace bruma::platform
