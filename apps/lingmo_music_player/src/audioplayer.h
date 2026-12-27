// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A lightweight audio player over libmpv's asynchronous client API. It plays
// one file at a time and reports playback state, position and metadata
// through signals, so the UI never blocks on mpv. The handle lives on the
// loop's thread; mpv's callbacks are marshalled back through post().

#pragma once

#include "base/event_loop.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct mpv_handle;

namespace music {

enum class PlaybackState { Stopped, Playing, Paused };
enum class LoopMode { None, Track, Playlist };

// A track's metadata, as read from the file or its tags.
struct TrackMetadata
{
    std::string title;
    std::string artist;
    std::string album;
    std::string path;      // the file
    int64_t duration = 0;  // seconds
};

// Plays audio files. Calls never block; results arrive through signals.
class AudioPlayer
{
public:
    // An output device from mpv's list: "auto" first.
    struct AudioDevice
    {
        std::string name;
        std::string description;
    };

    AudioPlayer();
    ~AudioPlayer();

    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // Opens and plays `path` (replacing the current track).
    void play(const std::string& path);
    // Toggles between playing and paused; no-op when stopped.
    void togglePause();
    void pause();
    void resume();
    void stop();
    // Seek to `seconds`.
    void seek(double seconds);
    // 0..100, and beyond 100 for software boost.
    void setVolume(double volume);
    void setLoop(LoopMode mode);

    // The output device: mpv's enumerated list, and which one plays now.
    std::vector<AudioDevice> audioDevices() const;
    void setAudioDevice(const std::string& name);
    std::string audioDevice() const;

    PlaybackState state() const { return m_state; }
    double position() const { return m_position; }
    double duration() const { return m_duration; }
    double volume() const { return m_volume; }
    LoopMode loop() const { return m_loop; }
    const TrackMetadata& metadata() const { return m_metadata; }

    // Fired from the loop's thread.
    std::function<void()> onStateChanged;
    std::function<void(double position, double duration)> onPositionChanged;
    std::function<void(const TrackMetadata&)> onMetadataChanged;
    std::function<void()> onEndReached;

private:
    void observe();
    void pollEvents();

    mpv_handle* m_mpv = nullptr;
    Lingmo::base::LoopHandle m_loopHandle;
    PlaybackState m_state = PlaybackState::Stopped;
    double m_position = 0;
    double m_duration = 0;
    double m_volume = 100;
    LoopMode m_loop = LoopMode::None;
    std::string m_audioDevice = "auto";
    TrackMetadata m_metadata;
    std::string m_currentPath;
};

} // namespace music
