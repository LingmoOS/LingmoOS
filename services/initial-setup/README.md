# Lingmo Aurora Initial Setup

The first-run setup application for an installed Lingmo Aurora system.

The installer configures `lingmo-dm` to start the `lingmo-initial-setup` Wayland
session for the installed account. That session runs the standard
`lingmo-wayland-session` stack — compositor, session services and desktop — so
the setup app has a display and the appearance and time services; an XDG
autostart entry opens the fullscreen setup app over it. OOBE writes
`~/.config/lingmo/oobe.conf` after the user chooses **Get Started** and then
logs the setup session out. On later automatic logins, `lingmo-dm` sees that
marker and starts `lingmo-wayland` instead. Once the setup session exits,
`lingmo-dm` removes its root-owned Wayland session entry so it no longer appears
on the login screen. The marker is per user, so it never affects another
account.

## Build

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The build uses the Lingmo SDK and installs `lingmo-initial-setup.desktop` into the
Wayland session directory and the setup app into the XDG autostart directory.
