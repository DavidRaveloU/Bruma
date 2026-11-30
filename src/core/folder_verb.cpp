#include "core/folder_verb.h"

#include <cwctype>

namespace bruma::core {

std::wstring FolderVerbCommand(const std::wstring& exe) { return L"\"" + exe + L"\" --open \"%1\""; }

bool IsBrumaFolderVerb(const std::wstring& command) {
    std::wstring lower;
    for (const wchar_t c : command) lower += static_cast<wchar_t>(std::towlower(c));
    return lower.find(L"bruma.exe\" --open ") != std::wstring::npos;
}

std::wstring ExpandVerbCommand(const std::wstring& command, const std::wstring& path) {
    std::wstring out;
    for (std::size_t i = 0; i < command.size(); ++i) {
        if (command[i] != L'%' || i + 1 >= command.size()) {
            out += command[i];
            continue;
        }
        const wchar_t next = command[i + 1];
        if (next == L'1' || next == L'L' || next == L'l' || next == L'V' || next == L'v') out += path;
        if (next == L'%') out += L'%';
        if (next == L'1' || next == L'L' || next == L'l' || next == L'V' || next == L'v' || next == L'*' || next == L'%' ||
            (next >= L'2' && next <= L'9')) {
            ++i;
        } else {
            out += command[i];
        }
    }
    return out;
}

} // namespace bruma::core
