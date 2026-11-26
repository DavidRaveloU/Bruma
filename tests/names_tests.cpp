#include "check.h"
#include "core/names.h"

using bruma::core::Initials;
using bruma::core::PickAppName;

void RunNamesTests() {
    // An app that names itself keeps its name.
    CHECK(PickAppName(L"Visual Studio Code", L"Visual Studio Code", L"Code") == L"Visual Studio Code");
    CHECK(PickAppName(L"  Spotify ", L"", L"Spotify") == L"Spotify");

    // Windows' own programs say the same product name; the description is the better one.
    CHECK(PickAppName(L"Microsoft® Windows® Operating System", L"Notepad", L"notepad") == L"Notepad");
    CHECK(PickAppName(L"Microsoft Windows Operating System", L"Windows Explorer", L"explorer") ==
          L"Windows Explorer");

    // No product name: the description, then the executable.
    CHECK(PickAppName(L"", L"Flow Launcher", L"Flow.Launcher") == L"Flow Launcher");
    CHECK(PickAppName(L"", L"", L"mem_reduct") == L"Mem_reduct");
    CHECK(PickAppName(L"", L"", L"") == L"");

    // A paragraph is not a name: it falls through to the next candidate.
    const std::wstring longText(60, L'x');
    CHECK(PickAppName(longText, L"Short", L"stem") == L"Short");
    CHECK(PickAppName(longText, longText, L"stem") == L"Stem");

    CHECK(Initials(L"Ada Lovelace") == L"AL");
    CHECK(Initials(L"ada") == L"A");
    CHECK(Initials(L"Ada Augusta King") == L"AK"); // first and last word
    CHECK(Initials(L"  david.ravelo ") == L"DR");
    CHECK(Initials(L"ana_maria") == L"AM");
    CHECK(Initials(L"") == L"?");
    CHECK(Initials(L"  ... ") == L"?");
    CHECK(Initials(L"ángel pérez") == L"ÁP"); // accents survive

    CHECK(bruma::core::AccountLabel(L"ada@example.com") == L"Online account");
    CHECK(bruma::core::AccountLabel(L"") == L"Local account");
}
