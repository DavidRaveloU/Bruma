#pragma once
#include <vector>

namespace bruma::core {

enum class PowerAction { Lock, Sleep, Hibernate, Restart, ShutDown, SignOut };

// True when the action can lose unsaved work or ends the session, so the menu asks
// before doing it. Locking and sleeping lose nothing and run at once.
bool NeedsConfirmation(PowerAction action);

// The actions to offer, in display order, the most destructive last. Hibernate is
// only offered when the machine can do it.
std::vector<PowerAction> PowerMenu(bool hibernateAvailable);

} // namespace bruma::core
