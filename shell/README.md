# Lingmo Aurora

<p align="center">
  <img src="aurora.png" alt="Aurora logo" width="180">
</p>

The Lingmo Aurora Wayland compositor, with window management, the desktop shell,
the lock screen and Xwayland in one process. Much of it is ported from
Chromium's Exo and Ash.

## Dependencies

lingmo-sdk, the lingmo-framework clients and libwayland 1.23 or newer.
At runtime it needs `adwaita-icon-theme` and `xwayland`. Tests also need
`libgtest-dev`.

On a first run in a Chinese locale, Aurora selects and persists
`org.fcitx.Fcitx5.desktop` when its Wayland provider is installed. A saved
selection, including an explicit empty selection, is preserved.

Xwayland receives output positions relative to the complete desktop bounds, so
layouts with outputs at negative coordinates retain a matching root screen and
working input across the full desktop.

## Build

```bash
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr ..
make
sudo make install
```

Pass `-DBUILD_TESTING=ON` to build the tests.

## Open-source references

Parts of the compositor were written with an open-source project as their
reference:

- `src/input/pointer_acceleration.cpp`: pointer acceleration curves,
  reimplemented from [IOHIDFamily](https://github.com/apple-oss-distributions/IOHIDFamily)
  (Apple Public Source License 2.0): `IOHIDParametricAcceleration`'s
  parametric curve. Its curve table is the `HIDAccelCurves` table of
  IOHIDFamily's generic HID pointer, converted from 16.16 fixed point, so
  the file is under the APSL 2.0; see [LICENSE.apsl](LICENSE.apsl).

## License

BSD-3-Clause; see [LICENSE](LICENSE). Code ported from Chromium keeps its
original notice in [LICENSE.chromium](LICENSE.chromium), code from sommelier
in [LICENSE.sommelier](LICENSE.sommelier), and
`src/input/pointer_acceleration.cpp` is under the APSL 2.0
([LICENSE.apsl](LICENSE.apsl)).
