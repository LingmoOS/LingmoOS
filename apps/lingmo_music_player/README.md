# Music Player

Native Lingmo desktop application that plays local audio files through libmpv,
with a playlist, transport controls, a seek bar, volume and loop, exposed to
the Control Center through MPRIS.

## Features

- **Playlist** — the audio files opened, listed on the left; click to play.
- **Transport** — previous / play-pause / next, a seek bar with time labels,
  volume and a loop toggle.
- **Metadata** — title and artist read from the file's tags via mpv.
- **MPRIS** — `org.mpris.MediaPlayer2.lingmo-music`, so the Control Center's
  media controls drive play, pause, next and previous.
- **Layout** — the first `app-layouts.md` structure: a glass playlist on the
  left, the now-playing detail on the right.

## Build

Requires the Lingmo SDK (5.3.0), libmpv, CMake 3.22+ and a C++20 compiler.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --parallel
```

## Preview

`lingmo-music-player-capture` renders the window headlessly. libmpv loads a
file's metadata without an audio device once `vo=null` is set (headless has no
window system), so the playlist and now-playing layout are visible.

```sh
build/tests/lingmo-music-player-capture /tmp/preview audio1.mp3 audio2.mp3
# writes music-player-light.png and music-player-dark.png
```

## Notes

- The mpv handle is driven on the loop's thread through `LoopHandle`; mpv's
  wakeup callback runs on its own thread, where `EventLoop::current()` is null.
- Actual audio output and the MPRIS integration need a real session.

## License

GPL-3.0-or-later.
