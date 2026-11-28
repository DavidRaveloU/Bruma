#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// The explorer's choose state: what a program asked when it opened a file dialog, and the rules that
// follow from it. Pure, so it is tested; the explorer window draws it and the dialog DLL fills it in.
enum class ChooseKind { Open, OpenMany, Folder, Save };

struct ChooseFilter {
    std::wstring label;    // "Images"
    std::wstring patterns; // "*.png;*.jpg"; empty or "*.*" matches everything
};

struct ChooseRequest {
    ChooseKind kind = ChooseKind::Open;
    std::wstring title;
    std::wstring startDir;
    std::wstring fileName;   // the name the program suggests (Save), or a file to select (Open)
    std::wstring defaultExt; // without the dot; added to a Save name that has none
    std::vector<ChooseFilter> filters;
    int filterIndex = 0;     // the filter shown first
    unsigned long long owner = 0; // the program's window, to sit above it (an HWND value)
};

// True when `name` matches one of the ';' separated patterns (`*` and `?`, no case). A pattern list
// that is empty, or has "*" or "*.*", matches every name.
bool MatchesPatterns(const std::wstring& name, const std::wstring& patterns);

// A name the file system accepts for a file: not empty, no \ / : * ? " < > |, no control characters,
// no trailing space or dot.
bool ValidFileName(const std::wstring& name);

// `name` with ".ext" added when it has no extension of its own and `ext` is not empty.
std::wstring WithDefaultExt(const std::wstring& name, const std::wstring& ext);

// The request and the answer as text, for the file the dialog DLL hands to Bruma:
// one `key<TAB>value` line each (filters as `filter<TAB>label<TAB>patterns`); tabs, new lines and
// backslashes inside a value are escaped. The answer is one path per line, empty when cancelled.
std::wstring SerializeRequest(const ChooseRequest& request);
bool ParseRequest(const std::wstring& text, ChooseRequest& request);
// `filterIndex` (when 0 or more) is the file type the user ended on; the program is told which.
std::wstring SerializeResult(const std::vector<std::wstring>& paths, int filterIndex = -1);
std::vector<std::wstring> ParseResult(const std::wstring& text, int* filterIndex = nullptr);

} // namespace bruma::core
