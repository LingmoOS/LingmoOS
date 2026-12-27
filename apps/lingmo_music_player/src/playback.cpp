// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "playback.h"

#include <algorithm>
#include <chrono>
#include <random>

namespace music {

// ---- QueueState ----------------------------------------------------------

void QueueState::reset(const std::vector<uint64_t>& trackIds, int startIndex)
{
    queue = trackIds;
    index = queue.empty() || startIndex < 0 || startIndex >= int(queue.size()) ? -1 : startIndex;
    orderIndex = -1;
    order.clear();
    if (!shuffle) {
        for (int i = 0; i < int(queue.size()); ++i)
            order.push_back(i);
        if (index >= 0)
            orderIndex = index;
        return;
    }
    // Shuffled: the whole queue in random order, the starting track first.
    order.resize(queue.size());
    for (int i = 0; i < int(order.size()); ++i)
        order[i] = i;
    static std::mt19937 random(uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::shuffle(order.begin(), order.end(), random);
    if (index >= 0) {
        auto it = std::find(order.begin(), order.end(), index);
        if (it != order.end())
            std::swap(order.front(), *it);
        orderIndex = 0;
    }
}

void QueueState::setShuffle(bool enabled)
{
    if (shuffle == enabled)
        return;
    shuffle = enabled;
    order.clear();
    if (!enabled) {
        for (int i = 0; i < int(queue.size()); ++i)
            order.push_back(i);
        orderIndex = index;
        return;
    }
    order.resize(queue.size());
    for (int i = 0; i < int(order.size()); ++i)
        order[i] = i;
    static std::mt19937 random(uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::shuffle(order.begin(), order.end(), random);
    if (index >= 0) {
        auto it = std::find(order.begin(), order.end(), index);
        if (it != order.end())
            std::swap(order.front(), *it);
        orderIndex = 0;
    }
}

int QueueState::nextPosition(bool wrap) const
{
    if (queue.empty())
        return -1;
    if (orderIndex + 1 < int(order.size()))
        return order[orderIndex + 1];
    // Ran off the end of the order.
    if (wrap && !order.empty())
        return order.front();
    return -1;
}

int QueueState::previousPosition(bool wrap) const
{
    if (queue.empty() || order.empty())
        return -1;
    if (orderIndex > 0)
        return order[orderIndex - 1];
    if (wrap)
        return order.back();
    return -1;
}

void QueueState::playAt(int position)
{
    if (position < 0 || position >= int(queue.size()))
        return;
    index = position;
    auto it = std::find(order.begin(), order.end(), position);
    orderIndex = it == order.end() ? 0 : int(it - order.begin());
}

uint64_t QueueState::currentTrack() const
{
    if (index < 0 || index >= int(queue.size()))
        return 0;
    return queue[size_t(index)];
}

// ---- PlaybackController ---------------------------------------------------

PlaybackController::PlaybackController(MusicLibrary& library)
    : m_library(library)
{
    m_player.onStateChanged = [this] {
        if (onStateChanged)
            onStateChanged();
    };
    m_player.onPositionChanged = [this](double position, double duration) {
        if (onPositionChanged)
            onPositionChanged(position, duration);
    };
    m_player.onMetadataChanged = [this](const TrackMetadata& metadata) {
        updateMprisMetadata(metadata);
        if (onMetadataChanged)
            onMetadataChanged(metadata);
    };
    m_player.onEndReached = [this] {
        // Single-track repeat already loops inside mpv; end-of-file here
        // means the track finished.
        if (m_loop == LoopMode::None) {
            m_player.stop();
            if (onStateChanged)
                onStateChanged();
            return;
        }
        next();
    };
}

PlaybackController::~PlaybackController() = default;

void PlaybackController::playQueue(const std::vector<uint64_t>& trackIds, int startIndex)
{
    m_state.reset(trackIds, startIndex);
    if (onQueueChanged)
        onQueueChanged();
    if (uint64_t id = m_state.currentTrack())
        startTrack(id);
    else if (onTrackChanged)
        onTrackChanged(0);
}

void PlaybackController::playTrack(uint64_t trackId)
{
    if (!trackId)
        return;
    playQueue({trackId}, 0);
}

void PlaybackController::playNext(uint64_t trackId)
{
    if (!trackId)
        return;
    if (m_state.empty()) {
        playTrack(trackId);
        return;
    }
    const int insert = std::min(m_state.index + 1, int(m_state.queue.size()));
    m_state.queue.insert(m_state.queue.begin() + insert, trackId);
    m_state.reset(m_state.queue, m_state.index);
    if (onQueueChanged)
        onQueueChanged();
}

void PlaybackController::startTrack(uint64_t trackId)
{
    m_current = trackId;
    if (const Track* track = m_library.track(trackId)) {
        m_player.play(track->path);
        m_library.markPlayed(trackId);
    }
    if (onTrackChanged)
        onTrackChanged(trackId);
}

void PlaybackController::next()
{
    const int position = m_state.nextPosition(m_loop == LoopMode::Playlist);
    if (position < 0) {
        m_player.stop();
        if (onStateChanged)
            onStateChanged();
        return;
    }
    m_state.playAt(position);
    if (onQueueChanged)
        onQueueChanged();
    if (uint64_t id = m_state.currentTrack())
        startTrack(id);
}

void PlaybackController::previous()
{
    const int position = m_state.previousPosition(m_loop == LoopMode::Playlist);
    if (position < 0)
        return;
    m_state.playAt(position);
    if (onQueueChanged)
        onQueueChanged();
    if (uint64_t id = m_state.currentTrack())
        startTrack(id);
}

void PlaybackController::togglePause()
{
    m_player.togglePause();
}

void PlaybackController::setVolume(double volume)
{
    m_player.setVolume(volume);
}

void PlaybackController::setShuffle(bool shuffle)
{
    m_state.setShuffle(shuffle);
    if (onQueueChanged)
        onQueueChanged();
}

void PlaybackController::setLoop(LoopMode mode)
{
    m_loop = mode;
    m_player.setLoop(mode == LoopMode::Track ? LoopMode::Track : LoopMode::None);
}

uint64_t PlaybackController::currentTrackId() const
{
    return m_current ? m_current : m_state.currentTrack();
}

void PlaybackController::updateMprisMetadata(const TrackMetadata& metadata)
{
    // The library knows more about this track (its album, its cover) than
    // mpv's own tags alone; nothing to do here beyond what the window wires
    // to MPRIS, kept for symmetry with the other forwarding signals.
    (void)metadata;
}

} // namespace music
