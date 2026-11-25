# ADR 0011 - Notifications, Do Not Disturb, brightness and output selection

Status: accepted, 2026-11-25
Context: `odd/tasks/bruma-bar.md` S18 (T37-T40); ADR 0010 (panel host and Control Center).

## Notifications

1. **They can be read without packaging.** `UserNotificationListener` works from an
   unpackaged exe (measured with `tools/notif_probe`). The earlier assumption that it
   needed MSIX was wrong. It gives text, app name, AUMID, id and time, and nothing else:
   no buttons, actions or launch arguments.
2. **Polling, not events.** `NotificationChanged` was unreliable, so a worker polls every
   400 ms and publishes only when the list changed (`platform::Notifications`).
3. **Dismissing is per id.** `ClearNotifications()` left the list intact when tried from
   this process, so "Clear all" removes each id. `core::DismissedFilter` hides ids already
   dismissed until Windows stops listing them, so a stale read cannot bring one back.
4. **Bruma draws its own banner** (`shell::ToastBanner`) and silences Windows' own:
   `ShowBanner=0` per app under `HKCU\...\Notifications\Settings\<AUMID>`, plus window
   hooks that move the shell's banner off screen for apps that have no key yet (the key
   only exists after an app's first toast). The notification still reaches the Action
   Center and the listener.
5. **Everything changed is restored**: on shutdown, and after a crash from
   `%LOCALAPPDATA%\Bruma\banner-state.txt`. If Bruma is killed, Windows' banners stay
   hidden until the next start.
6. **Clicking a banner opens the source app, not the content.** The listener exposes no
   launch arguments, so `IApplicationActivationManager` can only start the app.

## Do Not Disturb

Windows has no public API for it, so it is a Bruma-owned flag on the banner: no toast,
history kept. Hiding a banner does not silence its sound, so while it is on the global
`NOC_GLOBAL_SETTING_ALLOW_NOTIFICATION_SOUND` value is set to 0 (verified on this setup)
and put back afterwards, only if it was Bruma that changed it. The flag is not persisted:
that waits for the settings store (`%APPDATA%\Bruma`).

## Brightness

`platform::Brightness` tries WMI first (internal laptop panel), then DDC/CI through dxva2
(external monitor), on a worker with coalesced writes. It controls the primary display
only, never goes below 5%, and the module is hidden when nothing answers. Only DDC/CI has
run against hardware; the WMI path follows the documented API and has not run on a laptop.

## Audio output

The volume panel lists the active playback devices and marks the default with the accent
dot the Bluetooth list uses. The Control Center's volume slider has a chevron that hands
over to it. The default is changed through `IPolicyConfig`, which Microsoft does not
document: it has worked for years but may break in an update. `Audio` also follows the
default device when it changes elsewhere. Changing the device itself has not been tested
here, because this machine has a single output.

## Consequences

- The shell no longer needs a package identity for any of this.
- Four things are unverified on real hardware: the WMI brightness path, an actual output
  switch, a machine where notification access is `Unspecified`, and a laptop.
