#include "check.h"
#include "shell/panel_host.h"

namespace {

using bruma::shell::Panel;
using bruma::shell::PanelHost;
using bruma::shell::Slot;

class FakePanel : public Panel {
public:
    bool Show(float, const RECT&, const RECT&) override {
        shown = true;
        ++shows;
        return true;
    }
    void Hide() override { shown = false; }
    bool Visible() const override { return shown; }
    HWND Handle() const override { return nullptr; }
    void Tick() override { ++ticks; }
    bool OnScreen() const override { return shown; }

    bool shown = false;
    int shows = 0;
    int ticks = 0;
};

struct Fixture {
    FakePanel volume;
    FakePanel network;
    FakePanel bluetooth;
    PanelHost host;
    RECT rect{};

    Fixture() {
        host.Register(Slot::Volume, volume);
        host.Register(Slot::Network, network);
        host.Register(Slot::Bluetooth, bluetooth);
    }

    // A full click on `slot`, as the bar window delivers it.
    bool Click(Slot slot) {
        host.OnMouseActivate();
        host.OnPress(slot);
        return host.OnRelease(slot, 96.0f, rect, rect);
    }
};

} // namespace

void RunPanelHostTests() {
    {
        Fixture f;
        CHECK(f.host.Has(Slot::Volume));
        CHECK(!f.host.Has(Slot::Mic));
        CHECK(!f.host.Has(Slot::None));
        CHECK(f.host.Open() == Slot::None);
    }
    {
        // A click opens the panel, a second click closes it.
        Fixture f;
        CHECK(f.Click(Slot::Network));
        CHECK(f.network.shown);
        CHECK(f.host.Open() == Slot::Network);
        CHECK(f.Click(Slot::Network));
        CHECK(!f.network.shown);
        CHECK(f.network.shows == 1);
    }
    {
        // Only one panel at a time.
        Fixture f;
        f.Click(Slot::Volume);
        f.Click(Slot::Bluetooth);
        CHECK(!f.volume.shown);
        CHECK(f.bluetooth.shown);
        CHECK(f.host.Open() == Slot::Bluetooth);
    }
    {
        // The activation that precedes the click hides the panel first; the click
        // must still close it instead of reopening it.
        Fixture f;
        f.Click(Slot::Volume);
        f.host.OnMouseActivate();
        f.volume.Hide();
        f.host.OnPress(Slot::Volume);
        CHECK(f.host.OnRelease(Slot::Volume, 96.0f, f.rect, f.rect));
        CHECK(!f.volume.shown);
        CHECK(f.volume.shows == 1);
    }
    {
        // Windows may skip WM_LBUTTONDOWN on an already-active bar: the release
        // alone still toggles.
        Fixture f;
        f.Click(Slot::Network);
        f.host.OnMouseActivate();
        CHECK(f.host.OnRelease(Slot::Network, 96.0f, f.rect, f.rect));
        CHECK(!f.network.shown);
    }
    {
        // Pressing one slot and releasing on another does not close the first.
        Fixture f;
        f.Click(Slot::Volume);
        f.host.OnMouseActivate();
        f.host.OnPress(Slot::Volume);
        f.host.OnRelease(Slot::Network, 96.0f, f.rect, f.rect);
        CHECK(f.network.shown);
        CHECK(!f.volume.shown);
    }
    {
        // A slot without a panel is left to the caller, and opens nothing.
        Fixture f;
        CHECK(!f.Click(Slot::Mic));
        CHECK(!f.Click(Slot::None));
        CHECK(f.host.Open() == Slot::None);
    }
    {
        Fixture f;
        f.Click(Slot::Volume);
        f.host.HideAll();
        CHECK(f.host.Open() == Slot::None);
        f.host.Tick();
        CHECK(f.volume.ticks == 1 && f.network.ticks == 1 && f.bluetooth.ticks == 1);
    }
}
