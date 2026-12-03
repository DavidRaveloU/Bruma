#include "check.h"

#include "core/folder_verb.h"

using namespace bruma::core;

void RunFolderVerbTests() {
    // The verb Bruma registers is recognised, and nothing else is.
    const std::wstring ours = FolderVerbCommand(L"C:\\Apps\\Bruma\\Bruma.exe");
    CHECK(ours == L"\"C:\\Apps\\Bruma\\Bruma.exe\" --open \"%1\"");
    CHECK(IsBrumaFolderVerb(ours));
    CHECK(!IsBrumaFolderVerb(L"\"C:\\Users\\David\\AppData\\Local\\Voidstar\\FilePilot\\FPilot.exe\" \"%1\""));
    CHECK(!IsBrumaFolderVerb(L""));

    // The replaced handler is run with the folder in place of its placeholders.
    CHECK(ExpandVerbCommand(L"\"C:\\FP\\FPilot.exe\" \"%1\"", L"D:\\Music") == L"\"C:\\FP\\FPilot.exe\" \"D:\\Music\"");
    CHECK(ExpandVerbCommand(L"explorer.exe %L", L"D:\\Music") == L"explorer.exe D:\\Music");
    CHECK(ExpandVerbCommand(L"app.exe /x %2 %* \"%V\"", L"E:\\") == L"app.exe /x   \"E:\\\"");
    CHECK(ExpandVerbCommand(L"100%% sure %1", L"F:\\a") == L"100% sure F:\\a");
    CHECK(ExpandVerbCommand(L"no placeholders", L"F:\\a") == L"no placeholders");
    CHECK(ExpandVerbCommand(L"trailing %", L"F:\\a") == L"trailing %");
}
