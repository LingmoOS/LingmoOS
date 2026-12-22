# Core

The Lingmo session, system services and their helpers.

## Dependencies

lingmo-toolkit, the display client of lingmo-framework, libsystemd, ICU,
Fontconfig, Wayland development libraries and wayland-protocols (>= 1.39).
The screen recorder also needs FFmpeg, libva, libdrm, GBM and PipeWire; the
tests need GoogleTest.

The registry tools are built from `registry/`. `/system/bin/lingmo-registryd`
exports `org.lingmo.Registry` on the system D-Bus. The standalone
`/system/bin/lingmo-registry-ui` application is not listed in the desktop
application launcher or desktop; its desktop entry is installed under
`/system/utils/`, while `/system/bin/lingmo-registry` provides `list`,
`show`, `edit`, `replace` and `rollback` commands. Listing, reading and
modifying configuration files require PolicyKit authorization. File snapshots
for conflict detection and rollback are kept under `/var/lib/lingmo-registry`;
the most recent 32 transactions are retained and a successful rollback removes
its snapshot.

The CLI accepts paths relative to `/etc`; `edit` uses `VISUAL`, then `EDITOR`,
then `vi`. `replace` accepts a file path or `-` to read replacement bytes from
standard input.

The Registry window binds `Ctrl+S` to save, `Ctrl+R` to refresh, `Ctrl+Q` to
quit and `F1` for About; the global and in-window menus show the same
shortcuts.

To build its focused tests, configure Core with `-DBUILD_TESTING=ON` and run
`ctest --output-on-failure -R 'lingmo-registry|translations'` in the build
tree.

## Group policy

The group policy tools are built from `policy/`:

- `/vendor/lib/lingmo-policy/lingmo-policyd` exports `org.lingmo.Policy` on
  the system D-Bus and compiles GPO storage into read-only effective snapshots
  under `/run/lingmo-policy/effective/`.
- `/vendor/bin/lingmo-policy` provides `gpo` (list/show/create/delete/
  enable/disable), `assign`/`unassign`, `set`/`unset`, `update`, `report`,
  `feature` (list/status/enable/disable), `transactions` and `rollback`.
- `/vendor/bin/lingmo-policy-ui` is the graphical manager. Its desktop entry
  under `/vendor/share/applications/lingmo-policy-ui.desktop` is hidden
  (`NoDisplay=true`) and does not appear in the launcher or desktop. It shows
  computer and user policies, GPOs, components and features (with switches
  that call `SetFeaturePolicy` through PolicyKit authorization) and a policy
  report. `Ctrl+R` refreshes, `Ctrl+Q` quits and `F1` shows About.
- `/vendor/lib/liblingmo-policy.so.1` and
  `/vendor/include/lingmo-policy/feature_gate.h` provide the component
  `FeatureGate` API for querying and subscribing to component/feature policy.
  The gate watches `/run/lingmo-policy/effective/` and reloads automatically
  when the service replaces a snapshot; change callbacks run on the watcher
  thread, so UI code should marshal them to its event loop.

`lingmo-services` registers and enforces the first component features:
`org.lingmo.feature.crash.dialogs` (show crash dialogs) and
`org.lingmo.feature.updates.automatic` (periodic automatic update checks).
Their manifests install to `/vendor/share/lingmo/policy/features/`; disabling
either stops new crash dialogs or automatic checks while manual update checks
remain available. Policy storage lives under `/etc/lingmo/policy`
(`gpos/<gpo-id>/` and `assignments.conf`), definitions and feature manifests
are read from `/vendor/share/lingmo/policy/{definitions,features}` and
`/usr/share/lingmo/policy/{definitions,features}`, and transaction snapshots
are kept under `/var/lib/lingmo-policy/transactions` (the latest 32 are
retained; a successful rollback removes its snapshot). Reads and reports are
open to unprivileged clients; every mutation requires PolicyKit authorization
`org.lingmo.policy.modify`.

Effective resolution applies non-enforced links in order, then enforced links
above them (later links win within each group); when a policy applies to both
scopes, the computer value wins and conflicting user values are reported.

To run the policy tests, use
`ctest --output-on-failure -R 'lingmo-policy|translations'`.

## Build

```shell
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr ..
make
```

## Install

```shell
sudo make install
```

Install `lingmo-aurora` and `lingmo-filemanager` as well, then select
`Lingmo (Wayland)` in the display manager.

## License

GPL-3.0-or-later; see [LICENSE](LICENSE).
