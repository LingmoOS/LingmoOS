// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audioplayer.h"

#include "base/event_loop.h"

#include <mpv/client.h>

#include <cstring>
#include <string>

namespace music {

namespace {

std::string propertyString(mpv_handle* mpv, const char* name)
{
    char* value = nullptr;
    if (mpv_get_property(mpv, name, MPV_FORMAT_STRING, &value) < 0 || !value)
        return {};
    std::string result(value);
    mpv_free(value);
    return result;
}

double propertyDouble(mpv_handle* mpv, const char* name)
{
    double value = 0;
    if (mpv_get_property(mpv, name, MPV_FORMAT_DOUBLE, &value) < 0)
        return 0;
    return value;
}

} // namespace

AudioPlayer::AudioPlayer()
{
    m_mpv = mpv_create();
    if (!m_mpv)
        return;
    mpv_set_option_string(m_mpv, "audio-display", "no"); // no album-art window
    mpv_set_option_string(m_mpv, "video", "no");
    mpv_set_option_string(m_mpv, "vo", "null"); // no video output needed
    mpv_set_option_string(m_mpv, "idle", "yes");
    if (mpv_initialize(m_mpv) < 0) {
        mpv_terminate_destroy(m_mpv);
        m_mpv = nullptr;
        return;
    }
    // Request playback state and position updates.
    mpv_observe_property(m_mpv, 0, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, 0, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, 0, "metadata", MPV_FORMAT_NODE);
    // Save the loop's handle for mpv's threads: the wakeup callback runs on
    // mpv's own thread, where EventLoop::current() is null.
    if (Lingmo::base::EventLoop* loop = Lingmo::base::EventLoop::current())
        m_loopHandle = loop->handle();
    // Wake our loop when mpv has events.
    mpv_set_wakeup_callback(m_mpv, [](void* data) {
        auto* self = static_cast<AudioPlayer*>(data);
        self->m_loopHandle.post([self] { self->pollEvents(); });
    }, this);
    setVolume(100);
}

AudioPlayer::~AudioPlayer()
{
    if (m_mpv) {
        mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
        mpv_terminate_destroy(m_mpv);
    }
}

void AudioPlayer::play(const std::string& path)
{
    if (!m_mpv)
        return;
    m_currentPath = path;
    const char* cmd[] = {"loadfile", path.c_str(), "replace", nullptr};
    mpv_command(m_mpv, cmd);
    m_state = PlaybackState::Playing;
    if (onStateChanged)
        onStateChanged();
}

void AudioPlayer::togglePause()
{
    if (m_state == PlaybackState::Stopped)
        return;
    if (m_state == PlaybackState::Playing)
        pause();
    else
        resume();
}

void AudioPlayer::pause()
{
    if (!m_mpv || m_state != PlaybackState::Playing)
        return;
    mpv_set_property_string(m_mpv, "pause", "yes");
    m_state = PlaybackState::Paused;
    if (onStateChanged)
        onStateChanged();
}

void AudioPlayer::resume()
{
    if (!m_mpv || m_state != PlaybackState::Paused)
        return;
    mpv_set_property_string(m_mpv, "pause", "no");
    m_state = PlaybackState::Playing;
    if (onStateChanged)
        onStateChanged();
}

void AudioPlayer::stop()
{
    if (!m_mpv)
        return;
    const char* cmd[] = {"stop", nullptr};
    mpv_command(m_mpv, cmd);
    m_state = PlaybackState::Stopped;
    m_position = 0;
    m_duration = 0;
    if (onStateChanged)
        onStateChanged();
}

void AudioPlayer::seek(double seconds)
{
    if (!m_mpv)
        return;
    const std::string target = std::to_string(seconds);
    const char* cmd[] = {"seek", target.c_str(), "absolute", nullptr};
    mpv_command(m_mpv, cmd);
}

void AudioPlayer::setVolume(double volume)
{
    m_volume = volume;
    if (!m_mpv)
        return;
    const double clamped = volume > 100 ? 100 + (volume - 100) / 100 : volume; // soft boost
    double value = clamped;
    mpv_set_property(m_mpv, "volume", MPV_FORMAT_DOUBLE, &value);
}

void AudioPlayer::setLoop(LoopMode mode)
{
    m_loop = mode;
    if (!m_mpv)
        return;
    const char* value = mode == LoopMode::Track ? "inf" : "no";
    mpv_set_property_string(m_mpv, "loop-file", value);
}

std::vector<AudioPlayer::AudioDevice> AudioPlayer::audioDevices() const
{
    std::vector<AudioDevice> devices;
    if (!m_mpv)
        return devices;
    mpv_node list;
    if (mpv_get_property(m_mpv, "audio-device-list", MPV_FORMAT_NODE, &list) < 0)
        return devices;
    if (list.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < list.u.list->num; ++i) {
            const mpv_node& entry = list.u.list->values[i];
            AudioDevice device;
            if (entry.format == MPV_FORMAT_NODE_MAP) {
                for (int j = 0; j < entry.u.list->num; ++j) {
                    const char* key = entry.u.list->keys[j];
                    const mpv_node& value = entry.u.list->values[j];
                    if (value.format != MPV_FORMAT_STRING || !key)
                        continue;
                    if (std::strcmp(key, "name") == 0)
                        device.name = value.u.string;
                    else if (std::strcmp(key, "description") == 0)
                        device.description = value.u.string;
                }
                devices.push_back(device);
            }
        }
    }
    mpv_free_node_contents(&list);
    return devices;
}

void AudioPlayer::setAudioDevice(const std::string& name)
{
    m_audioDevice = name;
    if (!m_mpv)
        return;
    mpv_set_property_string(m_mpv, "audio-device", name.c_str());
}

std::string AudioPlayer::audioDevice() const
{
    return m_audioDevice;
}

void AudioPlayer::pollEvents()
{
    if (!m_mpv)
        return;
    while (true) {
        mpv_event* event = mpv_wait_event(m_mpv, 0);
        if (event->event_id == MPV_EVENT_NONE)
            break;
        if (event->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            auto* prop = static_cast<mpv_event_property*>(event->data);
            if (std::strcmp(prop->name, "pause") == 0) {
                const bool paused = prop->format == MPV_FORMAT_FLAG ? *static_cast<int*>(prop->data) != 0 : false;
                if (m_state != PlaybackState::Stopped) {
                    const PlaybackState next = paused ? PlaybackState::Paused : PlaybackState::Playing;
                    if (next != m_state) {
                        m_state = next;
                        if (onStateChanged)
                            onStateChanged();
                    }
                }
            } else if (std::strcmp(prop->name, "time-pos") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    m_position = *static_cast<double*>(prop->data);
                    if (onPositionChanged)
                        onPositionChanged(m_position, m_duration);
                }
            } else if (std::strcmp(prop->name, "duration") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    m_duration = *static_cast<double*>(prop->data);
                    if (onPositionChanged)
                        onPositionChanged(m_position, m_duration);
                }
            } else if (std::strcmp(prop->name, "eof-reached") == 0) {
                if (prop->format == MPV_FORMAT_FLAG && *static_cast<int*>(prop->data) && m_loop != LoopMode::Track) {
                    m_state = PlaybackState::Stopped;
                    if (onEndReached)
                        onEndReached();
                }
            } else if (std::strcmp(prop->name, "metadata") == 0 && prop->format == MPV_FORMAT_NODE) {
                mpv_node* node = static_cast<mpv_node*>(prop->data);
                if (node && node->format == MPV_FORMAT_NODE_MAP) {
                    m_metadata = TrackMetadata{};
                    m_metadata.path = m_currentPath;
                    mpv_node_list* list = node->u.list;
                    for (int i = 0; i < list->num; ++i) {
                        const char* key = list->keys[i];
                        const mpv_node& value = list->values[i];
                        if (!key || value.format != MPV_FORMAT_STRING)
                            continue;
                        const std::string name(key);
                        const std::string text(value.u.string);
                        if (name == "title")
                            m_metadata.title = text;
                        else if (name == "artist")
                            m_metadata.artist = text;
                        else if (name == "album")
                            m_metadata.album = text;
                    }
                    if (m_metadata.title.empty())
                        m_metadata.title = m_currentPath;
                    m_metadata.duration = int64_t(propertyDouble(m_mpv, "duration"));
                    if (onMetadataChanged)
                        onMetadataChanged(m_metadata);
                }
            }
        } else if (event->event_id == MPV_EVENT_END_FILE) {
            // Reached the end of a track.
            auto* endFile = static_cast<mpv_event_end_file*>(event->data);
            (void)endFile;
        }
    }
}

} // namespace music
