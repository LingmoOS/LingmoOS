// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The music library page: the 全部/艺术家/专辑/类型 tabs, a search field,
// the album grid and the artist and genre index lists. Selecting an artist
// or genre navigates to a filtered track page; picking an album card plays
// the album.

#pragma once

#include "page.h"
#include "widgets/tracklistview.h"

#include <memory>
#include <string>
#include <vector>

namespace Lingmo::ui {
class Label;
class SearchField;
class ScrollView;
class SegmentedControl;
class View;
}

namespace music {

class MusicWindow;

class LibraryPage : public Page
{
public:
    explicit LibraryPage(MusicWindow& window);

    std::string title() const override { return Lingmo::I18n::tr("Music Library"); }
    void activate() override;

protected:
    void layout() override;

private:
    void refresh();
    void showTab(int index);
    void rebuildArtists();
    void rebuildAlbums();
    void rebuildGenres();

    Lingmo::ui::SegmentedControl* m_tabs = nullptr;
    Lingmo::ui::SearchField* m_search = nullptr;
    TrackListView* m_allList = nullptr;
    Lingmo::ui::ScrollView* m_artistsScroll = nullptr;
    Lingmo::ui::ScrollView* m_albumsScroll = nullptr;
    Lingmo::ui::ScrollView* m_genresScroll = nullptr;
    Lingmo::ui::Label* m_empty = nullptr;
    int m_tab = 0;
    std::string m_query;
};

// The tracks of one artist, reached from the 艺术家 tab.
class ArtistPage : public Page
{
public:
    ArtistPage(MusicWindow& window, std::string artist);

    std::string title() const override { return m_artist; }
    void activate() override;

protected:
    void layout() override;

private:
    std::string m_artist;
    TrackListView* m_list = nullptr;
    Lingmo::ui::Label* m_subtitle = nullptr;
};

// The tracks of one genre, reached from the 类型 tab.
class GenrePage : public Page
{
public:
    GenrePage(MusicWindow& window, std::string genre);

    std::string title() const override { return m_genre; }
    void activate() override;

protected:
    void layout() override;

private:
    std::string m_genre;
    TrackListView* m_list = nullptr;
    Lingmo::ui::Label* m_subtitle = nullptr;
};

} // namespace music
