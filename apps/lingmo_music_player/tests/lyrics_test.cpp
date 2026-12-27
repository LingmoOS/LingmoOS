// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lyrics.h"

#include <cstdlib>
#include <iostream>

using namespace music;

namespace {

void check(bool ok, const char* message)
{
    if (!ok) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

} // namespace

int main()
{
    // Multi-stamp lines, an offset tag and blank lines.
    const Lyrics lrc = lyrics::parseLrc(
        "[ti:Test]\n"
        "[offset:+500]\n"
        "[00:01.00][00:05.50]同一个世界\n"
        "\n"
        "[00:03.20]不同的梦想\n"
        "[01:02]ending\n");
    check(lrc.timed, "lrc is timed");
    check(lrc.lines.size() == 4, "four lines");
    check(lrc.lines[0].text == "同一个世界" && lrc.lines[0].time == 0.5, "offset subtracted");
    check(lrc.lines[1].time == 2.7 && lrc.lines[1].text == "不同的梦想", "sorted by time");
    check(lrc.lines[2].time == 5.0 && lrc.lines[2].text == "同一个世界", "multi stamp expanded");
    check(lrc.lines[3].time == 61.5, "minute stamp with offset");
    check(lrc.lineAt(0.0) == -1, "before the first line");
    check(lrc.lineAt(0.5) == 0, "line at its own stamp");
    check(lrc.lineAt(1.9) == 0, "before second line");
    check(lrc.lineAt(2.7) == 1, "second line begins");
    check(lrc.lineAt(60.0) == 2, "second repeat active");
    check(lrc.lineAt(1000.0) == 3, "past the last line keeps it");

    // Untimed text from plain lines.
    const Lyrics plain = lyrics::fromPlainText("第一行\n\n第二行");
    check(!plain.timed && plain.lines.size() == 2, "plain text untimed");
    check(plain.lineAt(10.0) == -1, "untimed never highlights");

    // An empty input is empty; a lone tag line yields no lines.
    check(lyrics::parseLrc("").empty(), "empty input");
    check(lyrics::parseLrc("[ar:nobody]\n").lines.empty(), "tags only");

    std::cout << "LRC parsing, offsets and line lookup passed\n";
}
