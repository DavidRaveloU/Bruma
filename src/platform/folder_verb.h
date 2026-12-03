#pragma once
#include <string>

namespace bruma::platform {

// Makes Bruma the program Windows runs to "open" a folder or a drive: what ShellExecute does for a folder
// path, which is how a browser's "Show in folder" and most other programs ask for one. A file manager
// registers itself the same way, with the per-user verb HKCU\Software\Classes\{Directory,Drive}\shell\open\
// command, so this is current user only: no administrator, no HKLM. What was there is saved under
// HKCU\Software\Bruma\FolderVerb and put back by RemoveFolderVerb. A verb that sets DelegateExecute is left alone.
// Safe from any thread; installing twice is harmless.
void InstallFolderVerb(const std::wstring& exe);
void RemoveFolderVerb();

// The command line of the handler Bruma replaced for folders, "" when there was none. Bruma.exe --open runs it
// when Bruma is not running, so a verb left behind by a crash still opens the folder.
std::wstring ReplacedFolderCommand();

} // namespace bruma::platform
