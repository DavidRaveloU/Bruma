#include "core/window_menu.h"

namespace bruma::core {

std::vector<WindowAction> WindowMenu(const WindowTraits& traits) {
    std::vector<WindowAction> actions;
    if (traits.canMinimize) actions.push_back(WindowAction::Minimize);
    if (traits.maximized) {
        actions.push_back(WindowAction::Restore);
    } else if (traits.canMaximize) {
        actions.push_back(WindowAction::Maximize);
    }
    actions.push_back(WindowAction::Close);
    return actions;
}

} // namespace bruma::core
