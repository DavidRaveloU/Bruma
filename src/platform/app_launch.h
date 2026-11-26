#pragma once
#include <string>

namespace bruma::platform {

// Opens (or brings forward) the app that owns `aumid`, the id Windows gives each
// app that can post notifications. Runs on a worker thread, because activating an
// app can take long enough to stall the bar. Returns at once; a failure is logged,
// not reported, since the caller has nothing useful to do about it.
void ActivateApp(std::wstring aumid);

// Opens a page of Windows Settings by its URI ("ms-settings:yourinfo"). Returns at
// once; Windows starts the page on its own, and a refusal is logged.
void OpenSettingsPage(const wchar_t* uri);

} // namespace bruma::platform
