#include "check.h"
#include "core/window_menu.h"

using bruma::core::WindowAction;
using bruma::core::WindowMenu;
using bruma::core::WindowTraits;

void RunWindowMenuTests() {
    using Actions = std::vector<WindowAction>;

    // An ordinary window: minimize, maximize, close.
    CHECK(WindowMenu({true, true, false}) ==
          (Actions{WindowAction::Minimize, WindowAction::Maximize, WindowAction::Close}));

    // Maximized: Restore replaces Maximize.
    CHECK(WindowMenu({true, true, true}) ==
          (Actions{WindowAction::Minimize, WindowAction::Restore, WindowAction::Close}));

    // A window without a maximize button (a dialog) cannot be maximized.
    CHECK(WindowMenu({true, false, false}) == (Actions{WindowAction::Minimize, WindowAction::Close}));

    // Without either button, Close is all that is left, and it is never missing.
    CHECK(WindowMenu({false, false, false}) == (Actions{WindowAction::Close}));

    // A maximized window can always be restored, even if the style lost its button.
    CHECK(WindowMenu({false, false, true}) == (Actions{WindowAction::Restore, WindowAction::Close}));
}
