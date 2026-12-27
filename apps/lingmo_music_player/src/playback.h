// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The playback controller: the queue being played, the shuffle order over
// it, the loop mode, and the wiring into AudioPlayer and the library. The
// ordering itself lives in QueueState, a plain value with no mpv and no
// threads, so the sequences a user gets are unit-testable on their own.

#pragma once

#include "audioplayer.h"
#include "library.h"

#include <cstdint>
#include <vector>

namespace music {

// The queue and its traversal. `queue` holds the track ids in display order;
// `order` is the positions visited, identity when shuffle is off.
struct QueueState
{
    std::vector<uint64_t> queue;
    int index = -1; // the current position in queue; -1 for none
    std::vector<int> order;
    int orderIndex = -1;
    bool shuffle = false;

    void reset(const std::vector<uint64_t>& trackIds, int startIndex);
    void setShuffle(bool enabled);
    // The position the next/previous track is at: -1 when there is none
    // (queue exhausted without playlist looping). `wrap` is playlist repeat.
    int nextPosition(bool wrap) const;
    int previousPosition(bool wrap) const;
    // Plays the position: sets index and orderIndex.
    void playAt(int position);
    bool empty() const { return queue.empty(); }
    uint64_t currentTrack() const;
};

class PlaybackController
{
public:
    explicit PlaybackController(MusicLibrary& library);
    ~PlaybackController();

    PlaybackController(const PlaybackController&) = delete;
    PlaybackController& operator=(const PlaybackController&) = delete;

    // Replaces the queue and starts `startIndex` of it.
    void playQueue(const std::vector<uint64_t>& trackIds, int startIndex = 0);
    // Plays one track as a queue of its own.
    void playTrack(uint64_t trackId);
    // Inserts a track after the current one ("下一首播放").
    void playNext(uint64_t trackId);

    void next();
    void previous();
    void togglePause();

    void seek(double seconds) { m_player.seek(seconds); }
    void setVolume(double volume);
    double volume() const { return m_player.volume(); }

    void setShuffle(bool shuffle);
    bool shuffle() const { return m_state.shuffle; }
    void setLoop(LoopMode mode);
    LoopMode loop() const { return m_loop; }

    uint64_t currentTrackId() const;
    const QueueState& state() const { return m_state; }
    AudioPlayer& player() { return m_player; }

    std::function<void()> onQueueChanged;
    std::function<void(uint64_t)> onTrackChanged;
    // Forwarded from the player, plus the track id when known.
    std::function<void()> onStateChanged;
    std::function<void(double, double)> onPositionChanged;
    std::function<void(const TrackMetadata&)> onMetadataChanged;

private:
    void startTrack(uint64_t trackId);
    void updateMprisMetadata(const TrackMetadata& metadata);

    MusicLibrary& m_library;
    AudioPlayer m_player;
    QueueState m_state;
    LoopMode m_loop = LoopMode::None;
    uint64_t m_current = 0;
};

} // namespace music
