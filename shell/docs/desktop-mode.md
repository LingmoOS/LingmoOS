# Desktop modes

Settings → Desktop & Dock → Desktop mode selects Normal or Efficient without
logging out. `org.lingmo.Dock` at `/Dock` exposes `setEfficientMode(b)` and the
read-only `efficientMode` property, with PropertiesChanged notifications.
`Desktop/Mode` in shell.conf persists 0 (Normal, default) or 1 (Efficient),
and the mode the desktop was left in is the one it starts in; a first run
starts in Normal.
The settings client waits for confirmed service state, disables the control
while unavailable/pending, and refreshes after a service restart.

Efficient mode applies a bottom taskbar on the primary logical output:

- One full-width taskbar surface owns the unified glass background and rounded
  52px capsule. The launcher stays at the left; application icons follow it
  when `Dock/TaskbarAlignment` is left, or are centred on the bar when it is
  centre (the default). `Dock/TaskbarIconSize` sets their size, 24–48 px with
  32 as the baseline; icons still shrink below it when space runs out. The
  status area keeps the right end in both alignments: the setting moves the
  application group, as a desktop taskbar's does, not the tray.
- The existing tray, custom status items, volume/network/battery, control
  center, notification button and two-line clock/date occupy the right area.
- The status controls are hosted by the taskbar surface while retaining their
  existing D-Bus, tray and popup behavior. The top bar does not remain as a
  second visible surface; tray registrations and existing app windows remain
  intact.
- Hover enlargement, launch/attention bounce, the separate minimized-window
  area and user-selected auto-hide are disabled while Efficient is active.
- The app-menu registrar releases its D-Bus name so applications restore their
  local menu fallback. Normal mode takes the name again and apps re-register.
  Old asynchronous PID lookups cannot repopulate registrations after a switch.
- Open popups are closed on mode switch; the control center opens above a
  bottom taskbar. Notification Center remains inside the usable work area.
  Panels anchor their bottom-left corner at the computed rect and grow upward,
  so the positioner reproduces that rect instead of shifting it a second time.
- The top exclusive zone is replaced by a bottom zone; output changes resize
  the taskbar and its status area. Normal Dock preferences remain stored and
  are restored on exit.

Appearance is stored with the mode: `Dock/TaskbarHeight` (40–96, default 52),
`Dock/TaskbarIconSize` (24–48, default 32), `Dock/TaskbarOpacity` (0.25–1,
default 0.85), `Dock/TaskbarBlur` (0–1, default 0.7, mapped to a 6–26 px blur
sigma) and `Dock/TaskbarMagnification` (default on). `org.lingmo.Dock` exposes
matching setters and read-only properties; the Settings page shows them only
while efficient mode is active. The taskbar reuses the dock's own
magnification, scaling icons about their centre inside the plate rather than
lifting them out of the bar, so the bar keeps its height. `TaskbarIconSize` is
the value at the 52 px baseline height; changing `TaskbarHeight` scales the
application icons and the status area's chips and recording capsule from that
baseline, so the bar never grows around icons pinned to one size.
`Dock/TaskbarSearch` shows a search button at the status end; it opens Lingmo
Search (`org.lingmo.Search`, toggled with a shell activation token) rather
than the launcher's own field.

The status end is one row of ChromeOS-style chips on the glass, in place of
the tray and the clock: a circular keyboard-layout chip, the notification
count on a dark badge, the date (its 日 included in Chinese), and the time
with a drop-down arrow and the battery glyph. The layout chip reads fcitx5's
D-Bus controller: it draws the icon of the current input method (or of the
group's default layout while none is focused), and clicking it toggles the
input method as fcitx5's own tray item does. The Wi-Fi and battery icons are
not drawn; they stay in the panels. The date and the count open the
notification centre, the time opens the control centre, and each panel hangs
under its own chip rather than under the whole bar. The applications' tray
keeps its own chip here: up to three StatusNotifierItems sit side by side,
and past three the chip shows a pile of two sheets, which opens a popup
above with all of them. fcitx5's tray item stays out of that pile, its
layout chip is the input method's. The search button, when shown, wears the
same chip.

The launcher at the other end is the same chip as a circle with a single
ring on it, rather than the launchpad artwork; the chip does not magnify, so
the ring never leaves it.

The launcher in efficient mode is a shelf-anchored panel above the taskbar,
not a full-screen wallpaper sheet: half the output wide and as tall as the
space above the shelf, with a gap on either side. Its geometry follows the
taskbar's height and the mode change, not only the dock's place.
It wears the taskbar's frosted glass, with the same blur strength, tint and
fill opacity, so the desktop shows through the panel instead of an opaque
sheet; its fill is translucent but the panel still casts no wallpaper of its
own. Its grid is fixed at five
columns (the panel is narrower than the output, which alone would give four),
its search field spans the panel with its placeholder at the left edge, and
the names and page dots take the ink that contrasts with the light surface
instead of the launcher's usual white.

Screen recording is shown as a capsule right of the chips: the stop glyph and
the elapsed time on a pulsing red plate, which stops the recording when
clicked. The clock keeps its normal colours on the taskbar; only normal mode
paints the clock's red capsule.

Drag and drop on the taskbar converts between the layout's positions along the
content and the drawn coordinates, because the launcher is pinned to the left
edge while the application group is centred. Insertion slots, the drop area
and the magnification pointer all use that mapping.

The taskbar background, application icons and status controls share one
compositor-owned surface. The status-bar backend continues to own D-Bus
requests, tray registrations and popup behavior, with popup anchors in the
taskbar's coordinates. Normal mode retains the existing separate top bar and
floating Dock. When the status area moves into the taskbar, the bar's own
surface is kept alive at a single pixel: `ShellWindow::show()` never maps an
empty surface, so 1×1 is the smallest size that keeps the window usable for the
switch back, and it is parked on the output's far corner so its position still
follows the output's size. Nothing reads that geometry in this mode; it paints
nothing, takes no input, holds no exclusive zone and blurs nothing. This is an icon-based taskbar, not a copy of all Windows
taskbar features. Existing Dock context menus, pinning and application-window
grouping remain in use. An icon's tooltip names the application; on the
taskbar it also names the window a click would bring forward, and a running
application's bubble carries a picture of that window above the name. The
picture is taken by the compositor itself, a frame or two after the pointer
rests, and kept for a second so moving back and forth does not take it again;
a minimized window uses the picture taken as it went. An application with two
or more windows shows a list instead of the tooltip: one row per window, each
with its picture and title, the active one highlighted, and a click brings
that window forward. The list is a popup that takes input; it stays up while
the pointer crosses the gap from the icon and closes once the pointer has
left it too, so rows can be reached as well as read.

Tests: Dock settings and D-Bus persistence, registrar release/reacquisition,
repeated layout switching, work-area restoration, output resize, and bottom
control-center popup placement; Settings has a standalone private-bus test at
`tests/desktop-mode`. Full real-session testing should additionally verify
multiple displays, fullscreen windows, tray overflow, live notifications and
third-party applications that do not implement a local menu fallback.

Validation for this change: the `lingmo-aurora` target and `lingmo-settings`
build. The shell tests were run on a private session bus (`dbus-run-session`)
so that a live Lingmo session's ownership of `org.lingmo.Dock`,
`org.lingmo.AppRuntime` and `org.lingmo.Statusbar` cannot be mistaken for a
code failure, and every suite was also run against the unmodified tree for
comparison:

| suite | before this change | after |
| --- | --- | --- |
| `controlcenter_test` | 9 pass, 3 fail (286, 326/350, 500) | same 3 |
| `statusbar_view_test` | 15 pass, 1 fail (793, 819, 820) | **17 pass, 0 fail** |
| `statusbar_test` | 15 pass | 15 pass |
| `launcher_window_test` | 18 pass, 1 fail (545, 567) | 19 pass, same failure |
| `dock_test` | 12 pass, 1 fail (139) | unchanged |
| `launcher_test` | 9 pass, 1 fail (355) | unchanged |

So the taskbar's centred layout now satisfies the icon-centring assertion that
failed before, the bar's parked surface reports the output's far corner as the
efficient-mode test expects, and no suite regressed. The remaining failures are
independent of this change: the three control-center cases depend on device
services this machine does not have (the popup is content-sized, so its height
and the clicks computed from it differ), and `dock_test`, `launcher_test` and
`launcher_window_test` each fail one unrelated expectation at HEAD too.
`EfficientModeRecordingShowsACapsuleBesideTheTrayAndKeepsTheClockPlain`
and `EfficientModeOpensACompactPanelBesideTheTaskbar` are new and pass; the
latter also captures the panel with `LINGMO_LAUNCHER_CAPTURES=<dir>`, and
`statusbar_view_test` captures the taskbar with `LINGMO_TASKBAR_CAPTURES=<dir>`.

No real Lingmo session, screen recording, multi-monitor or GPU acceptance was
performed, so the blur strength, the magnification animation and the recording
capsule were only checked headless.
