#include "check.h"

#include "core/dock_model.h"

using namespace bruma::core;

namespace {

DockWindow Window(unsigned long long handle, const wchar_t* exe, const wchar_t* packaged = L"", bool active = false) {
    DockWindow window;
    window.handle = handle;
    window.exePath = exe;
    window.packaged = packaged;
    window.active = active;
    return window;
}

} // namespace

void RunDockModelTests() {
    // Entries and labels.
    CHECK(EntryOf(Window(1, L"C:\\Apps\\Code.exe")) == L"C:\\Apps\\Code.exe");
    CHECK(EntryOf(Window(1, L"C:\\Windows\\ApplicationFrameHost.exe", L"Microsoft.WindowsTerminal_8wekyb3d8bbwe!App")) ==
          L"shell:AppsFolder\\Microsoft.WindowsTerminal_8wekyb3d8bbwe!App");
    CHECK(LabelOf(L"C:\\Apps\\Code.exe") == L"Code");
    CHECK(LabelOf(L"C:\\Apps\\tool.EXE") == L"tool");
    CHECK(LabelOf(L"shell:AppsFolder\\Microsoft.WindowsTerminal_8wekyb3d8bbwe!App") == L"WindowsTerminal");
    CHECK(SameEntry(L"C:\\Apps\\Code.exe", L"c:\\apps\\CODE.exe"));
    CHECK(!SameEntry(L"", L""));

    // Pinned first, in order; running unpinned after, in the order they were first seen.
    std::vector<std::wstring> order;
    const std::vector<std::wstring> pins = {L"C:\\a\\One.exe", L"C:\\a\\Two.exe"};
    std::vector<DockWindow> windows = {Window(10, L"C:\\a\\Three.exe"), Window(11, L"c:\\a\\two.exe", L"", true),
                                       Window(12, L"C:\\a\\Four.exe"), Window(13, L"C:\\a\\Three.exe")};
    std::vector<DockItem> items = BuildDockItems(pins, windows, order);
    CHECK(items.size() == 4);
    CHECK(items[0].entry == L"C:\\a\\One.exe" && items[0].pinned && !items[0].running());
    CHECK(items[1].entry == L"C:\\a\\Two.exe" && items[1].pinned && items[1].running() && items[1].active);
    CHECK(items[1].windows.size() == 1 && items[1].windows[0] == 11);
    CHECK(items[2].entry == L"C:\\a\\Three.exe" && !items[2].pinned && items[2].windows.size() == 2);
    CHECK(items[2].windows[0] == 10 && items[2].windows[1] == 13);
    CHECK(items[3].entry == L"C:\\a\\Four.exe");

    // Switching windows (a different z-order) does not shuffle the unpinned icons.
    windows = {Window(12, L"C:\\a\\Four.exe", L"", true), Window(10, L"C:\\a\\Three.exe"), Window(13, L"C:\\a\\Three.exe")};
    items = BuildDockItems(pins, windows, order);
    CHECK(items.size() == 4 && items[2].entry == L"C:\\a\\Three.exe" && items[3].entry == L"C:\\a\\Four.exe");
    CHECK(items[3].active && !items[2].active);

    // An app that closes leaves; one that opens goes to the end; reopening goes to the end too.
    windows = {Window(12, L"C:\\a\\Four.exe"), Window(20, L"C:\\a\\Five.exe")};
    items = BuildDockItems(pins, windows, order);
    CHECK(items.size() == 4 && items[2].entry == L"C:\\a\\Four.exe" && items[3].entry == L"C:\\a\\Five.exe");
    windows = {Window(20, L"C:\\a\\Five.exe"), Window(30, L"C:\\a\\Three.exe")};
    items = BuildDockItems(pins, windows, order);
    CHECK(items.size() == 4 && items[2].entry == L"C:\\a\\Five.exe" && items[3].entry == L"C:\\a\\Three.exe");

    // No windows: only the pins. A window with no entry is ignored.
    items = BuildDockItems(pins, {Window(1, L"")}, order);
    CHECK(items.size() == 2 && !items[0].running() && order.empty());
    items = BuildDockItems({}, {}, order);
    CHECK(items.empty());

    // A packaged app's window matches its pinned AUMID.
    order.clear();
    const std::wstring terminal = L"shell:AppsFolder\\Microsoft.WindowsTerminal_8wekyb3d8bbwe!App";
    items = BuildDockItems({terminal}, {Window(5, L"C:\\Windows\\System32\\ApplicationFrameHost.exe", L"Microsoft.WindowsTerminal_8wekyb3d8bbwe!App")}, order);
    CHECK(items.size() == 1 && items[0].pinned && items[0].running());

    // Saving the pins: round trip, no duplicates, no blanks, a cap.
    CHECK(FormatDockPins(pins) == "C:\\a\\One.exe|C:\\a\\Two.exe");
    CHECK(ParseDockPins(FormatDockPins(pins)) == pins);
    CHECK(ParseDockPins("").empty());
    CHECK(ParseDockPins("||C:\\a\\One.exe||c:\\a\\one.EXE|").size() == 1);
    CHECK(FormatDockPins({L"a", L"A", L"", L"b|c", L"d"}) == "a|d");
    {
        std::vector<std::wstring> many;
        for (int i = 0; i < 40; ++i) many.push_back(L"C:\\p\\" + std::to_wstring(i) + L".exe");
        CHECK(ParseDockPins(FormatDockPins(many)).size() == kMaxDockPins);
        CHECK(TogglePin(ParseDockPins(FormatDockPins(many)), L"C:\\p\\new.exe").size() == kMaxDockPins);
    }
    const std::string unicode = FormatDockPins({L"C:\\Apps\\Caf\u00e9.exe"});
    CHECK(ParseDockPins(unicode)[0] == L"C:\\Apps\\Caf\u00e9.exe");

    // Pin and unpin.
    {
        const std::vector<std::wstring> abc = {L"a", L"b", L"c", L"d"};
        CHECK((MovePin(abc, 0, 2) == std::vector<std::wstring>{L"b", L"c", L"a", L"d"}));
        CHECK((MovePin(abc, 3, 1) == std::vector<std::wstring>{L"a", L"d", L"b", L"c"}));
        CHECK(MovePin(abc, 1, 1) == abc && MovePin(abc, -1, 2) == abc && MovePin(abc, 0, 4) == abc);
    }
    CHECK(TogglePin(pins, L"C:\\a\\New.exe").size() == 3);
    CHECK(TogglePin(pins, L"c:\\a\\one.exe").size() == 1);
    CHECK(TogglePin({}, L"").empty());

    // A click: launch, bring forward, put away, or cycle.
    DockItem item;
    CHECK(ClickAction(item) == DockClick::Launch);
    item.windows = {1};
    CHECK(ClickAction(item) == DockClick::Activate);
    item.active = true;
    CHECK(ClickAction(item) == DockClick::Minimise);
    item.windows = {1, 2};
    CHECK(ClickAction(item) == DockClick::Cycle);
}
