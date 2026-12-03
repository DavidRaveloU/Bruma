#pragma once
#include <string>

namespace bruma::platform {

// Registers BrumaDialog.dll as the server of the system's Open and Save dialog classes, for the current
// user only (HKCU, so no administrator and no other user is touched). Programs that create those
// dialogs then load it, and it opens Bruma's explorer in its choose state instead. Undone by
// DisableDialogHook, which only removes entries that still point at Bruma's DLL.
//
// `classesRoot` is the registry path under HKCU the CLSID keys live in; only the tests change it.
// shortcut: 64-bit programs only; a 32-bit program reads HKCU\Software\Classes\WOW6432Node and keeps the
// system dialog. Upgrade by building a 32-bit DLL and calling this again for that key.
bool EnableDialogHook(const std::wstring& dllPath, const wchar_t* classesRoot = L"Software\\Classes");
bool DisableDialogHook(const std::wstring& dllPath, const wchar_t* classesRoot = L"Software\\Classes");
// Removes an entry whose dll no longer exists: with it left, every program of the user would fail to
// create an Open or Save dialog. Entries that point at a file that is there are not touched.
void RemoveStaleDialogHook(const wchar_t* classesRoot = L"Software\\Classes");
// True when both classes point at `dllPath`.
bool DialogHookEnabled(const std::wstring& dllPath, const wchar_t* classesRoot = L"Software\\Classes");


// The list of programs that get Bruma's dialogs, `%APPDATA%\Bruma\dialog-programs.txt`. Ensure writes the
// starter list only when there is none (a list the user edited stays) and returns its path.
std::wstring EnsureDialogProgramList();
// Whether the list has a "*" line (every program), and putting that line in or out, keeping the rest.
bool DialogProgramsAll();
bool SetDialogProgramsAll(bool all);

} // namespace bruma::platform
