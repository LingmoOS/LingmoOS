// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mprisserver.h"

using namespace Lingmo::base::dbus;

namespace music {

namespace {

constexpr auto kPlayerInterface = "org.mpris.MediaPlayer2.Player";
constexpr auto kTrackListInterface = "org.mpris.MediaPlayer2.TrackList";

std::string statusString(MprisServer::PlaybackStatus status)
{
    switch (status) {
    case MprisServer::PlaybackStatus::Playing:
        return "Playing";
    case MprisServer::PlaybackStatus::Paused:
        return "Paused";
    case MprisServer::PlaybackStatus::Stopped:
        return "Stopped";
    }
    return "Stopped";
}

} // namespace

MprisServer::MprisServer(Connection* bus, const std::string& serviceName, Description description)
    : m_bus(bus)
    , m_serviceName(serviceName)
    , m_description(std::move(description))
    , m_player(bus, "/org/mpris/MediaPlayer2", kPlayerInterface)
    , m_trackList(bus, "/org/mpris/MediaPlayer2", kTrackListInterface)
{
    if (!bus)
        return;
    publishPlayer();
    publishTrackList();
    m_registered = true;
}

MprisServer::~MprisServer() = default;

void MprisServer::setCanControl(bool can) { m_canControl = can; }
void MprisServer::setCanPlay(bool can) { m_canPlay = can; }
void MprisServer::setCanPause(bool can) { m_canPause = can; }
void MprisServer::setCanSeek(bool can) { m_canSeek = can; }
void MprisServer::setCanGoNext(bool can) { m_canNext = can; }
void MprisServer::setCanGoPrevious(bool can) { m_canPrevious = can; }

void MprisServer::setPlaybackStatus(PlaybackStatus status)
{
    m_status = status;
    if (m_bus)
        m_player.emitPropertiesChanged({"PlaybackStatus"});
}

void MprisServer::setVolume(double volume)
{
    m_volume = volume;
    if (m_bus)
        m_player.emitPropertiesChanged({"Volume"});
}

void MprisServer::setPosition(int64_t position)
{
    // Read on demand; not announced.
    (void)position;
}

void MprisServer::setMetadata(const Metadata& metadata)
{
    m_metadata = metadata;
    if (m_bus)
        m_player.emitPropertiesChanged({"Metadata"});
}

void MprisServer::seeked(int64_t position)
{
    if (m_bus)
        m_player.emitSignal("Seeked", position);
}

void MprisServer::publishPlayer()
{
    m_player.addProperty("PlaybackStatus", [this] { return Variant(statusString(m_status)); });
    m_player.addProperty("Metadata", [this] {
        VariantMap map;
        map["mpris:trackid"] = Variant(std::string("/org/lingmo/Music/Track/0"));
        map["xesam:title"] = Variant(m_metadata.title);
        map["xesam:artist"] = Variant(std::vector<std::string>{m_metadata.artist});
        if (!m_metadata.album.empty())
            map["xesam:album"] = Variant(m_metadata.album);
        if (!m_metadata.url.empty())
            map["xesam:url"] = Variant(m_metadata.url);
        map["mpris:length"] = Variant(int64_t(m_metadata.length));
        return Variant(map);
    });
    m_player.addProperty("Volume", [this] { return Variant(m_volume); });
    m_player.addProperty("CanControl", [this] { return Variant(m_canControl); });
    m_player.addProperty("CanPlay", [this] { return Variant(m_canPlay); });
    m_player.addProperty("CanPause", [this] { return Variant(m_canPause); });
    m_player.addProperty("CanSeek", [this] { return Variant(m_canSeek); });
    m_player.addProperty("CanGoNext", [this] { return Variant(m_canNext); });
    m_player.addProperty("CanGoPrevious", [this] { return Variant(m_canPrevious); });
    m_player.addProperty("Position", [this] { return Variant(int64_t(0)); });

    m_player.addMethod("Next", [this] { nextRequested.emit(); });
    m_player.addMethod("Previous", [this] { previousRequested.emit(); });
    m_player.addMethod("Pause", [this] { pauseRequested.emit(); });
    m_player.addMethod("PlayPause", [this] { playPauseRequested.emit(); });
    m_player.addMethod("Stop", [this] { stopRequested.emit(); });
    m_player.addMethod("Play", [this] { playRequested.emit(); });
    m_player.addMethod("Seek", [this](int64_t offset) { seekRequested.emit(offset); });
    m_player.addMethod("SetPosition", [this](const std::string&, int64_t position) { seekRequested.emit(position); });

    m_player.publish();
}

void MprisServer::publishTrackList()
{
    m_trackList.addProperty("Tracks", [] { return Variant(std::vector<std::string>()); });
    m_trackList.addMethod("GetTracksMetadata", [](const std::vector<ObjectPath>&) {
        return std::vector<VariantMap>();
    });
    m_trackList.publish();
}

} // namespace music
