// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The music player's MPRIS face (org.mpris.MediaPlayer2.lingmo-music), so the
// Control Center's media controls drive it. Adapted from the video player's
// MprisServer: the window sets the state, requests come back as signals.

#pragma once

#include "base/dbus.h"
#include "base/signal.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace music {

class MprisServer
{
public:
    enum class PlaybackStatus { Playing, Paused, Stopped };

    struct Metadata
    {
        std::string trackId;  // an object path
        std::string title;
        std::string artist;
        std::string album;
        int64_t length = 0;   // microseconds
        std::string url;
    };

    struct Description
    {
        std::string identity;
        std::string desktopEntry;
        bool hasTrackList = false;
    };

    MprisServer(Lingmo::base::dbus::Connection* bus, const std::string& serviceName, Description description);
    ~MprisServer();

    MprisServer(const MprisServer&) = delete;
    MprisServer& operator=(const MprisServer&) = delete;

    bool isRegistered() const { return m_registered; }

    void setCanControl(bool can);
    void setCanPlay(bool can);
    void setCanPause(bool can);
    void setCanSeek(bool can);
    void setCanGoNext(bool can);
    void setCanGoPrevious(bool can);
    void setPlaybackStatus(PlaybackStatus status);
    void setVolume(double volume);  // 0..1
    void setPosition(int64_t position);  // microseconds
    void setMetadata(const Metadata& metadata);
    void seeked(int64_t position);

    Lingmo::base::Signal<> playRequested;
    Lingmo::base::Signal<> pauseRequested;
    Lingmo::base::Signal<> playPauseRequested;
    Lingmo::base::Signal<> nextRequested;
    Lingmo::base::Signal<> previousRequested;
    Lingmo::base::Signal<int64_t> seekRequested;  // microseconds
    Lingmo::base::Signal<double> volumeRequested; // 0..1
    Lingmo::base::Signal<> stopRequested;
    Lingmo::base::Signal<> quitRequested;
    Lingmo::base::Signal<> raiseRequested;

private:
    void publishPlayer();
    void publishTrackList();

    Lingmo::base::dbus::Connection* m_bus;
    std::string m_serviceName;
    Description m_description;
    Lingmo::base::dbus::Object m_player;
    Lingmo::base::dbus::Object m_trackList;
    bool m_registered = false;
    PlaybackStatus m_status = PlaybackStatus::Stopped;
    double m_volume = 1;
    Metadata m_metadata;
    bool m_canControl = true;
    bool m_canPlay = false;
    bool m_canPause = false;
    bool m_canSeek = false;
    bool m_canNext = false;
    bool m_canPrevious = false;
};

} // namespace music
