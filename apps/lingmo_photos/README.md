# Lingmo Photos

Lingmo Photos is a native C++20 photo library application for Lingmo OS.

The app separates the layers into:

- `PhotoStore`: SQLite persistence for indexed images, favorites, trash and albums.
- `LibraryScanner`: asynchronous local filesystem discovery and indexing.
- `ExifReader`: camera, lens and shot metadata through `python3` + Pillow, called off the UI thread.
- SDK UI: `SidebarList`, `Grid`, `ScrollView`, `ImageView` and `AboutDialog`.
- `GlobalMenu`: D-Bus menu registration for the Aurora global status bar.

The scanner indexes supported image files under the library folders, starting
with `~/Pictures` and any folder added on the Folders page; the list is kept in
`~/.config/lingmo/photos-library.conf`. Scans run off the UI thread, report
their progress in the status bar, skip files whose size and modification time
did not change, and drop entries whose file is gone. `inotify` watches follow
every library folder, so adding, editing or removing an image refreshes the
grid automatically. Browse the timeline, favorites, trash, folders and user
albums; right-click a photo to add it to an album, rename it (`F2`), save a
numbered copy, or remove it from the album currently open. The Import button
opens a folder picker and adds the chosen folder to the library. Albums can be
created, renamed and deleted.

The viewer opens image files launched from the desktop, hides library
navigation while viewing, and keeps navigation, zoom, slideshow and edit
actions in the top toolbar. It adds a thumbnail strip along the bottom for
quick navigation, a toggleable details panel (press `I`) with file facts,
EXIF camera data and a luminance histogram, a live zoom percentage, wheel zoom
and drag-to-pan, plus copy-to-clipboard (`Ctrl+C`) and open-in-folder actions.

The library grid supports zooming (96–320 px tiles), grouping by day, month,
year or none, sorting by date, name or size, multi-selection with batch
favorite/album/delete, and drag-and-drop import from the file manager. Resting
the pointer on a tile shows a larger preview after a short delay. Large
libraries page the grid in blocks of 600 tiles with a "Show More Photos"
button, so folders with thousands of images open without building every tile
at once.

Editing offers brightness, contrast, saturation and temperature sliders,
filter presets (original, vivid, warm, cool, mono, fade), 90° rotation, flip,
a free or fixed-ratio crop (1:1, 4:3, 16:9), a 20-step undo/redo history, and
exports edits as a separate copy. Repeated exports are numbered instead of
overwriting earlier ones.

Keyboard shortcuts: `←`/`→` previous/next, `Home`/`End` first/last, `↑`/`↓`
zoom in/out, `Space` slideshow, `F` full screen, `E` edit, `I` image info,
`R` flip, `O` open folder, `F2` rename, `Ctrl+Z` undo, `Ctrl+Shift+Z`/`Ctrl+Y`
redo, `Ctrl+0` reset zoom, `Ctrl+±` zoom, `Ctrl+C` copy, `?` keyboard shortcut
help, `Esc` leave full screen.
In the grid, `Ctrl+A` selects all, `Esc` clears the selection and
`Delete`/`Backspace` moves the selection to the trash.

Preferences live in the Settings dialog (gear button in the header or the
view options menu): the slideshow interval and the default photo size are kept
in `~/.config/lingmo/photos.conf`, and the dialog links to folder management.
Empty collections show a centred glyph, an explanation and, for an empty
library, an "Add Folder…" action.

EXIF metadata is read through `python3` with Pillow when available; without it
the details panel shows the file facts alone and notes that metadata support is
missing. Image decoding and indexing stay off the UI thread.

## Languages

The application uses Lingmo's gettext integration. Chinese (`zh_CN`) is
included in `po/zh_CN.po`; add new catalogs beside it and run the
`update-translations` and `check-translations` CMake targets when extending
the UI.
