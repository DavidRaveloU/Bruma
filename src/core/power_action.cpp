#include "core/power_action.h"

namespace bruma::core {

bool NeedsConfirmation(PowerAction action) {
    switch (action) {
    case PowerAction::Restart:
    case PowerAction::ShutDown:
    case PowerAction::SignOut:
        return true;
    case PowerAction::Lock:
    case PowerAction::Sleep:
    case PowerAction::Hibernate:
        break;
    }
    return false;
}

std::vector<PowerAction> PowerMenu(bool hibernateAvailable) {
    std::vector<PowerAction> menu{PowerAction::Lock, PowerAction::Sleep};
    if (hibernateAvailable) menu.push_back(PowerAction::Hibernate);
    menu.push_back(PowerAction::SignOut);
    menu.push_back(PowerAction::Restart);
    menu.push_back(PowerAction::ShutDown);
    return menu;
}

} // namespace bruma::core
