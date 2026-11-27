# ADR 0015: dynamic island, collapsed and expanded

Status: accepted

## Context

S14 makes the centre of the bar a dynamic island: collapsed it shows the player, a
click expands it, and it collapses on losing focus or Escape. The centre held a
decorative placeholder (cover tile, dots, two buttons). The clipboard, moved out of
the left pill by ADR 0014, will live inside the expanded island later.

## Decisions

- **Source.** What plays comes from the system media session
  (`Windows.Media.Control`), the same one Windows shows in its own volume flyout, so
  every player that integrates with Windows works without per-app code. A worker
  thread polls twice a second and hands over snapshots (`platform::Media`); the UI
  thread never waits on WinRT. The cover is decoded only when the track changes.
- **Collapsed.** Cover, one line "Title - Artist" (about 176 DIP when the bar has the room;
  a title that still does not fit scrolls like a ticker, with a wait at the start and both
  ends faded, `core/marquee.h`), and a
  play/pause button that controls the session. It takes the room the placeholder
  took, so the breakpoints in `ui/layout.cpp` are unchanged. With no session the
  island is not drawn and hits nothing.
- **Expanded.** A panel under the bar, centred on the island (`shell::MediaPanel`,
  slot `Media`): large cover, title, artist, progress with both times, previous,
  play/pause, next. It closes on Escape or losing activation like every panel.
  Growing in place, pushing the bar around, was rejected: the bar is one window and
  the cost and risk are far above the gain.
- **Motion.** Opening and closing scale from the middle of the panel's top edge and
  fade, on the compositor (ADR 0003), so nothing repaints per frame. Island timings
  are tokens (`IslandOpenMs`, `IslandCloseMs`, `IslandScaleFrom`), a little slower
  and deeper than an ordinary panel because the island grows out of the bar.
  `gfx::Surface::Animate` and `SetMotion` gained a pivot (default: the right edge, so
  existing panels are unchanged). Windows' "Animation effects" switch is honoured
  (`platform::AnimationsEnabled`, shared with the Control Center).
- **Pure parts.** `core::MediaCaption`, `FormatClock`, `MediaProgress` and
  `ui::ComputeMediaPanelLayout` carry no Windows types and are covered by tests.

- **Several players.** Every app with a session is listed (`GetSessions`), not only
  the one Windows calls current. The island follows the last app to *start* playing
  (`core::ChooseSource`); the user can pick another from a footer of chips in the
  expanded panel, and that pick holds until a different app starts playing, or its
  app closes. With a single source there is no footer and no dots: nothing to choose.
  The collapsed island shows one dot per source (at most four), the followed one in
  the accent colour. A source is named from its app id (`core::SourceName`), with a
  documented shortcut for browsers, whose ids end in a hash.
- **Widgets.** The expanded island is a container (`shell::IslandPanel`) of pages
  (`shell::IslandPage`): a row of icon tabs on top (only with two or more pages), the
  current page below, and for media the source chips at the bottom of its page. The
  panel owns the window, the tabs and the motion; a page owns its content, hit
  testing and reactions. It opens on the first page with something to show (music
  while a session exists, else the clipboard). With nothing playing, the bar shows a
  small button in the centre so the island is still reachable. The clipboard page
  lists the in-memory history; a click copies an item back and closes the island, the
  cross forgets one, "Clear" forgets all. Switching tabs resizes the panel at once
  (no animated height yet). The collapsed island showing the widget with the most
  recent activity is decided in `app/main.cpp` (`SyncTimers`): a ringing timer always
  has the collapsed island; otherwise the widget whose activity is latest (music
  starting to play, or a timer started or changed) does, and the other one shows as a
  dim dot. The collapsed timer shows the ring, the time and label, and a button that
  pauses, resumes or (ringing) stops it.
- **Timers.** `core::TimerSet` is pure: up to eight countdowns, each with an optional
  label, running, paused or ringing, with +/- one minute and snooze. Times are
  wall-clock milliseconds, so timers keep counting through sleep, and
  `platform::TimerService` saves them to `%LOCALAPPDATA%\Bruma\timers.txt` (a
  temporary file renamed over the real one). A timer whose time passed while Bruma was
  closed comes back ringing. A ringing timer beeps every two seconds (`MessageBeep`,
  the user's own Exclamation sound) until dismissed or snoozed, and the island opens by
  itself on the timer page, which no other notice replaces. New timers are made on the
  page: time typed in three parts, hours, minutes, seconds, the one being edited highlighted (`core::TimeEntry`), chips for 1/3/5/10/15/30
  minutes, an optional label (Tab switches field, Enter starts). A clock change while a
  timer runs moves its end with it: wall-clock time is the shortcut to survive
  restarts; a monotonic base would be needed to resist manual clock changes.

- **Weather page.** A fourth widget, after the timers and before the clipboard, so the
  island opens on it when nothing plays and no timer runs; without a reading (weather
  off, offline) the clipboard is still the fallback. It shows the temperature and
  condition now, the place (the city the IP gave), feels like, humidity, wind, today's
  high and low, the next six hours and the next five days, all from one Open-Meteo
  answer (`core::ParseForecast`). The tab's icon is the current condition, drawn from
  Segoe UI Symbol (`IslandPage::GlyphIsSymbol`), since the icon font has no weather.
  Nothing on it is clickable.
- **Idle island.** With nothing playing and no timer, the island is a pill as wide as
  its text: the date (`ddd d MMM`, the user's locale) and, once there is a reading, a
  symbol and the temperature. Its width is measured in `Bar` and handed to the layout,
  which clamps it to the media block it stands in for. It is the same click target as
  before, so it still opens the island (on the clipboard page); hovering lights it.
- **Weather.** `core::ParseForecast` / `ParseLocation` read the answers (pure, tested);
  `platform::WeatherService` fetches on a worker thread with short timeouts, every 15
  minutes and with a growing retry (1, 2, 5, 15 min) after a failure. The reading is
  Open-Meteo (free for personal use, no key, WMO codes), the place the public IP through
  ipwho.is (no key) unless `weather.lat` / `weather.lon` are set in settings.ini, with
  `weather=0` turning the whole thing off. Coordinates are rounded to two decimals
  before they leave the machine. Fahrenheit follows the locale's measurement system.
  A reading older than two hours is hidden rather than shown stale. The wttr.in used by
  the Windhawk mod this was compared against was rejected: it is a hobby service that
  rate-limits and answers errors with a page, which the mod had to guard against.

## Consequences

- Seeking by clicking the progress bar is not built yet.
- IP geolocation is city-level at best and can be wrong by hundreds of kilometres;
  `weather.lat` / `weather.lon` pin the place.
- The weather symbols are Segoe UI Symbol glyphs (sun, cloud, umbrella, snowflake,
  bolt): monochrome like the rest of the bar, but thin next to the text.
- The first reading arrives about three seconds after start; until then, and while
  offline, the idle island shows only the date.
- A player that reports no timeline shows an empty track and no times.
- The position runs on from the app's last report while playing, so it can drift a
  little for apps that report rarely.

## Switching pages

Changing tab slides the page area sideways (`gfx::Carousel`, 240 ms ease-out): the page
that leaves and the one that arrives are painted once into a visual each, under a viewport
clipped to the area below the tabs, and the compositor moves them. The frame (background,
tabs, border) stays still and is repainted without the page while the slide runs. The
direction follows the tab order, so going to a later tab brings the page in from the right.
The height changes with it. The window is as tall as the taller of the two pages for the
length of the motion; the frame is a tall body visual clipped to the current height, plus
a short cap visual that holds the bottom edge (corners and stroke) and rides the clip's
lower border, so the island grows or shrinks without ever distorting its shape. The
window's own surface stays blank meanwhile, and the final height and picture are applied
under the layers before they are removed. With animations off the page swaps immediately.

## The music page in motion

The transport icons are vector shapes, not font glyphs (`ui/transport_icons`): play and
pause are the same two shapes morphing corner by corner, so the triangle splits into the
two bars; previous and next are a triangle and a bar, rounded by a stroke. Pure geometry,
with tests.

What changes on the page animates: a new track slides the title and artist out one way
while they fade and the new ones in from the other (the direction follows next or
previous), and the cover crossfades with a small settle; hovering fades a control's disc
and brightens its icon, pressing dips it, previous and next nudge the way they point; the
progress bar grows a handle under the pointer, and pressing or dragging it seeks
(`Media::Seek`, shown at once without waiting for the app to report it).

These live inside the page's pixels, where the compositor cannot move them, so the page
reports `Animating()` and the panel repaints it every 16 ms until it settles, then stops:
a page that is still costs nothing. This is a deliberate exception to the rule of not
repainting per frame, bounded to the length of each transition. The curves and the
`Approach` helper for reversible fades are in `core/motion.h`.

The cover is told apart by a version counter (`Media::ArtVersion`), not by the buffer's
address: a same-sized cover reuses the buffer, which left the old picture on screen.

## The position is a clock, not a reading

A media session reports `Position()` as of the moment the app last updated it, not as of
now, and Spotify's desktop app refreshes that moment without moving the position. Showing
each reading made the time hold still, step back a second and forward again, then jump.
`core::MediaClock` replaces it (borrowing the approach of the Windhawk island): the
position runs from an anchor on the steady clock, a report is trusted only when it differs
from that by more than 1.5 s, and a backward jump waits for a second report that agrees
with it (within 300 ms, tighter than the 500 ms poll, so a merely stuck position never
passes for a seek). A new track, a pause or a change of length re-anchors at once, and a
seek by the user moves the clock immediately. Pure, with tests.

## Lyrics as karaoke

The lyrics live on the music page, not in a tab of their own: a button at the right end of
the controls row swaps the cover, title and artist for the lyrics (a fade, `PageSlideMs`),
and the transport and the progress bar stay in reach, so the user can seek while reading.
`LyricsView` draws five lines with the one being sung in the middle, a sweep of the accent
colour running across it as it is sung, and the lines gliding up in the last 380 ms before
the next one. A line wider than the area wraps onto a second row, centred, and the sweep runs along one row and then the next; the lines fade out toward the top and bottom edges.
Lyrics with no timing show as still text. The position comes from `core::MediaClock`, so
the sweep needs no extra reading, and the page repaints every frame only while the lyrics
are on and the song plays.

The collapsed island does it too: while a synced song plays it widens to hold the line
being sung whole (`ComputeBarLayout`'s `mediaTextWidth`, taken evenly on both sides from the
free room between the left pill and the clock, so nothing else moves), draws it dim, and
sweeps the accent colour across it. It grows and shrinks back to "Title - Artist" at a steady
pace, and a line still too wide for the room is scaled down (to 70 % at most). This repaints
the bar every 16 ms, but only while a line is on show or the island is settling back, a
second deliberate exception to not repainting while still; a paused or lyric-less song
leaves the bar at its usual rate.

They come from LRCLIB (lrclib.net, an open database, no key), following the Windhawk
island's strategy: the song as reported, then with the title and artist cleaned of version
notes and guests, then a search by text, then by title alone, stopping at the first synced
result. Candidates are scored in `core::ConsiderLyricsBody`: another title is out, a length
more than 10 s off is out (the timing would be wrong), a different artist only counts when
the length matches, instrumentals are skipped, and synced beats plain. The lookup runs on a
worker (`platform::LyricsService`, sharing `platform::HttpGet` with the weather), waits
600 ms so skipping through a playlist asks nothing, keeps the answers of the session in
memory and retries a failed one after 20 s, 1 min and 3 min.

Privacy: because the collapsed island shows lyrics, the title, artist and length of the
song playing go to lrclib.net without the island being opened. `lyrics=0` in settings.ini
turns the lookup, the button and the collapsed line off; `lyrics.offset` (milliseconds,
positive for earlier) shifts the timing.

Not done: a disk cache (the session cache is lost on restart), per-word timing (LRCLIB has
none; the sweep is paced by the length of each line), and a choice of lyric sources beyond LRCLIB.

## The expanded player, compact

The island is 380 DIP wide, like the Windhawk mod it was compared against, and the music page is a header (a 64 DIP cover with the title and artist beside it), one progress line (time played, track, time left with a minus) and the transport, with soft round buttons (the play/pause the largest) instead of an accent disc. With the lyrics on, the header grows to hold them (`ComputeMediaPanelLayout(sources, lyrics)`) and the panel resizes with it.

The cover is read again for the first few seconds after a track change and replaced only when it differs: browsers often set the thumbnail after the title, so the first read could be the previous track's.

## Sources as icons, spectrum, tab order

The source picker is a row of round buttons from the left, each with the app's icon (`platform::AppIconFor`: the Start menu's apps folder by AppUserModelID, then the running process of that name; the app's initial when neither gives one), the followed one ringed and a dot on those playing. The music tab leaves the row when no app has a media session (`IslandPage::InTabs`), and the island never opens on it; the weather tab now comes before the timers, and the island opens on a page that is live (music playing, a timer running) before one that merely has something to show.

The header ends in a seven-band spectrum of what the system plays: `platform::AudioSpectrum` captures the default output through WASAPI loopback on a worker and `core::ComputeSpectrum` (a 1024-point FFT, log-spaced bands, decibel scale) turns it into bars. It is the whole system's output, not the one app's, and it only captures while the music page is painting (it lets go of the device two seconds after the last request). Paused, the bars fall to a row of dots.

## Shuffle, repeat and saving to Spotify

Shuffle and repeat go through the media session (`TryChangeShuffleActiveAsync`, `TryChangeAutoRepeatModeAsync`): each button shows only when the followed app declares the control (`IsShuffleEnabled`, `IsRepeatEnabled`), lit while on, repeat cycling off, all, one (`core::NextRepeatMode`). Spotify declares both; a YouTube tab in a browser declares neither.

Windows has no "like" in its media sessions (the header has no such member), so the heart is Spotify-only and goes through Spotify's web API (`platform::SpotifyLibrary`, `core/spotify`). It needs an app the user registers at developer.spotify.com, whose owner must have Premium since February 2026, with `http://127.0.0.1:43821/callback` as redirect URI; its client id is `spotify.client_id` in settings.ini, and without it the heart is not shown. The first click signs in through the browser (authorization code with PKCE, no client secret, a loopback listener for the answer); the refresh token is kept encrypted with DPAPI in `%LOCALAPPDATA%\Bruma\spotify.dat`. The song is found by asking Spotify what is playing (when its name matches) or by a search, checked with `GET /me/library/contains` and changed with `PUT`/`DELETE /me/library` (URIs, scopes `user-library-read` and `user-library-modify`; the older `/me/tracks` endpoints were deprecated in February 2026). Everything runs on a worker; the heart is a filled accent colour while the song is saved.

Not verified against the real service: the sign-in, the token exchange and the library calls need a registered app and the user's account; the pure parts (PKCE encoding, URLs, the callback and the JSON shapes) are covered by tests, and the loopback listener was exercised by hand with a fake client id.
