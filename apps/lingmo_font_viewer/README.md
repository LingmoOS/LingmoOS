# Font Manager

Native Lingmo desktop application for browsing, previewing and installing
fonts. The window is three columns, as the desktop's first layout: a category
sidebar over glass, the installed families grouped by family in the middle,
and a live preview of the selected face on the right.

## Features

- **Categories** — all fonts, system-wide fonts, fonts installed for the
  current user, favorites, Chinese, monospaced and variable families, with
  family counts in the sidebar.
- **Search** — filters the families and their styles as you type, after a
  short pause; Escape clears the search.
- **Grouped list** — families fold and unfold; each face is listed under its
  family in the interface language. Up and Down move through the list.
- **Live preview** — the selected face draws the headline, a Latin sample and
  the digits in its own typeface, including a file that is not installed yet.
  The Chinese headline appears only when the face carries those glyphs. The
  footer shows the family, style and drawn size, and the file's version,
  vendor and copyright are listed below the samples. The action button reads
  **Install** for an opened file and **Installed** (disabled) for a font that
  is already installed.
- **Favorites** — right-click a family to add or remove it; the choice is kept
  in `~/.config/lingmo-font-viewer/settings.conf`. Removed families are
  dropped from the list.
- **Add and install** — the sidebar's + installs font files for the current
  user. Files are checked to be fonts and copied atomically; a different font
  with an existing file name gets a free name instead of overwriting. The
  chosen category and folded families are restored on the next launch.
  Removing a user font asks for confirmation first and refuses anything
  outside the user font directory.
- **One window** — a second launch hands its font file and activation token to
  the running window over D-Bus instead of opening another one.
- **Global menu** — exports `com.canonical.dbusmenu` with an application menu,
  a View menu whose categories are radio items, and Help, and registers with
  `com.canonical.AppMenu.Registrar`. Without the registrar the header shows a
  compact menu button, and the sidebar's gear menu keeps every action
  reachable.
- **Themed** — light and dark, with the sidebar as glass over an opaque
  content plane (left glass / right solid, per `application-design.md`).

## Build

Requires the Lingmo SDK (5.3.0), CMake 3.22+, a C++20 compiler, FreeType and
Fontconfig.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --parallel
```

## Preview

`lingmo-font-viewer-capture` renders the manager headlessly and writes PNGs:

```sh
build/tests/lingmo-font-viewer-capture /tmp/preview /usr/share/fonts/.../SomeFont.ttf
# writes font-viewer-light.png and font-viewer-dark.png
```

`font-library-test` checks the category, grouping and search rules, the font
file reader, and the install/remove path without a window.

## File manager integration

The desktop entry registers `font/ttf`, `font/otf`, `font/collection`,
`font/woff`, `font/woff2` and the `application/x-font-*` aliases, so
double-clicking a font in the file manager opens it here. The manager previews
the file immediately; if it is not installed yet, the preview offers
**Install** and the font is copied into `~/.local/share/fonts`.

## License

GPL-3.0-or-later.
