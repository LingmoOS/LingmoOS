// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "library.h"

#include "base/event_loop.h"
#include "base/json.h"
#include "base/paths.h"
#include "coverart.h"

#include <mpv/client.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace music {

namespace {

const char* kAudioExtensions[] = {".mp3", ".flac", ".ogg", ".oga", ".opus", ".m4a",
                                  ".mp4", ".wav",  ".wv",  ".ape", ".wma", nullptr};

bool isAudioFile(const std::string& path)
{
    std::string lower;
    const size_t dot = path.rfind('.');
    if (dot == std::string::npos)
        return false;
    for (size_t i = dot; i < path.size(); ++i)
        lower.push_back(char(std::tolower(static_cast<unsigned char>(path[i]))));
    for (int i = 0; kAudioExtensions[i]; ++i)
        if (lower == kAudioExtensions[i])
            return true;
    return false;
}

// The worker's per-file read: tags, duration and cover through its own mpv
// handle, which needs no audio device (ao=null) and shows nothing (vo=null).
struct ScannedFile
{
    std::string path;
    std::string title;
    std::string artist;
    std::string album;
    std::string genre;
    int duration = 0;
};

ScannedFile scanFile(mpv_handle* mpv, const std::string& path)
{
    ScannedFile result;
    result.path = path;
    const char* load[] = {"loadfile", path.c_str(), "replace", nullptr};
    if (mpv_command(mpv, load) < 0)
        return result;
    // Wait for the file to load (its header read) or the player to go idle
    // again — the file is unreadable, or the scan is cancelling.
    for (int i = 0; i < 100; ++i) { // ~10 s at 100 ms
        mpv_event* event = mpv_wait_event(mpv, 100);
        if (event->event_id == MPV_EVENT_FILE_LOADED || event->event_id == MPV_EVENT_IDLE)
            break;
    }
    // Tags.
    mpv_node metadata;
    if (mpv_get_property(mpv, "metadata", MPV_FORMAT_NODE, &metadata) >= 0) {
        if (metadata.format == MPV_FORMAT_NODE_MAP) {
            mpv_node_list* list = metadata.u.list;
            for (int i = 0; i < list->num; ++i) {
                if (!list->keys[i] || list->values[i].format != MPV_FORMAT_STRING)
                    continue;
                const std::string key(list->keys[i]);
                const std::string value(list->values[i].u.string);
                if (key == "title")
                    result.title = value;
                else if (key == "artist")
                    result.artist = value;
                else if (key == "album")
                    result.album = value;
                else if (key == "genre")
                    result.genre = value;
            }
        }
        mpv_free_node_contents(&metadata);
    }
    double duration = 0;
    if (mpv_get_property(mpv, "duration", MPV_FORMAT_DOUBLE, &duration) >= 0)
        result.duration = int(duration + 0.5);
    const char* stop[] = {"stop", nullptr};
    mpv_command(mpv, stop);
    return result;
}

std::string baseNameOf(const std::string& path)
{
    return std::filesystem::path(path).filename().string();
}

} // namespace

struct MusicLibrary::ScanJob
{
    bool alive = true;
};

MusicLibrary::MusicLibrary()
{
    if (Lingmo::base::EventLoop* loop = Lingmo::base::EventLoop::current())
        m_loop = loop->handle();
    m_stateDir = std::filesystem::path(Lingmo::base::paths::stateHome()) / "lingmo-music-player";
    std::error_code ec;
    std::filesystem::create_directories(m_stateDir, ec);
    // The built-in lists, the default one a real list.
    m_playlists.push_back({kDefaultPlaylistId, "", {}});
}

MusicLibrary::~MusicLibrary()
{
    cancelScan();
}

void MusicLibrary::addFiles(const std::vector<std::string>& paths)
{
    std::vector<std::string> fresh;
    for (const std::string& path : paths) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec))
            continue;
        if (std::filesystem::is_directory(path, ec)) {
            addFolder(path);
            continue;
        }
        if (!isAudioFile(path))
            continue;
        bool known = false;
        for (const Track& track : m_tracks) {
            if (track.path == path) {
                known = true;
                break;
            }
        }
        if (!known)
            fresh.push_back(path);
    }
    if (fresh.empty())
        return;

    // The track lands in the model right away, named after its file; the
    // scan fills the tags and the cover in as each file is read.
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    for (const std::string& path : fresh) {
        Track track;
        track.id = m_nextTrackId++;
        track.path = path;
        track.title = baseNameOf(path);
        track.addedAt = now;
        m_tracks.push_back(track);
    }

    {
        std::lock_guard<std::mutex> lock(m_scanMutex);
        m_pending.insert(m_pending.end(), fresh.begin(), fresh.end());
        m_scanTotal = m_scanDone + int(m_pending.size());
        if (!m_scanActive) {
            m_scan = std::make_unique<ScanJob>();
            m_scanActive = true;
            ScanJob* job = m_scan.get();
            m_worker = std::thread([this, job] {
                mpv_handle* mpv = mpv_create();
                if (mpv) {
                    mpv_set_option_string(mpv, "audio-display", "no");
                    mpv_set_option_string(mpv, "video", "no");
                    mpv_set_option_string(mpv, "vo", "null");
                    mpv_set_option_string(mpv, "ao", "null");
                    mpv_set_option_string(mpv, "pause", "yes");
                    mpv_set_option_string(mpv, "idle", "yes");
                    mpv_initialize(mpv);
                }
                while (true) {
                    std::string next;
                    bool finishing = false;
                    {
                        std::lock_guard<std::mutex> guard(m_scanMutex);
                        if (!job->alive || m_pending.empty()) {
                            finishing = true;
                        } else {
                            next = m_pending.front();
                            m_pending.erase(m_pending.begin());
                        }
                    }
                    if (finishing)
                        break;
                    ScannedFile scanned;
                    if (mpv && job->alive)
                        scanned = scanFile(mpv, next);
                    const std::string cover = job->alive ? coverart::findCover(next) : std::string();
                    m_loop.post([this, scanned, cover] {
                        applyScanResult(scanned.path, scanned.title, scanned.artist, scanned.album,
                                        scanned.genre, scanned.duration, cover);
                    });
                }
                if (mpv)
                    mpv_terminate_destroy(mpv);
                m_loop.post([this, job] {
                    std::lock_guard<std::mutex> guard(m_scanMutex);
                    if (job->alive) {
                        m_scanActive = false;
                        m_scanTotal = 0;
                        m_scanDone = 0;
                        if (onScanFinished)
                            onScanFinished();
                        save();
                    }
                });
            });
        }
    }
    if (onLibraryChanged)
        onLibraryChanged();
    save();
}

void MusicLibrary::addFolder(const std::string& folder)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec))
        return;
    std::vector<std::string> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder, ec)) {
        if (entry.is_regular_file(ec))
            files.push_back(entry.path().string());
    }
    addFiles(files);
}

void MusicLibrary::cancelScan()
{
    {
        std::lock_guard<std::mutex> lock(m_scanMutex);
        if (m_scan)
            m_scan->alive = false;
        m_pending.clear();
        m_scanTotal = 0;
    }
    if (m_worker.joinable())
        m_worker.join();
    m_scan.reset();
    m_scanActive = false;
}

const Track* MusicLibrary::track(uint64_t id) const
{
    for (const Track& track : m_tracks)
        if (track.id == id)
            return &track;
    return nullptr;
}

Track* MusicLibrary::mutableTrack(uint64_t id)
{
    for (Track& track : m_tracks)
        if (track.id == id)
            return &track;
    return nullptr;
}

const Track* MusicLibrary::trackByPath(const std::string& path) const
{
    for (const Track& track : m_tracks)
        if (track.path == path)
            return &track;
    return nullptr;
}

void MusicLibrary::applyScanResult(const std::string& path, const std::string& title,
                                   const std::string& artist, const std::string& album,
                                   const std::string& genre, int duration, const std::string& cover)
{
    ++m_scanDone;
    Track* track = nullptr;
    for (Track& candidate : m_tracks) {
        if (candidate.path == path) {
            track = &candidate;
            break;
        }
    }
    if (track) {
        if (!title.empty())
            track->title = title;
        track->artist = artist;
        track->album = album;
        track->genre = genre;
        if (duration > 0)
            track->duration = duration;
        track->coverPath = cover;
        if (onTrackAdded)
            onTrackAdded(*track);
    }
    if (onScanProgress)
        onScanProgress(m_scanDone, m_scanTotal);
    save();
}

std::vector<Track> MusicLibrary::favorites() const
{
    std::vector<Track> result;
    for (const Track& track : m_tracks)
        if (track.liked)
            result.push_back(track);
    return result;
}

std::vector<Track> MusicLibrary::recents() const
{
    std::vector<const Track*> played;
    for (const Track& track : m_tracks)
        if (track.lastPlayedAt > 0)
            played.push_back(&track);
    std::sort(played.begin(), played.end(), [](const Track* a, const Track* b) {
        return a->lastPlayedAt > b->lastPlayedAt;
    });
    if (played.size() > 100)
        played.resize(100);
    std::vector<Track> result;
    for (const Track* track : played)
        result.push_back(*track);
    return result;
}

const Playlist* MusicLibrary::playlist(uint64_t id) const
{
    for (const Playlist& playlist : m_playlists)
        if (playlist.id == id)
            return &playlist;
    return nullptr;
}

Playlist* MusicLibrary::playlist(uint64_t id)
{
    for (Playlist& playlist : m_playlists)
        if (playlist.id == id)
            return &playlist;
    return nullptr;
}

void MusicLibrary::setLiked(uint64_t trackId, bool liked)
{
    if (Track* track = mutableTrack(trackId)) {
        track->liked = liked;
        if (onLibraryChanged)
            onLibraryChanged();
        save();
    }
}

void MusicLibrary::markPlayed(uint64_t trackId)
{
    if (Track* track = mutableTrack(trackId)) {
        track->lastPlayedAt = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count();
        save();
    }
}

void MusicLibrary::removeTrack(uint64_t trackId)
{
    auto it = std::find_if(m_tracks.begin(), m_tracks.end(),
                           [trackId](const Track& t) { return t.id == trackId; });
    if (it == m_tracks.end())
        return;
    m_tracks.erase(it);
    for (Playlist& playlist : m_playlists) {
        playlist.trackIds.erase(std::remove(playlist.trackIds.begin(), playlist.trackIds.end(), trackId),
                                playlist.trackIds.end());
    }
    if (onLibraryChanged)
        onLibraryChanged();
    save();
}

uint64_t MusicLibrary::createPlaylist(const std::string& name)
{
    const uint64_t id = m_nextPlaylistId++;
    m_playlists.push_back({id, name, {}});
    if (onLibraryChanged)
        onLibraryChanged();
    save();
    return id;
}

void MusicLibrary::renamePlaylist(uint64_t playlistId, const std::string& name)
{
    if (Playlist* playlist = this->playlist(playlistId)) {
        playlist->name = name;
        if (onLibraryChanged)
            onLibraryChanged();
        save();
    }
}

void MusicLibrary::deletePlaylist(uint64_t playlistId)
{
    if (playlistId == kDefaultPlaylistId)
        return;
    auto it = std::find_if(m_playlists.begin(), m_playlists.end(),
                           [playlistId](const Playlist& p) { return p.id == playlistId; });
    if (it != m_playlists.end()) {
        m_playlists.erase(it);
        if (onLibraryChanged)
            onLibraryChanged();
        save();
    }
}

void MusicLibrary::addToPlaylist(uint64_t playlistId, uint64_t trackId)
{
    if (Playlist* playlist = this->playlist(playlistId)) {
        if (std::find(playlist->trackIds.begin(), playlist->trackIds.end(), trackId)
            == playlist->trackIds.end())
            playlist->trackIds.push_back(trackId);
        if (onLibraryChanged)
            onLibraryChanged();
        save();
    }
}

void MusicLibrary::removeFromPlaylist(uint64_t playlistId, uint64_t trackId)
{
    if (Playlist* playlist = this->playlist(playlistId)) {
        playlist->trackIds.erase(std::remove(playlist->trackIds.begin(), playlist->trackIds.end(), trackId),
                                 playlist->trackIds.end());
        if (onLibraryChanged)
            onLibraryChanged();
        save();
    }
}

std::vector<uint64_t> MusicLibrary::defaultQueue() const
{
    if (const Playlist* playlist = this->playlist(kDefaultPlaylistId)) {
        if (!playlist->trackIds.empty())
            return playlist->trackIds;
    }
    std::vector<uint64_t> ids;
    for (const Track& track : m_tracks)
        ids.push_back(track.id);
    return ids;
}

std::string MusicLibrary::stateFilePath() const
{
    return (std::filesystem::path(m_stateDir) / "library.json").string();
}

void MusicLibrary::setStateDirectory(const std::string& directory)
{
    m_stateDir = directory;
}

bool MusicLibrary::save() const
{
    Lingmo::base::json::Value root = Lingmo::base::json::Value::object();
    Lingmo::base::json::Value::Array trackArray;
    for (const Track& track : m_tracks) {
        Lingmo::base::json::Value value = Lingmo::base::json::Value::object();
        value.insert("id", int64_t(track.id));
        value.insert("path", track.path);
        value.insert("title", track.title);
        value.insert("artist", track.artist);
        value.insert("album", track.album);
        value.insert("genre", track.genre);
        value.insert("duration", double(track.duration));
        value.insert("addedAt", track.addedAt);
        value.insert("lastPlayedAt", track.lastPlayedAt);
        value.insert("cover", track.coverPath);
        value.insert("liked", track.liked);
        trackArray.push_back(value);
    }
    root.insert("tracks", trackArray);
    root.insert("nextTrackId", int64_t(m_nextTrackId));
    Lingmo::base::json::Value::Array playlistArray;
    for (const Playlist& playlist : m_playlists) {
        Lingmo::base::json::Value value = Lingmo::base::json::Value::object();
        value.insert("id", int64_t(playlist.id));
        value.insert("name", playlist.name);
        Lingmo::base::json::Value::Array ids;
        for (uint64_t trackId : playlist.trackIds)
            ids.push_back(int64_t(trackId));
        value.insert("tracks", ids);
        value.insert("nextPlaylistId", int64_t(m_nextPlaylistId));
        playlistArray.push_back(value);
    }
    root.insert("playlists", playlistArray);

    std::error_code ec;
    std::filesystem::create_directories(m_stateDir, ec);
    std::ofstream file(stateFilePath(), std::ios::trunc);
    if (!file)
        return false;
    file << root.serialize();
    return bool(file);
}

bool MusicLibrary::load()
{
    std::ifstream file(stateFilePath());
    if (!file)
        return false;
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto root = Lingmo::base::json::Value::parse(text);
    if (!root || !root->isObject())
        return false;
    m_tracks.clear();
    m_playlists.clear();
    m_nextTrackId = 1;
    m_nextPlaylistId = kDefaultPlaylistId + 1;
    for (const auto& value : root->operator[]("tracks").toArray()) {
        Track track;
        track.id = uint64_t(value["id"].toInt());
        track.path = value["path"].toString();
        track.title = value["title"].toString();
        track.artist = value["artist"].toString();
        track.album = value["album"].toString();
        track.genre = value["genre"].toString();
        track.duration = int(value["duration"].toInt());
        track.addedAt = value["addedAt"].toInt();
        track.lastPlayedAt = value["lastPlayedAt"].toInt();
        track.coverPath = value["cover"].toString();
        track.liked = value["liked"].toBool();
        if (!track.path.empty()) {
            m_tracks.push_back(track);
            m_nextTrackId = std::max(m_nextTrackId, track.id + 1);
        }
    }
    for (const auto& value : root->operator[]("playlists").toArray()) {
        Playlist playlist;
        playlist.id = uint64_t(value["id"].toInt());
        playlist.name = value["name"].toString();
        for (const auto& id : value["tracks"].toArray())
            playlist.trackIds.push_back(uint64_t(id.toInt()));
        m_playlists.push_back(playlist);
        m_nextPlaylistId = std::max(m_nextPlaylistId, playlist.id + 1);
    }
    // The default list always exists.
    if (!this->playlist(kDefaultPlaylistId))
        m_playlists.push_back({kDefaultPlaylistId, "", {}});
    if (onLibraryChanged)
        onLibraryChanged();
    return true;
}

} // namespace music
