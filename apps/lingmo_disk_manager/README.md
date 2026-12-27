# Disk Manager

Native Lingmo desktop application that shows the drives and volumes UDisks2
reports, with their capacity, filesystem and mount points, and mounts,
unmounts, ejects and unlocks them.

## Features

- **Drive list** — a sidebar of drives and their volumes, live-updated from
  UDisks2 signals through `Lingmo::Files::VolumeManager`.
- **Capacity** — the used/free space of each mount, read from `statvfs`.
- **Actions** — mount, unmount, eject, and unlock encrypted volumes, all
  non-blocking and privilege-aware (system volumes need an administrator).
- **Layout** — the first `app-layouts.md` structure: a glass sidebar of drives
  on the left, the selected drive's opaque detail on the right.
- **Global menu** — `com.canonical.dbusmenu` export with an in-window fallback.

## Build

Requires the Lingmo SDK (5.3.0), `lingmo-framework` (for
`Lingmo::Files::VolumeManager`), CMake 3.22+ and a C++20 compiler.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --parallel
```

## Preview

`lingmo-disk-manager-capture` renders the window headlessly. UDisks2 needs the
system bus, which is absent headless, so the capture shows the chrome with an
empty drive list; the list and detail fill in a real session.

```sh
build/tests/lingmo-disk-manager-capture /tmp/preview
# writes disk-manager-light.png and disk-manager-dark.png
```

## License

GPL-3.0-or-later.
