#pragma once
#include <string>
#include <vector>

struct HWND__;

namespace bruma::platform {

// Files on the Windows clipboard the way Explorer puts them (CF_HDROP plus "Preferred DropEffect"),
// so copy and cut work between the explorer and any other program.

struct ClipFiles {
    std::vector<std::wstring> paths;
    bool cut = false; // the files are to be moved, not copied
};

// The CF_HDROP bytes for `paths` (a DROPFILES header, then each path ended by a zero and an extra
// zero at the end), and the paths back from such bytes. Parsing never reads past the end and gives
// nothing for bytes that are not a wide-character list. Exposed so they can be tested without
// touching the user's clipboard.
std::vector<unsigned char> BuildDropFiles(const std::vector<std::wstring>& paths);
std::vector<std::wstring> ParseDropFiles(const std::vector<unsigned char>& bytes);

// Puts the files on the clipboard. False when the clipboard is held by another program.
bool SetFileClipboard(HWND__* owner, const std::vector<std::wstring>& paths, bool cut);
// What is on the clipboard, with no paths when it holds no files.
ClipFiles GetFileClipboard(HWND__* owner);
// Empties the clipboard (after a cut was pasted, its files are gone from where they were).
void ClearClipboard(HWND__* owner);
// Puts plain text on the clipboard.
bool SetClipboardText(HWND__* owner, const std::wstring& text);

} // namespace bruma::platform
