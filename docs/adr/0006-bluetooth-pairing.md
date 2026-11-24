# ADR 0006 - Bluetooth pairing on a worker thread, and the panel's split

Status: accepted

## Context

S33 asks for a Bluetooth panel with three real actions: switch the radio, pair a new
device with visible progress and errors, and remove a pairing. All three go through
C++/WinRT:

| Operation | API |
|---|---|
| radio | `Windows.Devices.Radios.Radio::SetStateAsync` (already used for Wi-Fi) |
| nearby devices | `BluetoothDevice::GetDeviceSelectorFromPairingState(false)` + `DeviceInformation::FindAllAsync` |
| pair | `DeviceInformation::CreateFromIdAsync` then `DeviceInformationPairing::PairAsync` |
| remove | `DeviceInformation::CreateFromIdAsync` then `UnpairAsync` |

`PairAsync` takes seconds (authentication, service discovery) and there is no cancellation
token that means "stop waiting". Calling `.get()` on the UI thread freezes the bar and the
spinner never turns, which is exactly the "progress" S33 requires.

The alternative, `IAsyncOperation::Completed`, delivers on an SDK thread with no apartment
of its own and gives the panel no natural place to fold the result into its 250 ms tick.

## Decision

1. **Scan and list operations stay on the UI thread.** `FindAllAsync` over the unpaired
   selector returns Windows' cached view of nearby devices in milliseconds, the same cost
   class as `WlanGetAvailableNetworkList`, which the Wi-Fi panel already calls in a tick.
2. **Pair and unpair run on one worker thread**, owned by `platform::Bluetooth`. The thread
   initialises its own MTA with `winrt::init_apartment`, performs the operation, and writes
   the outcome into a `shared_ptr<OpSignal>` holding a mutex, a generation counter and the
   status. It touches no other member of `Bluetooth`.
3. **`Poll()` is the only place the result is folded in.** It joins a finished worker and
   re-reads the paired list when an attempt completed, so the pane never waits for the
   device watcher's next report.
4. **The panel is a thin renderer.** `core::PairingSession` owns every rule about what the
   body shows (which phases exist, when a late result is ignored, when a failure keeps the
   device for a retry); `ui::ComputeBluetoothPanelLayout` owns every rect;
   `platform::Bluetooth` owns Windows. The shell file paints and routes input.

## Consequences

- The bar stays responsive and the spinner is truthful: it is driven by wall time, never by
  how many frames arrived.
- `Shutdown()` can detach a running worker instead of blocking the process exit, because the
  worker holds a shared copy of the state and a generation bump invalidates its result. This
  is the reason the attempt state is not a plain member.
- One attempt at a time, across pair and unpair: `StartOperation` refuses while another runs.
  A second click cannot replace the device the running attempt belongs to.
- Pairing statuses are translated to `core::PairFailure` in the platform layer, because only
  it knows WinRT's enum. The panel owns the sentences; "denied" (nothing to retry) and "not
  ready" (keep it close) read differently on purpose.
- A device that leaves the range leaves the scan list: each scan replaces the previous
  result instead of merging into it.
