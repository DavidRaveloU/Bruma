#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace bruma::core {

// Folders pinned to the explorer's sidebar for quick access, in the order the user keeps them. Pure list
// logic: the file they are kept in and the sidebar that shows them are the shell's.
using Pins = std::vector<std::wstring>;

// The same folder, whatever the case or a trailing backslash.
bool SamePath(const std::wstring& a, const std::wstring& b);
bool IsPinned(const Pins& pins, const std::wstring& path);

// Adds the folder at the end, or removes it when it is already pinned.
void TogglePin(Pins& pins, const std::wstring& path);
void Unpin(Pins& pins, const std::wstring& path);
// Puts the folders before position `at` (the end when it is past it); ones already pinned move there.
void PinAt(Pins& pins, const std::vector<std::wstring>& paths, std::size_t at);
// One step up (-1) or down (+1); an end stays where it is.
void MovePin(Pins& pins, std::size_t index, int delta);
// The folder `from` was moved or renamed to `to`: a pin at it or inside it follows. True when one did.
bool FollowMoved(Pins& pins, const std::wstring& from, const std::wstring& to);

// One folder per line; blank lines and repeats are dropped.
Pins ParsePins(const std::wstring& text);
std::wstring SerializePins(const Pins& pins);

} // namespace bruma::core
