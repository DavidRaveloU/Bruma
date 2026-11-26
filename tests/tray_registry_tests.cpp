#include "check.h"
#include "core/tray_registry.h"

using bruma::core::TrayId;
using bruma::core::TrayMessage;
using bruma::core::TrayRegistry;
using bruma::core::TrayStableName;
using bruma::core::TrayUpdate;

namespace {

TrayUpdate Icon(std::uintptr_t window, unsigned id, std::uintptr_t icon, const wchar_t* tip) {
    TrayUpdate update;
    update.id.window = window;
    update.id.id = id;
    update.hasIcon = true;
    update.icon = icon;
    update.hasTip = true;
    update.tip = tip;
    update.hasCallback = true;
    update.callback = 0x400;
    return update;
}

} // namespace

void RunTrayRegistryTests() {
    {
        // Add puts an icon in, in arrival order.
        TrayRegistry registry;
        const auto first = registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"One"));
        const auto second = registry.Notify(TrayMessage::Add, Icon(20, 1, 200, L"Two"));
        CHECK(first.ok && first.changed && second.ok && second.changed);
        CHECK(registry.Icons().size() == 2);
        CHECK(registry.Icons()[0].tip == L"One");
        CHECK(registry.Icons()[1].tip == L"Two");
        CHECK(registry.Icons()[0].callback == 0x400);
    }
    {
        // The same window with another id is another icon; the same pair is the same icon.
        TrayRegistry registry;
        registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"A"));
        registry.Notify(TrayMessage::Add, Icon(10, 2, 101, L"B"));
        CHECK(registry.Icons().size() == 2);
        // Adding an icon it already has (after TaskbarCreated) updates, never duplicates.
        const auto again = registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"A"));
        CHECK(again.ok && !again.changed);
        CHECK(registry.Icons().size() == 2);
    }
    {
        // Modify changes what differs and says what the caller must destroy.
        TrayRegistry registry;
        registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"Old"));
        const auto same = registry.Notify(TrayMessage::Modify, Icon(10, 1, 100, L"Old"));
        CHECK(same.ok && !same.changed && same.release.empty());

        const auto changed = registry.Notify(TrayMessage::Modify, Icon(10, 1, 101, L"New"));
        CHECK(changed.ok && changed.changed);
        CHECK(changed.release.size() == 1 && changed.release[0] == 100);
        CHECK(registry.Icons()[0].icon == 101);
        CHECK(registry.Icons()[0].tip == L"New");
        // An update that sets nothing leaves the rest alone.
        TrayUpdate bare;
        bare.id.window = 10;
        bare.id.id = 1;
        CHECK(registry.Notify(TrayMessage::Modify, bare).ok);
        CHECK(registry.Icons()[0].tip == L"New");
    }
    {
        // Modifying or deleting what was never added is refused, and adds nothing.
        TrayRegistry registry;
        CHECK(!registry.Notify(TrayMessage::Modify, Icon(1, 1, 1, L"x")).ok);
        CHECK(!registry.Notify(TrayMessage::Delete, Icon(1, 1, 1, L"x")).ok);
        CHECK(!registry.Notify(TrayMessage::SetVersion, Icon(1, 1, 1, L"x")).ok);
        CHECK(registry.Icons().empty());
    }
    {
        // Delete removes the icon and hands back its handle.
        TrayRegistry registry;
        registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"A"));
        registry.Notify(TrayMessage::Add, Icon(20, 1, 200, L"B"));
        const auto removed = registry.Notify(TrayMessage::Delete, Icon(10, 1, 0, L""));
        CHECK(removed.ok && removed.changed);
        CHECK(removed.release.size() == 1 && removed.release[0] == 100);
        CHECK(registry.Icons().size() == 1 && registry.Icons()[0].tip == L"B");
    }
    {
        // An icon the app hides is kept, flagged, so showing it again is not a new add.
        TrayRegistry registry;
        registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"A"));
        TrayUpdate hide;
        hide.id.window = 10;
        hide.id.id = 1;
        hide.hasHidden = true;
        hide.hidden = true;
        CHECK(registry.Notify(TrayMessage::Modify, hide).changed);
        CHECK(registry.Icons()[0].hidden);
        hide.hidden = false;
        CHECK(registry.Notify(TrayMessage::Modify, hide).changed);
        CHECK(!registry.Icons()[0].hidden);
    }
    {
        // A GUID names an icon across window changes; without one, window and id do.
        TrayRegistry registry;
        TrayUpdate first = Icon(10, 1, 100, L"A");
        first.id.guid[0] = 0x82;
        first.id.guid[1] = 0xAE;
        registry.Notify(TrayMessage::Add, first);

        TrayUpdate moved = Icon(99, 7, 101, L"A2"); // another window, another id, same GUID
        moved.id.guid = first.id.guid;
        CHECK(registry.Notify(TrayMessage::Modify, moved).ok);
        CHECK(registry.Icons().size() == 1);
        CHECK(registry.Icons()[0].tip == L"A2");

        TrayUpdate other = Icon(10, 1, 102, L"B");
        other.id.guid[0] = 0x01; // a different GUID is a different icon
        registry.Notify(TrayMessage::Add, other);
        CHECK(registry.Icons().size() == 2);
    }
    {
        // SetVersion changes nothing the bar shows.
        TrayRegistry registry;
        registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"A"));
        TrayUpdate version;
        version.id.window = 10;
        version.id.id = 1;
        version.version = 4;
        const auto result = registry.Notify(TrayMessage::SetVersion, version);
        CHECK(result.ok && !result.changed);
        CHECK(registry.Icons()[0].version == 4);
    }
    {
        // An app that crashed never says NIM_DELETE; its icon goes when its window does.
        TrayRegistry registry;
        registry.Notify(TrayMessage::Add, Icon(10, 1, 100, L"Alive"));
        registry.Notify(TrayMessage::Add, Icon(20, 1, 200, L"Dead"));
        const auto released = registry.Prune([](std::uintptr_t window) { return window == 10; });
        CHECK(registry.Icons().size() == 1 && registry.Icons()[0].tip == L"Alive");
        CHECK(released.size() == 1 && released[0] == 200);
    }
    {
        // The name used to remember a choice ignores what changes (a value after the colon).
        CHECK(TrayStableName(L"Volume: 40%", L"Prog") == L"Volume");
        CHECK(TrayStableName(L"Dropbox\r\nUp to date", L"Prog") == L"Dropbox");
        CHECK(TrayStableName(L"  Spaced  ", L"Prog") == L"Spaced");
        CHECK(TrayStableName(L"", L"Discord") == L"Discord");
        CHECK(TrayStableName(L": only a value", L"Discord") == L"Discord");
    }
}
