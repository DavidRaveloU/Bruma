#pragma once
#include <string>

namespace bruma::core {

// The name the bar shows for the app that has the focus, from what its executable
// says about itself. The product name is what the app calls itself ("Visual Studio
// Code"); Windows' own programs all say "Microsoft Windows Operating System", so
// there the file description ("Notepad") is better. With neither, the executable's
// name, capitalised.
std::wstring PickAppName(const std::wstring& productName, const std::wstring& fileDescription,
                         const std::wstring& exeStem);

// Up to two capital letters for an avatar without a picture: the first letters of the
// first and last words of the name ("Ada Lovelace" -> "AL"); one word gives one
// letter. "?" when there is nothing to take a letter from.
std::wstring Initials(const std::wstring& name);

// What kind of account the user signs in with, from the principal name Windows
// reports (an email-like "user@domain" for Microsoft and work accounts, nothing for
// a local one).
std::wstring AccountLabel(const std::wstring& principal);

} // namespace bruma::core
