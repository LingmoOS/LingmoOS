// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The playlists page: the built-in lists (我喜欢的音乐, 最近播放, 默认列表)
// plus the user's own ones, with a new-playlist editor and rename/delete on
// user lists; and PlaylistDetailPage, the tracks of one list.

#pragma once

#include "page.h"
#include "widgets/tracklistview.h"

namespace Lingmo::ui {
class Button;
class Label;
class TextField;
class View;
}

namespace music {

class MusicWindow;

class PlaylistsPage : public Page
{
public:
    explicit PlaylistsPage(MusicWindow& window);

    std::string title() const override { return Lingmo::I18n::tr("Playlists"); }
    void activate() override;

protected:
    void layout() override;

private:
    void rebuild();
    void showEditor(bool creating, uint64_t playlistId);

    Lingmo::ui::ScrollView* m_scroll = nullptr; // owns a RowStack-like host
    Lingmo::ui::Button* m_newButton = nullptr;
    Lingmo::ui::View* m_editor = nullptr;
    Lingmo::ui::TextField* m_nameField = nullptr;
    Lingmo::ui::Button* m_confirm = nullptr;
    Lingmo::ui::Button* m_cancel = nullptr;
    bool m_editorCreating = true;
    uint64_t m_editorPlaylistId = 0;
    int m_scrollHeight = 0;
};

// The tracks of one playlist: /playlists/<id>.
class PlaylistDetailPage : public Page
{
public:
    PlaylistDetailPage(MusicWindow& window, uint64_t playlistId);

    std::string title() const override;
    void activate() override;

protected:
    void layout() override;

private:
    uint64_t m_playlistId;
    TrackListView* m_list = nullptr;
    Lingmo::ui::Label* m_subtitle = nullptr;
};

} // namespace music
