// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Basic lyrics: a .lrc file beside the audio, else the ID3v2 USLT tag's
// plain text. LRC lines carry timestamps, so the player can highlight the
// line at the play position; plain text shows without highlighting.

#pragma once

#include <string>
#include <vector>

namespace music {

struct LyricLine
{
    double time = -1; // seconds; negative for untimed text
    std::string text;
};

struct Lyrics
{
    std::vector<LyricLine> lines;
    bool timed = false; // the lines carry timestamps

    bool empty() const { return lines.empty(); }
    // The line shown at `position`: the last one that has begun. -1 before
    // the first line or when the text is untimed.
    int lineAt(double position) const;
};

namespace lyrics {

// Reads the lyrics for an audio file: `<stem>.lrc` beside it, else the
// embedded USLT tag. An empty Lyrics when there is none.
Lyrics findFor(const std::string& audioPath);

// Parses LRC text ([mm:ss.xx] lines, an optional [offset:+ms] tag).
Lyrics parseLrc(const std::string& text);

// Wraps plain text as untimed lines.
Lyrics fromPlainText(const std::string& text);

} // namespace lyrics

} // namespace music
