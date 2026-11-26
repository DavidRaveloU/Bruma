# ADR 0014: left zone, avatar, focused app and virtual desktops

Status: accepted

## Context

The left pill held a placeholder accent dot, the clipboard icon and two decorative
dots. S13 says the left zone is for workspaces. The clipboard belongs in the
dynamic island (centre), so the pill is rebuilt as: account avatar, name of the app
that has the focus, one dot per virtual desktop.

## Decisions

- **Layout.** `ComputeBarLayout` takes a `LeftSpec` (the measured width of the app
  name and the desktop count). The name gets the room left before the media block
  (or the clock) and is clipped or dropped before the avatar or the dots are.
  Tests sweep 320 to 4096 DIP with several specs.
- **App name.** From the executable's version data, cached per path: the product
  name, or the file description for Windows' own programs (they all share one
  product name), or the executable's name. Bruma's own windows never take the name.
- **Avatar.** The account picture comes from WinRT on a worker thread and is
  handed to the bar as pixels; initials stand in until it arrives.
- **Desktops, read.** The desktop list and the current one are read from
  `HKCU\...\Explorer\VirtualDesktops` on the bar's tick. No undocumented COM.
- **Desktops, switch.** Straight to the chosen desktop: a one-pixel window of
  Bruma's own is shown, moved to the target desktop with the documented
  `IVirtualDesktopManager::MoveWindowToDesktop`, and activated with
  `SwitchToThisWindow`; Windows then switches to that desktop in one transition.
  The shortcut Win+Ctrl+Left/Right, one press per desktop crossed, is the fallback.

## Rejected

- `IVirtualDesktopManagerInternal`: its layout changes between Windows builds. On
  build 26200 `GetCount` answered correctly but `GetDesktops` did not, and a
  further guess crashed Bruma with a stack overflow. Calling a guessed vtable in
  our own process is not worth a faster switch.
- Win+Ctrl+arrow as the main path: it passes through every desktop in between.

## Consequences

- The bar shows at most 9 dots; a tenth desktop has no dot.
- The switch waits up to one second for Explorer to report the new desktop before
  falling back, so a slower animation could add the shortcut on top.
- The app name opens a menu (minimize, maximize or restore, close window) for the
  window that had the focus. Actions are `WM_SYSCOMMAND` messages, the same the
  title-bar buttons send, so Close lets the app ask to save; a window of an elevated
  app ignores them. No "quit app" that ends the process: it can lose work.
- The avatar opens a profile panel: banner, large picture, name, sign-in name (or
  email), kind of account and computer name, and a button that opens Settings >
  Your info. Lock and sign out are not repeated: the power panel already has them.
- The banner is generated, not a fixed image: a gradient in the bar's tones, banks
  of mist (bruma) along the horizon and a sprinkling of stars. Positions come from a
  seed derived from the sign-in name (`ui::ComputeBannerSky`), so each account has its
  own sky and always the same one. It is pure geometry and tested.
