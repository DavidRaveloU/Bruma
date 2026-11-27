#include "check.h"

#include "core/taskbar_state.h"

using namespace bruma::core;

void RunTaskbarStateTests() {
    // Round trip, every combination of "touched" and "untouched".
    for (const int autohide : {TaskbarState::kUntouched, 0, 1, 3}) {
        for (const int monitors : {TaskbarState::kUntouched, TaskbarState::kAbsent, 0, 1}) {
            TaskbarState in;
            in.autohide = autohide;
            in.monitors = monitors;
            const TaskbarState out = ParseTaskbarState(FormatTaskbarState(in));
            CHECK(out.autohide == autohide && out.monitors == monitors);
            CHECK(out.Changed() == (autohide != TaskbarState::kUntouched || monitors != TaskbarState::kUntouched));
        }
    }
    // A missing, empty or damaged file restores nothing.
    CHECK(!ParseTaskbarState("").Changed());
    CHECK(!ParseTaskbarState("garbage").Changed());
    CHECK(!ParseTaskbarState("autohide=\nmonitors=x\n").Changed());
    CHECK(!ParseTaskbarState("autohide=-7\nmonitors=99999999\n").Changed());
    CHECK(!ParseTaskbarState("autohide=3x\n").Changed());
    CHECK(!ParseTaskbarState("autohide=-1\n").Changed()); // flags are never "absent"
    CHECK(ParseTaskbarState("monitors=-1\n").monitors == TaskbarState::kAbsent);
    // Windows line endings and a field order that changed still read.
    CHECK(ParseTaskbarState("monitors=1\r\nautohide=3\r\n").autohide == 3);
    CHECK(ParseTaskbarState("monitors=1\r\nautohide=3\r\n").monitors == 1);
    // The taskbar windows, and only those.
    CHECK(IsExplorerTaskbarClass(L"Shell_TrayWnd"));
    CHECK(IsExplorerTaskbarClass(L"Shell_SecondaryTrayWnd"));
    CHECK(!IsExplorerTaskbarClass(L"BrumaBar"));
    CHECK(!IsExplorerTaskbarClass(L"Shell_TrayWnd2"));
    CHECK(!IsExplorerTaskbarClass(nullptr));
}
