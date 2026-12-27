// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "playback.h"
#include "settings.h"

#include <algorithm>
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
    const std::vector<uint64_t> ids = {10, 11, 12, 13};

    // In order: next walks forward, wrap only with playlist looping.
    QueueState ordered;
    ordered.reset(ids, 0);
    check(ordered.currentTrack() == 10, "start track");
    check(ordered.nextPosition(false) == 1, "ordered next");
    check(ordered.nextPosition(true) == 1, "wrap flag does not change mid queue");
    ordered.playAt(3);
    check(ordered.nextPosition(false) == -1, "end without wrap");
    check(ordered.nextPosition(true) == 0, "end wraps with playlist loop");
    check(ordered.previousPosition(false) == 2, "ordered previous");
    check(ordered.previousPosition(true) == 2, "previous mid queue");

    // Shuffle: every track appears once, and the start track is first.
    QueueState shuffled;
    shuffled.shuffle = true;
    shuffled.reset(ids, 2);
    check(shuffled.shuffle && shuffled.orderIndex == 0, "shuffle starts at the played track");
    check(shuffled.queue[size_t(shuffled.order.front())] == 12, "start track leads the order");
    check(shuffled.currentTrack() == 12, "current is the start track");
    std::vector<int> seen;
    int cursor = shuffled.orderIndex;
    while (cursor + 1 < int(shuffled.order.size())) {
        ++cursor;
        seen.push_back(shuffled.order[size_t(cursor)]);
    }
    check(seen.size() == 3, "the rest of the queue follows");
    std::sort(seen.begin(), seen.end());
    check(std::adjacent_find(seen.begin(), seen.end()) == seen.end(), "no repeats in the order");

    // Turning shuffle off restores the identity order at the same track.
    shuffled.playAt(shuffled.order[1]);
    const uint64_t playing = shuffled.currentTrack();
    shuffled.setShuffle(false);
    check(!shuffled.shuffle && shuffled.orderIndex == shuffled.index, "unshuffled order matches");
    check(shuffled.currentTrack() == playing, "the playing track survives the toggle");
    shuffled.setShuffle(true);
    check(shuffled.queue[size_t(shuffled.order.front())] == playing, "reshuffle keeps it first");

    // Empty queues and out-of-range starts stay safe.
    QueueState none;
    none.reset({}, 0);
    check(none.empty() && none.currentTrack() == 0 && none.nextPosition(true) == -1, "empty queue");
    QueueState far;
    far.reset(ids, 99);
    check(far.index == -1, "out-of-range start clears");

    // The play-mode mapping.
    check(loopForPlayMode(0) == LoopMode::None, "order mode");
    check(loopForPlayMode(1) == LoopMode::Playlist, "playlist loop mode");
    check(loopForPlayMode(2) == LoopMode::Track, "track loop mode");

    std::cout << "Queue ordering, shuffle and play modes passed\n";
}
