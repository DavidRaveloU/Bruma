#pragma once
#include <string>

namespace bruma::platform {

// Opens (or brings forward) the app that owns `aumid`, the id Windows gives each
// app that can post notifications. Runs on a worker thread, because activating an
// app can take long enough to stall the bar. Returns at once; a failure is logged,
// not reported, since the caller has nothing useful to do about it.
void ActivateApp(std::wstring aumid);

} // namespace bruma::platform
