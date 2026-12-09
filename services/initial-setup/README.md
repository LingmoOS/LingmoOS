# Lingmo Aurora Initial Setup

The first-run setup application for an installed Lingmo Aurora system.

The installer does not create a login account. It points `lingmo-dm` at the
`lingmo-initial-setup` system user, which this package creates, and at the
`lingmo-initial-setup` Wayland session. On first boot `lingmo-dm` logs that
system user in without a password; the session runs the standard
`lingmo-wayland-session` stack — compositor, session services and desktop — so
the setup app has a display and the appearance and time services; an XDG
autostart entry opens the fullscreen setup app over it.

The setup app collects the account name, full name, password and computer name
and writes `/var/lib/lingmo-initial-setup/request.conf`. A systemd path unit
hands the request to a root helper (`/usr/libexec/lingmo-initial-setup/finalize`),
which validates it, creates the user with its own `sudo` membership, sets the
password and hostname, writes the user's `~/.config/lingmo/oobe.conf` marker and
the chosen dark-mode preference, updates `/etc/lingmo-dm.conf` to log that user
into `lingmo-wayland`, hides the setup session entry and restarts the computer.
Later logins go straight to the desktop.

The system user has a locked password, a `nologin` shell and no `sudo`
membership; it exists only to host the setup session and never appears in the
login user list.

## Build

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The build uses the Lingmo SDK and installs `lingmo-initial-setup.desktop` into the
Wayland session directory, the setup app into the XDG autostart directory, and
the finalize helper and its systemd units under `/usr/libexec` and
`/usr/lib/systemd/system`.
