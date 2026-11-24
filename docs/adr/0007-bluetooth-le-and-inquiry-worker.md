# ADR 0007 — Bluetooth LE devices, and an inquiry that does not own the UI thread

Status: accepted, 2026-11-24
Context: `odd/tasks/bruma-bar.md` **S33**, tasks **T32**/**T33**; ADR 0006 for the pairing worker.

## What happened

The Bluetooth panel was built and verified without hardware. The first machine with a device had
an **Xbox Wireless Controller** connected, and the panel said, with the log to prove it:

```
bluetooth: adapter on, 0 paired device(s)
```

Three separate facts were behind that line, and each one was measured before it was believed.

### 1. A selector answers for one radio only

`BluetoothDevice::GetDeviceSelectorFromPairingState(true)` expands to

```
System.Devices.DevObjectType:=5 AND
System.Devices.Aep.ProtocolId:="{E0CBF06C-CD8B-4647-BB8A-263B43F0F974}" AND ...
```

That GUID is the **classic (BR/EDR)** protocol. LE devices live under
`{BB7BB05E-5972-42B5-94FC-76EAA7084D49}` and are only reachable through
`BluetoothLEDevice::GetDeviceSelectorFromPairingState`. Asking the classic question on this machine
returned 0 devices; the LE question returned the controller:

```
BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb   "Xbox Wireless Controller"
```

So every enumeration now asks both, and the connection state is read with the matching object
(`BluetoothLEDevice::ConnectionStatus` for LE, `BluetoothDevice::ConnectionStatus` otherwise).

### 2. `IsPaired` lies for a connected pad

`DeviceInformation.Pairing().IsPaired()` answered **false** for that controller while it was
connected and usable. Trusting it would have painted a live pad as "unpaired". A live link is proof
of a pairing, so the row's flag is `IsPaired() || connected` (`core::IsPairedState`, tested).

### 3. One device, two ids

A dual-mode device (headset, most modern peripherals) is enumerated by **both** families with two
different ids that only share the Bluetooth address. Asking twice therefore produced two rows for
one device. Identity is now the address: `core::DeviceKeyFromId` reads the trailing
`xx:xx:xx:xx:xx:xx` and normalizes it; ids whose tail is not an address keep themselves as their
key, so two devices are never merged on a guess. `NormalizeDevices` collapses by that key and
merges the readings (a link or a pairing seen by either radio counts), and `core::ContainsDevice`
lets the scan drop devices the paired list already shows.

### 4. A scan is a 30-second call

The existing scan ran `FindAllAsync` on the UI thread. Timed on this machine:

```
nearby, classic (the old scan)   30013 ms
nearby, LE                       30015 ms
paired, classic                     16 ms
paired, LE                           6 ms
```

`System.Devices.Aep.Bluetooth.IssueInquiry:=True` means Windows performs an inquiry, and an inquiry
is bounded by the Bluetooth spec's ~30 s window. The old code froze the bar for 30 s; asking twice
would have made it a minute. Observed: `Get-Process Bruma` reported `Responding=False` and the bar's
clock stopped while the panel was stuck on "Searching for devices.".

## Decision

- **Enumerate both Bluetooth families** everywhere a device list is built (paired list, scan,
  watchers). One watcher per family, for the same reason: a watcher only reports changes for the
  protocol it was created for.
- **Keep the business rules in `core`** so they are testable without a radio: `DeviceKeyFromId`,
  `IsPairedState`, `IsPairCandidate`, `ContainsDevice`, and the merge inside `NormalizeDevices`.
  `platform::Bluetooth` only translates Windows into those rules.
- **Only the cheap reads stay on the UI thread.** The paired list costs 22 ms and runs in `Poll()`.
  The inquiry moves to a worker thread and communicates through a shared `ScanSignal`
  (`running`, `finished`, `result`, `generation`), exactly like the pairing `OpSignal` in ADR 0006:
  - `StartScan()` refuses while one is in flight, copies the paired list first (the worker must not
    read state the UI thread rewrites), and detaches on `Shutdown`, where the generation bump makes
    a late answer nobody's.
  - `Poll()` folds a finished result into `discovered_` on the UI thread, so the list the panel
    draws has one writer.
  - The panel keeps showing "Searching for devices." with its spinner while an inquiry is open,
    and repaints when the result lands; the bar never blocks.

## Consequences

- Nearby devices take up to a minute to appear (two inquiries, one per family). The old behaviour
  was the same wall-clock wait, hidden inside a frozen window: the spinner is now truthful.
- A scan started while the radio is on and finished after it was switched off is discarded by a
  generation bump, so stale rows cannot appear over a dead adapter.
- `platform::Bluetooth` got a second worker thread and a second kind of shared state block. It is
  the same shape as the first on purpose; a third asynchronous Windows call should reuse it rather
  than invent another pattern.
- Removal of an LE device remains unverified: `UnpairAsync` on a device Windows calls
  `IsPaired == false` is expected to answer `NotPaired`, which the panel would render as
  "Pairing failed; try again". See HANDOFF §4 item 11.
