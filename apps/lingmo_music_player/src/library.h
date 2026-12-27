// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The music library: the imported tracks, their playlists and the scanner
// that reads tags through libmpv. The model lives on the main thread; a
// worker thread scans new files one by one and posts the results back
// through the event loop, like AudioPlayer does for mpv's own callbacks.
// Everything persists as JSON under ~/.local/state/lingmo-music-player.

#pragma once

#include "base/event_loop.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace music {

struct Track
{
    uint64_t id = 0;
    std::string path;
    std::string title;
    std::string artist;
    std::string album;
    std::string genre;
    int duration = 0;        // seconds
    int64_t addedAt = 0;     // epoch milliseconds
    int64_t lastPlayedAt = 0;
    std::string coverPath;
    bool liked = false;
};

// The three built-in lists live at fixed ids: favourites and recents are
// derived from the tracks, the default list is a real one the user plays.
constexpr uint64_t kFavoritesPlaylistId = 1;
constexpr uint64_t kRecentPlaylistId = 2;
constexpr uint64_t kDefaultPlaylistId = 3;

struct Playlist
{
    uint64_t id = 0;
    std::string name;
    std::vector<uint64_t> trackIds;
};

class MusicLibrary
{
public:
    MusicLibrary();
    ~MusicLibrary();

    MusicLibrary(const MusicLibrary&) = delete;
    MusicLibrary& operator=(const MusicLibrary&) = delete;

    // ---- importing --------------------------------------------------------

    // Adds audio files (or folders, scanned recursively) to the library.
    // Already-known paths are skipped; new ones are scanned on a worker
    // thread, which reads title, artist, album, genre, duration and cover.
    // Empty named tracks keep the file name until scanned.
    void addFiles(const std::vector<std::string>& paths);
    void addFolder(const std::string& folder);

    bool isScanning() const { return m_scanTotal > 0; }
    void cancelScan();

    // ---- access (main thread) ---------------------------------------------

    const std::vector<Track>& tracks() const { return m_tracks; }
    const Track* track(uint64_t id) const;

    std::vector<Track> favorites() const;
    std::vector<Track> recents() const; // last played first, capped

    const std::vector<Playlist>& playlists() const { return m_playlists; }
    const Playlist* playlist(uint64_t id) const;
    Playlist* playlist(uint64_t id);

    // ---- changes ----------------------------------------------------------

    void setLiked(uint64_t trackId, bool liked);
    void markPlayed(uint64_t trackId);
    void removeTrack(uint64_t trackId); // from the library and every list

    uint64_t createPlaylist(const std::string& name);
    void renamePlaylist(uint64_t playlistId, const std::string& name);
    void deletePlaylist(uint64_t playlistId); // built-ins are kept
    void addToPlaylist(uint64_t playlistId, uint64_t trackId);
    void removeFromPlaylist(uint64_t playlistId, uint64_t trackId);

    // Default queue: what "本地文件"/"正在播放" plays when nothing specific
    // was chosen. The default list when it has tracks, else all of them.
    std::vector<uint64_t> defaultQueue() const;

    // ---- persistence ------------------------------------------------------

    std::string stateFilePath() const;
    bool save() const;
    bool load();
    // Where state lives; the tests point this at a scratch directory.
    void setStateDirectory(const std::string& directory);

    // ---- signals ----------------------------------------------------------

    // A scanned file landed in the library (main thread).
    std::function<void(const Track&)> onTrackAdded;
    // Progress of a scan, imported of total (main thread).
    std::function<void(int imported, int total)> onScanProgress;
    // The scan finished (main thread).
    std::function<void()> onScanFinished;
    // Any structural change: likes, lists, removals (main thread).
    std::function<void()> onLibraryChanged;

private:
    struct ScanJob;

    Track* mutableTrack(uint64_t id);
    const Track* trackByPath(const std::string& path) const;
    void applyScanResult(const std::string& path, const std::string& title, const std::string& artist,
                         const std::string& album, const std::string& genre, int duration,
                         const std::string& cover);

    std::vector<Track> m_tracks;
    std::vector<Playlist> m_playlists;
    uint64_t m_nextTrackId = 1;
    uint64_t m_nextPlaylistId = kDefaultPlaylistId + 1;

    // The scan worker and its pending paths, guarded by m_scanMutex; the
    // worker posts results onto the loop captured at construction.
    std::unique_ptr<ScanJob> m_scan;
    std::vector<std::string> m_pending;
    int m_scanTotal = 0;
    int m_scanDone = 0;
    bool m_scanActive = false;
    Lingmo::base::LoopHandle m_loop;
    std::thread m_worker;
    std::mutex m_scanMutex;
    std::string m_stateDir;
};

} // namespace music
