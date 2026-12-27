// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The track list the player shows everywhere: a virtualised ListView of
// rows with the playing indicator, a thumbnail, the title, the artist, the
// duration and a ⋯ menu. The list owns row visuals only; what a row does —
// play, like, remove, add to a playlist — arrives as signals.

#pragma once

#include "ui/list_view.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace music {

struct TrackRow
{
    uint64_t id = 0;
    std::string title;
    std::string artist;
    int duration = 0;
    std::string coverPath;
    bool current = false;  // the row being played
    bool playing = false;  // playing (not paused)
    bool liked = false;
};

class TrackListView : public Lingmo::ui::ListView
{
public:
    TrackListView();

    void setRows(std::vector<TrackRow> rows);
    const std::vector<TrackRow>& rows() const { return m_rows; }

    // What the rows hand back up.
    std::function<void(uint64_t)> onPlayRequested;
    std::function<void(uint64_t)> onPlayNextRequested;
    std::function<void(uint64_t)> onToggleLikeRequested;
    std::function<void(uint64_t)> onRemoveRequested;
    std::function<void(uint64_t, uint64_t)> onAddToPlaylistRequested; // track, playlist
    // The playlists the ⋯ menu offers; ids and display names.
    std::function<std::vector<std::pair<uint64_t, std::string>>() > playlistProvider;

private:
    class Row;

    std::vector<TrackRow> m_rows;
};

} // namespace music
