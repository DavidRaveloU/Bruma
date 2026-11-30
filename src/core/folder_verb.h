#pragma once
#include <string>

namespace bruma::core {

// The command line Windows runs to "open" a folder once Bruma owns that verb: `"<exe>" --open "%1"`.
std::wstring FolderVerbCommand(const std::wstring& exe);

// True when `command` is the one FolderVerbCommand makes for any exe called Bruma.exe.
bool IsBrumaFolderVerb(const std::wstring& command);

// A registered verb command line with its placeholders filled in: %1, %L and %V become `path`, %* and the
// other %n become nothing. Used to run the handler Bruma replaced when Bruma itself is not running.
std::wstring ExpandVerbCommand(const std::wstring& command, const std::wstring& path);

} // namespace bruma::core
