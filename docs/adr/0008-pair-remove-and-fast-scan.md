# ADR 0008 — Pairing that completes, removal that removes, and a scan that answers in 300 ms

Status: accepted, 2026-11-24
Context: `odd/tasks/bruma-bar.md` **S33**, tasks **T32**/**T33**; ADR 0006 and ADR 0007 for
the pairing worker and the inquiry worker this replaces.

## What the user reported

Three sentences, from someone with an Xbox Wireless Controller and a Windows that had already
detected it:

1. Removing a device does nothing.
2. "Search for devices" takes about thirty seconds to show the controller, so Windows' own
   pairing notification is faster than the shell.
3. Pairing from the shell fails.

Every one was reproduced below. Each had a different cause, and two of them were not in the
Bluetooth code at all: they were in what the panel believed about what Windows had said.

## 1. Removal: the status was a lie the panel believed

`UnpairAsync` answers `AlreadyUnpaired` for an association endpoint that does not hold the
pairing, and the old mapping turned `AlreadyUnpaired` into success. The panel then cleared its
status line and the row stayed.

Two more faults sat under it:

- The "paired" selector is not a paired filter. `GetDeviceSelectorFromPairingState(true)`
  expands to `(System.Devices.Aep.IsPaired:=True OR System.Devices.Aep.Bluetooth.IssueInquiry:=False)`,
  so it also answers with every device Windows has cached. Those rows were drawn as paired and
  survived a removal that had worked.
- A dual-mode device is two endpoints, and Windows keeps the pairing on whichever one it likes.
  Asking the one id on screen can only ever remove half a device.

Fixes: `core::IsPairedRow` / `core::KeepOnlyPaired` (the row's own reading decides what the list
shows), `core::UnpairTargets` (every endpoint of the same physical device, the clicked one first),
and `core::DecideRemoval` (a refusal outranks everything; otherwise Windows is asked again and a
device still listed is a removal that did not happen). The platform logs every endpoint it asks:

```
bluetooth: unpair BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb -> unpaired (0)
bluetooth: removal asked 1 endpoint(s); still paired: no
bluetooth: unpairing succeeded
```

Measured with `bt_probe unpair`: 1 paired row before, 0 after, 259 ms.

## 2. Pairing: no ceremony was registered

The old code called the parameterless `DeviceInformationPairing::PairAsync()`. That overload
registers no pairing ceremony, so every device that asks to be confirmed — which is exactly what a
controller in pairing mode does — answers `RequiredHandlerNotRegistered` (16), which the panel
showed as "Windows did not allow pairing this device". The user's own log had the evidence:

```
bluetooth: pairing failed
bluetooth: pairing failed
```

The fix is the documented custom-pairing shape: register `PairingRequested`, `Accept()` on
`DevicePairingKinds::ConfirmOnly`, and call
`Pairing().Custom().PairAsync(DevicePairingKinds::ConfirmOnly)`. The panel can complete only that
one ceremony, so that is the only one it registers; a device that wants a PIN or a code answers
`RequiredHandlerNotRegistered` and is now reported as `core::PairFailure::NeedsPin` ("This device
asks for a PIN; pair it in Windows Settings") instead of as a denial the user could retry forever.
A transient refusal (`NotReadyToPair`, `ConnectionRejected`, `OperationAlreadyInProgress`,
`RemoteDeviceHasAssociation`) is retried, bounded by `core::ShouldRetryPair` / `kPairAttempts`.

Measured with `bt_probe pair`:

```
bluetooth: pairing attempt 1 -> status 0 (paired), confirmed=yes
bluetooth: pairing succeeded
```

state=Succeeded in 1 439 ms, and the paired list went 0 → 1 row
(`Xbox Wireless Controller paired=1 connected=1`).

## 3. The scan: 30 s of inquiry, and one answer at the end

Measured on this machine, with the controller in pairing mode less than a metre away:

| read | wall clock |
|---|---|
| nearby, classic, `FindAllAsync` (the inquiry) | 30 016 ms |
| nearby, LE, `FindAllAsync` (the inquiry) | 30 015 ms |
| paired, classic | 38 ms |
| paired, LE | 11 ms |
| nearby, either family, `IssueInquiry:=False` | 40 ms / 11 ms, **0 devices** |
| `DeviceInformation` watcher over the inquiry selector | first row at **30 210 ms** |
| `BluetoothLEAdvertisementWatcher`, active scan | first advertisement at **165 ms**, name at 279 ms |
| `BluetoothLEDevice::FromBluetoothAddressAsync(advertised)` | 39 ms, gives the same AEP id |

Three things were believed before this and are false:

- **A watcher streams.** It does not, for association endpoints: `DeviceWatcher.Added` reported the
  controller only when the inquiry window closed.
- **The cache answers for a device Windows already detected.** It does not: with the controller
  advertising right now, and seconds after an inquiry had found it, `IsPaired:=False AND
  IssueInquiry:=False` still returned nothing, on both families.
- **The only fast path is the AEP store.** It is not: an LE advertisement carries the address, and
  `FromBluetoothAddressAsync` resolves that address to the very same
  `BluetoothLE#BluetoothLE<host>-<device>` id the inquiry would have produced, in 39 ms, with
  `CanPair == true`.

So a scan is now three reads, all off the UI thread, all folded into one list:

1. **The cached AEP read** (`core::WithoutInquiry` rewrites the selector's
   `OR Bluetooth.IssueInquiry:=True` into `AND ...:=False`). Cheap, sometimes useful, free when it
   is not.
2. **BLE advertisements**, drained by the scan thread every 150 ms and resolved to ids. This is
   what makes a row appear: **326 ms** measured through `platform::Bluetooth`.
3. **The AEP inquiry**, watched rather than waited on, for classic devices and for LE devices that
   do not advertise while unpaired. It still bounds the scan at its ~30 s window, and the rows
   found by either path are the same list.

`core::WithoutPaired` is applied when an answer lands, not when the scan starts: the paired list
moves while an inquiry runs, and a device paired from Windows' notification in the meantime must
not stay on offer.

`Bluetooth::StopScan` abandons a scan when the scan view closes; the panel calls it from `CancelScan`
and `Hide`, so the radio is not left searching for a panel nobody is looking at.

## Consequences

- The panel shows a row in about a third of a second and keeps saying "Searching for devices…"
  while the inquiry is still open, which is the truth: more may arrive.
- Classic (BR/EDR) devices still take the window. That is Windows' inquiry, and its own "Add a
  device" dialog pays the same price. Advertising is where the speed is.
- A device whose ceremony needs a PIN is not pairable from this panel and now says so. Adding a PIN
  field would be a feature, not a fix; it is not pretended here.
- `tools/bt_probe.cpp` exists because none of this can be verified without hardware, and the panel
  needs a mouse and a GPU. It drives `platform::Bluetooth` exactly as the bar does.
