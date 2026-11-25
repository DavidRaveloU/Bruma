# ADR 0009 - A list that comes back with the radio, and a menu that kept the mouse

Status: accepted, 2026-11-24
Context: `odd/tasks/bruma-bar.md` **S33**, task **T35**; ADR 0007 and 0008 for the workers
this builds on.

## What the user reported

Two sentences, with an Xbox Wireless Controller paired:

1. "If I switch the radio off and on while something is paired it takes about five seconds
   for the device to appear in the list. It reconnects at once — it is the list that lags."
2. "If I remove a device and then, without closing the panel, try the switch or *Pair new
   device*, nothing works. It is as if the window were blocked. Closing the Bluetooth panel
   and reopening it fixes everything."

Different parts of the stack, different causes. Both were measured before anything was
changed; neither was in the pairing protocol.

## 1. The list after a radio cycle

`tools/bt_probe radio` (new, see below) cycles the adapter at the bar's own 250 ms cadence
and times the paired row's return:

| read | before | after |
|---|---|---|
| `SetAdapterOn(false)` → adapter off | 1.2 s | 1.2 s |
| `SetAdapterOn(true)` → adapter on | 0.9 s | 0.9 s |
| first paired row back **after the switch answered** | **10.5 s** (12.7 s from the click) | **0.8–1.6 s** |

Two independent faults sat under it, and each one alone is enough to explain the plateau.

**a) The dirty flag was consumed by the read that could not succeed.** `SetAdapterOn` marked
the model dirty, the next poll read the list — and Windows had not re-enumerated the
pairings yet, so it answered with zero devices. That read consumed the only reason to read
again, and the next read was the periodic backstop: forty polls, ten seconds of bar timer.

**b) The watcher does not survive the radio.** Windows answers `Stopped` for both device
watchers one poll after the adapter goes off, and the shell listened for that event only to
queue a null id. Nothing restarted them, so after a radio cycle every change — a device
connecting, a pairing made in Windows — waited for the backstop as well.

The panel was not waiting on the controller at all: measured with a temporary watcher log,
the controller was back in Windows 750 ms after the switch and the panel heard nothing.

Fixes:

- `core::ListRefresh` owns the cadence, with tests: an event reads at once, a radio that
  just came back is read on **every** poll for `kSettlePolls` polls, and the backstop
  (`kPollsBetweenRescans`) covers a watcher that stopped. The settle window is bounded so a
  machine with nothing paired does not enumerate Windows forever, and it is a duration, not
  a number of reads, so a chatty device cannot stretch it.
- `platform::Bluetooth::NoteAdapter` is now the one place an adapter reading is applied —
  `SetAdapterOn` (which reads back at once) and `Poll` (which notices a radio moved from
  Windows) both go through it. An `Off`/`Unavailable` → `On` transition starts the settle
  window and calls `RestartWatcher`.

Log line added for the next reader:

```
bluetooth: adapter on again; watchers restarted, reading until the list settles
```

## 2. The panel that looked blocked after a removal

The removal itself was never the problem (ADR 0008 verified it). The *context menu* was.

The menu is a `WS_EX_NOACTIVATE` popup that takes the mouse capture on press and hides
itself on release, and `ShowWindow(SW_HIDE)` **does not release that capture**. Measured
twice, first in isolation and then in the real panel:

```
# standalone: host + menu, SetCapture(menu), then hide it
after SetCapture(menu): GetCapture()=...3D06A4 (menu=...3D06A4)
after ShowWindow(menu, SW_HIDE): GetCapture()=...3D06A4 STILL THE HIDDEN MENU

# the real panel, driven with posted messages (no pairing touched)
probe: menu visible now=0
probe: capture window 0000000000025058 class="BrumaBluetoothMenu" visible=0
```

Every mouse message then goes to a window nobody can see: the switch, *Pair new device*,
the rows and the hover are all dead, and the panel looks frozen. Clicking the bar activates
it, which is what releases the capture — which is exactly why closing the panel and
reopening it "fixed" it.

The fix is one line in each panel's `CloseMenu` (Bluetooth and Wi-Fi — the Wi-Fi menu takes
the capture the same way, so it had the same latent bug):

```cpp
if (menu_ && GetCapture() == menu_) ReleaseCapture();
```

It sits before the `menuOpen_` guard on purpose: dismissing *any* menu must never leave the
capture behind, whatever state the bookkeeping thinks it is in.

Verified with the same probe against the fixed build:

```
probe: menu visible now=0
probe: capture window 0000000000000000 class="" visible=-1
```

## Consequences

- A radio cycle costs about a second of extra enumerations (12 polls of a ~15 ms read) and
  the row is back in under two seconds instead of ten.
- The watchers now come back with the radio, so changes after a cycle are pushed again
  instead of waiting for the backstop.
- A panel that opened a context menu is interactive the moment the menu closes. This was
  the *only* thing that ever made the panel look blocked; the state machine never was.
- `tools/bt_probe radio` stays: it is the only way to time this path without a mouse, the
  same reason the tool exists for pairing and removal.

## What is still unverified by hand

The panel-level fix was proven by reading the capture window before and after, not by a
human clicking. The user's own two-click test (right click a row, *Remove device*, then the
switch) is the last step, and it needs their hands on the mouse.
