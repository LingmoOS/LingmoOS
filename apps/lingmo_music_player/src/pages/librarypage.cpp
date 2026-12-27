// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "librarypage.h"

#include "musicwindow.h"

#include "base/collator.h"
#include "base/i18n.h"
#include "base/strings.h"
#include "ui/label.h"
#include "ui/search_field.h"
#include "ui/scroll_view.h"
#include "ui/segmented_control.h"
#include "ui/theme.h"

#include <algorithm>
#include <map>

using Lingmo::I18n::tr;

namespace music {

namespace {

// A flowing grid of album cards; the cards keep their own size hints.
class AlbumGrid : public Lingmo::ui::View
{
public:
    void addCard(std::unique_ptr<Lingmo::ui::View> card) { addChild(std::move(card)); }

    void clearAll()
    {
        while (!children().empty())
            takeChild(children().back().get());
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, m_height}; }

protected:
    void layout() override
    {
        const double width = localRect().width;
        const double cellW = 150 + 16;
        const int columns = std::max(1, int((width - 32 + 16) / cellW));
        const double cellH = 196 + 16;
        int index = 0;
        for (const std::unique_ptr<Lingmo::ui::View>& card : children()) {
            const int row = index / columns;
            const int column = index % columns;
            card->setGeometry({16 + column * cellW, 16 + row * cellH, 150, 196});
            ++index;
        }
        const int rows = int((children().size() + columns - 1) / columns);
        const double height = rows == 0 ? 0 : 16 + rows * cellH;
        if (height != m_height) {
            m_height = height;
            requestLayout();
        }
    }

private:
    double m_height = 0;
};

// A vertical stack of rows; used for the artist and genre indexes.
class RowStack : public Lingmo::ui::View
{
public:
    void addRow(std::unique_ptr<Lingmo::ui::View> row) { addChild(std::move(row)); }

    void clearAll()
    {
        while (!children().empty())
            takeChild(children().back().get());
    }

    Lingmo::ui::SizeF sizeHint() const override
    {
        double height = 0;
        for (const std::unique_ptr<Lingmo::ui::View>& row : children())
            height += row->sizeHint().height;
        return {0, height};
    }

protected:
    void layout() override
    {
        double y = 0;
        for (const std::unique_ptr<Lingmo::ui::View>& row : children()) {
            row->setGeometry({0, y, localRect().width, row->sizeHint().height});
            y += row->sizeHint().height;
        }
    }
};

bool matches(const std::string& query, const std::string& text)
{
    return query.empty()
        || Lingmo::base::strings::contains(Lingmo::base::strings::toAsciiLower(text),
                                           Lingmo::base::strings::toAsciiLower(query));
}

// The shared row behaviour: playing a row plays the list it sits in.
void wireTrackList(MusicWindow& window, TrackListView* list)
{
    list->onPlayRequested = [&window, list](uint64_t id) {
        std::vector<uint64_t> ids;
        for (const TrackRow& row : list->rows())
            ids.push_back(row.id);
        for (size_t i = 0; i < ids.size(); ++i) {
            if (ids[i] == id) {
                window.playback().playQueue(ids, int(i));
                return;
            }
        }
        window.playback().playTrack(id);
    };
    list->onPlayNextRequested = [&window](uint64_t id) { window.playback().playNext(id); };
    list->onToggleLikeRequested = [&window](uint64_t id) {
        const Track* track = window.library().track(id);
        if (track)
            window.library().setLiked(id, !track->liked);
    };
    list->playlistProvider = [&window] { return window.playlistChoices(); };
    list->onAddToPlaylistRequested = [&window](uint64_t trackId, uint64_t playlistId) {
        window.library().addToPlaylist(playlistId, trackId);
    };
}

} // namespace

LibraryPage::LibraryPage(MusicWindow& window)
    : Page(window)
{
    m_tabs = addChild<Lingmo::ui::TabBar>();
    m_tabs->setItems({tr("All"), tr("Artists"), tr("Albums"), tr("Genres")});
    m_tabs->onCurrentChanged = [this](int index) {
        m_tab = index;
        showTab(index);
    };
    m_search = addChild<Lingmo::ui::SearchField>(tr("Search"));
    m_search->onTextChanged = [this] {
        m_query = m_search->text();
        refresh();
    };

    m_allList = addChild<TrackListView>();
    wireTrackList(appWindow(), m_allList);

    m_artistsScroll = addChild<Lingmo::ui::ScrollView>();
    m_artistsScroll->setContentView(std::make_unique<RowStack>());
    m_albumsScroll = addChild<Lingmo::ui::ScrollView>();
    m_albumsScroll->setContentView(std::make_unique<AlbumGrid>());
    m_genresScroll = addChild<Lingmo::ui::ScrollView>();
    m_genresScroll->setContentView(std::make_unique<RowStack>());

    m_empty = addChild<Lingmo::ui::Label>(tr("Nothing here yet"));
    m_empty->setColor(Lingmo::ui::ColorId::DisabledText);
}

void LibraryPage::activate()
{
    refresh();
}

void LibraryPage::showTab(int index)
{
    refresh();
}

void LibraryPage::rebuildArtists()
{
    auto* stack = static_cast<RowStack*>(m_artistsScroll->contentView());
    stack->clearAll();
    std::vector<std::string> artists;
    std::map<std::string, int> counts;
    for (const Track& track : appWindow().library().tracks()) {
        const std::string artist = track.artist.empty() ? tr("Unknown artist") : track.artist;
        if (counts.find(artist) == counts.end())
            artists.push_back(artist);
        ++counts[artist];
    }
    Lingmo::base::Collator collator;
    collator.setCaseSensitive(false);
    std::sort(artists.begin(), artists.end(),
              [&collator](const std::string& a, const std::string& b) {
                  return collator.compare(a, b) < 0;
              });
    for (const std::string& artist : artists) {
        if (!matches(m_query, artist))
            continue;
        auto row = std::make_unique<NamedRow>("music-note", Lingmo::ui::accent::blue, artist,
                                              Lingmo::base::strings::number(counts[artist]));
        row->onActivated = [this, artist] { appWindow().navigate("artist:" + artist); };
        stack->addRow(std::move(row));
    }
}

void LibraryPage::rebuildAlbums()
{
    auto* grid = static_cast<AlbumGrid*>(m_albumsScroll->contentView());
    grid->clearAll();
    // One card per (album, artist); the last known cover wins.
    std::map<std::pair<std::string, std::string>, std::string> covers;
    for (const Track& track : appWindow().library().tracks()) {
        const std::string album = track.album.empty() ? tr("Unknown album") : track.album;
        const std::string artist = track.artist.empty() ? tr("Unknown artist") : track.artist;
        if (!track.coverPath.empty())
            covers[{album, artist}] = track.coverPath;
    }
    std::vector<std::pair<std::string, std::string>> keys;
    for (const Track& track : appWindow().library().tracks()) {
        const std::string album = track.album.empty() ? tr("Unknown album") : track.album;
        const std::string artist = track.artist.empty() ? tr("Unknown artist") : track.artist;
        auto key = std::make_pair(album, artist);
        if (std::find(keys.begin(), keys.end(), key) != keys.end())
            continue;
        if (!matches(m_query, album) && !matches(m_query, artist))
            continue;
        keys.push_back(key);
    }
    Lingmo::base::Collator collator;
    collator.setCaseSensitive(false);
    std::sort(keys.begin(), keys.end(), [&collator](const auto& a, const auto& b) {
        return collator.compare(a.first, b.first) < 0;
    });
    for (const auto& key : keys) {
        auto card = std::make_unique<AlbumCard>();
        card->setData(key.first, key.second, covers[key]);
        card->onActivated = [this, album = key.first, artist = key.second] {
            std::vector<uint64_t> ids;
            for (const Track& track : appWindow().library().tracks()) {
                const std::string trackAlbum = track.album.empty() ? tr("Unknown album") : track.album;
                const std::string trackArtist
                    = track.artist.empty() ? tr("Unknown artist") : track.artist;
                if (trackAlbum == album && trackArtist == artist)
                    ids.push_back(track.id);
            }
            if (ids.empty())
                return;
            appWindow().playback().playQueue(ids, 0);
            appWindow().navigate("now-playing");
        };
        grid->addCard(std::move(card));
    }
}

void LibraryPage::rebuildGenres()
{
    auto* stack = static_cast<RowStack*>(m_genresScroll->contentView());
    stack->clearAll();
    std::vector<std::string> genres;
    std::map<std::string, int> counts;
    for (const Track& track : appWindow().library().tracks()) {
        const std::string genre = track.genre.empty() ? tr("Unknown genre") : track.genre;
        if (counts.find(genre) == counts.end())
            genres.push_back(genre);
        ++counts[genre];
    }
    Lingmo::base::Collator collator;
    collator.setCaseSensitive(false);
    std::sort(genres.begin(), genres.end(),
              [&collator](const std::string& a, const std::string& b) {
                  return collator.compare(a, b) < 0;
              });
    for (const std::string& genre : genres) {
        if (!matches(m_query, genre))
            continue;
        auto row = std::make_unique<NamedRow>("queue-music", Lingmo::ui::accent::purple, genre,
                                              Lingmo::base::strings::number(counts[genre]));
        row->onActivated = [this, genre] { appWindow().navigate("genre:" + genre); };
        stack->addRow(std::move(row));
    }
}

void LibraryPage::refresh()
{
    const MusicLibrary& library = appWindow().library();
    std::vector<TrackRow> rows;
    for (const Track& track : library.tracks()) {
        if (!matches(m_query, track.title) && !matches(m_query, track.artist)
            && !matches(m_query, track.album))
            continue;
        rows.push_back({track.id, track.title, track.artist, track.duration, track.coverPath, false,
                        false, track.liked});
    }
    m_allList->setRows(std::move(rows));
    rebuildArtists();
    rebuildAlbums();
    rebuildGenres();
    const bool empty = library.tracks().empty();
    m_allList->setVisible(m_tab == 0 && !empty);
    m_artistsScroll->setVisible(m_tab == 1 && !empty);
    m_albumsScroll->setVisible(m_tab == 2 && !empty);
    m_genresScroll->setVisible(m_tab == 3 && !empty);
    m_empty->setVisible(empty);
    m_search->setVisible(!empty);
    m_tabs->setVisible(!empty);
}

void LibraryPage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    const double contentTop = 56;
    m_tabs->setGeometry({32, 12, std::min(rect.width * 0.5, 420.0), 32});
    m_search->setGeometry({rect.width - 240 - 32, 12, 240, 32});
    m_allList->setGeometry({0, contentTop, rect.width, std::max(0.0, rect.height - contentTop)});
    m_artistsScroll->setGeometry({0, contentTop, rect.width, std::max(0.0, rect.height - contentTop)});
    m_albumsScroll->setGeometry({0, contentTop, rect.width, std::max(0.0, rect.height - contentTop)});
    m_genresScroll->setGeometry({0, contentTop, rect.width, std::max(0.0, rect.height - contentTop)});
    m_empty->setGeometry({32, 24, rect.width - 64, 24});
}

// ---- ArtistPage / GenrePage --------------------------------------------------

ArtistPage::ArtistPage(MusicWindow& window, std::string artist)
    : Page(window)
    , m_artist(std::move(artist))
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    m_subtitle = addChild<Lingmo::ui::Label>();
    m_subtitle->setFontSize(theme.smallFontSize());
    m_subtitle->setColor(Lingmo::ui::ColorId::DisabledText);
    m_list = addChild<TrackListView>();
    wireTrackList(appWindow(), m_list);
}

void ArtistPage::activate()
{
    std::vector<uint64_t> ids;
    for (const Track& track : appWindow().library().tracks()) {
        if ((track.artist.empty() ? tr("Unknown artist") : track.artist) == m_artist)
            ids.push_back(track.id);
    }
    m_subtitle->setText(
        Lingmo::I18n::format(tr("{n} tracks"), {{"n", Lingmo::base::strings::number(ids.size())}}));
    const bool playing = appWindow().playback().player().state() == PlaybackState::Playing;
    const uint64_t current = appWindow().playback().currentTrackId();
    std::vector<TrackRow> rows;
    for (uint64_t id : ids) {
        const Track* track = appWindow().library().track(id);
        if (!track)
            continue;
        rows.push_back({track->id, track->title, track->artist, track->duration, track->coverPath,
                        track->id == current && current != 0, playing, track->liked});
    }
    m_list->setRows(std::move(rows));
}

void ArtistPage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    m_subtitle->setGeometry({32, 14, rect.width - 64, 18});
    m_list->setGeometry({0, 42, rect.width, std::max(0.0, rect.height - 42)});
}

GenrePage::GenrePage(MusicWindow& window, std::string genre)
    : Page(window)
    , m_genre(std::move(genre))
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    m_subtitle = addChild<Lingmo::ui::Label>();
    m_subtitle->setFontSize(theme.smallFontSize());
    m_subtitle->setColor(Lingmo::ui::ColorId::DisabledText);
    m_list = addChild<TrackListView>();
    wireTrackList(appWindow(), m_list);
}

void GenrePage::activate()
{
    std::vector<uint64_t> ids;
    for (const Track& track : appWindow().library().tracks()) {
        if ((track.genre.empty() ? tr("Unknown genre") : track.genre) == m_genre)
            ids.push_back(track.id);
    }
    m_subtitle->setText(
        Lingmo::I18n::format(tr("{n} tracks"), {{"n", Lingmo::base::strings::number(ids.size())}}));
    const bool playing = appWindow().playback().player().state() == PlaybackState::Playing;
    const uint64_t current = appWindow().playback().currentTrackId();
    std::vector<TrackRow> rows;
    for (uint64_t id : ids) {
        const Track* track = appWindow().library().track(id);
        if (!track)
            continue;
        rows.push_back({track->id, track->title, track->artist, track->duration, track->coverPath,
                        track->id == current && current != 0, playing, track->liked});
    }
    m_list->setRows(std::move(rows));
}

void GenrePage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    m_subtitle->setGeometry({32, 14, rect.width - 64, 18});
    m_list->setGeometry({0, 42, rect.width, std::max(0.0, rect.height - 42)});
}

} // namespace music
