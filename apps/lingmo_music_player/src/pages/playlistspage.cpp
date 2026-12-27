// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "playlistspage.h"

#include "musicwindow.h"

#include "base/i18n.h"
#include "base/strings.h"
#include "ui/button.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/scroll_view.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <memory>

using Lingmo::I18n::tr;

namespace music {

namespace {

// The same vertical stack the library page uses for its rows.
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

} // namespace

PlaylistsPage::PlaylistsPage(MusicWindow& window)
    : Page(window)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    m_scroll = addChild<Lingmo::ui::ScrollView>();
    m_scroll->setContentView(std::make_unique<RowStack>());

    m_newButton = addChild<Lingmo::ui::Button>(tr("New playlist"));
    m_newButton->onClicked = [this] { showEditor(true, 0); };

    // The inline editor for new and renamed lists.
    m_editor = addChild<Lingmo::ui::View>();
    m_editor->setVisible(false);
    m_nameField = m_editor->addChild<Lingmo::ui::TextField>();
    m_nameField->setPlaceholder(tr("Playlist name"));
    m_confirm = m_editor->addChild<Lingmo::ui::Button>(tr("Done"));
    m_confirm->onClicked = [this] {
        std::string name = m_nameField->text();
        // Whitespace only is not a name.
        if (Lingmo::base::strings::trimmed(name).empty())
            return;
        if (m_editorCreating)
            appWindow().library().createPlaylist(name);
        else
            appWindow().library().renamePlaylist(m_editorPlaylistId, name);
        m_nameField->setText(std::string());
        m_editor->setVisible(false);
        rebuild();
    };
    m_cancel = m_editor->addChild<Lingmo::ui::Button>(tr("Cancel"));
    m_cancel->onClicked = [this] {
        m_nameField->setText(std::string());
        m_editor->setVisible(false);
    };
    (void)theme;
}

void PlaylistsPage::activate()
{
    rebuild();
}

void PlaylistsPage::showEditor(bool creating, uint64_t playlistId)
{
    m_editorCreating = creating;
    m_editorPlaylistId = playlistId;
    if (!creating) {
        if (const Playlist* playlist = appWindow().library().playlist(playlistId))
            m_nameField->setText(playlist->name);
    }
    m_editor->setVisible(true);
}

void PlaylistsPage::rebuild()
{
    auto* stack = static_cast<RowStack*>(m_scroll->contentView());
    stack->clearAll();
    const MusicLibrary& library = appWindow().library();

    // The built-ins first: the derived ones, then the default list.
    {
        const std::vector<Track> favorites = library.favorites();
        auto row = std::make_unique<NamedRow>("heart-filled", Lingmo::ui::accent::pink,
                                              tr("Favourite Music"),
                                              Lingmo::base::strings::number(favorites.size()));
        row->onActivated = [this] { appWindow().navigate("playlist:1"); };
        stack->addRow(std::move(row));
    }
    {
        const std::vector<Track> recents = library.recents();
        auto row = std::make_unique<NamedRow>("history", Lingmo::ui::accent::blue, tr("Recently Played"),
                                              Lingmo::base::strings::number(recents.size()));
        row->onActivated = [this] { appWindow().navigate("playlist:2"); };
        stack->addRow(std::move(row));
    }
    {
        const Playlist* list = library.playlist(kDefaultPlaylistId);
        auto row = std::make_unique<NamedRow>(
            "music-note", Lingmo::ui::accent::orange, tr("Default List"),
            Lingmo::base::strings::number(list ? list->trackIds.size() : 0));
        row->onActivated = [this] { appWindow().navigate("playlist:3"); };
        stack->addRow(std::move(row));
    }
    for (const Playlist& playlist : library.playlists()) {
        if (playlist.id == kDefaultPlaylistId)
            continue; // shown above
        auto row = std::make_unique<NamedRow>("queue-music", Lingmo::ui::accent::grey, playlist.name,
                                              Lingmo::base::strings::number(playlist.trackIds.size()));
        const uint64_t id = playlist.id;
        row->onActivated = [this, id] { appWindow().navigate("playlist:" + std::to_string(id)); };
        row->onContextMenu = [this, id, stack, rowPtr = row.get()] {
            std::unique_ptr<Lingmo::ui::Menu> menu = std::make_unique<Lingmo::ui::Menu>();
            menu->addItem(tr("Rename"), [this, id] { showEditor(false, id); });
            menu->addItem(tr("Delete"), [this, id] {
                appWindow().library().deletePlaylist(id);
                rebuild();
            });
            menu->popupFor(rowPtr, 2);
        };
        stack->addRow(std::move(row));
    }
    m_scroll->requestLayout();
}

void PlaylistsPage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    const Lingmo::ui::SizeF newHint = m_newButton->sizeHint();
    m_newButton->setGeometry({rect.width - newHint.width - 32, 12, newHint.width, newHint.height});
    m_scroll->setGeometry({0, 52, rect.width, std::max(0.0, rect.height - 52)});
    m_editor->setGeometry({32, 52, std::min(rect.width - 64, 480.0), 52});
    const Lingmo::ui::SizeF fieldHint = m_nameField->sizeHint();
    m_nameField->setGeometry({0, 10, m_editor->geometry().width - 200, std::max(fieldHint.height, 32.0)});
    double x = m_nameField->geometry().width + 12;
    const Lingmo::ui::SizeF confirmHint = m_confirm->sizeHint();
    m_confirm->setGeometry({x, 10, confirmHint.width + 16, confirmHint.height});
    x += confirmHint.width + 20;
    const Lingmo::ui::SizeF cancelHint = m_cancel->sizeHint();
    m_cancel->setGeometry({x, 10, cancelHint.width + 16, cancelHint.height});
}

// ---- PlaylistDetailPage --------------------------------------------------------

PlaylistDetailPage::PlaylistDetailPage(MusicWindow& window, uint64_t playlistId)
    : Page(window)
    , m_playlistId(playlistId)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    m_subtitle = addChild<Lingmo::ui::Label>();
    m_subtitle->setFontSize(theme.smallFontSize());
    m_subtitle->setColor(Lingmo::ui::ColorId::DisabledText);
    m_list = addChild<TrackListView>();
    m_list->onPlayRequested = [this](uint64_t id) {
        std::vector<uint64_t> ids;
        for (const TrackRow& row : m_list->rows())
            ids.push_back(row.id);
        for (size_t i = 0; i < ids.size(); ++i) {
            if (ids[i] == id) {
                appWindow().playback().playQueue(ids, int(i));
                return;
            }
        }
        appWindow().playback().playTrack(id);
    };
    m_list->onPlayNextRequested = [this](uint64_t id) { appWindow().playback().playNext(id); };
    m_list->onToggleLikeRequested = [this](uint64_t id) {
        const Track* track = appWindow().library().track(id);
        if (track)
            appWindow().library().setLiked(id, !track->liked);
    };
    m_list->playlistProvider = [this] { return appWindow().playlistChoices(); };
    m_list->onAddToPlaylistRequested = [this](uint64_t trackId, uint64_t playlistId) {
        appWindow().library().addToPlaylist(playlistId, trackId);
    };
    // The built-ins do not have list rows to remove; the default list and
    // the user lists do.
    if (m_playlistId != kFavoritesPlaylistId && m_playlistId != kRecentPlaylistId)
        m_list->onRemoveRequested = [this](uint64_t id) {
            appWindow().library().removeFromPlaylist(m_playlistId, id);
            activate();
        };
}

std::string PlaylistDetailPage::title() const
{
    switch (m_playlistId) {
    case kFavoritesPlaylistId:
        return tr("Favourite Music");
    case kRecentPlaylistId:
        return tr("Recently Played");
    case kDefaultPlaylistId:
        return tr("Default List");
    default:
        const Playlist* playlist = appWindow().library().playlist(m_playlistId);
        return playlist ? playlist->name : std::string();
    }
}

void PlaylistDetailPage::activate()
{
    std::vector<uint64_t> ids;
    if (m_playlistId == kFavoritesPlaylistId) {
        for (const Track& track : appWindow().library().favorites())
            ids.push_back(track.id);
    } else if (m_playlistId == kRecentPlaylistId) {
        for (const Track& track : appWindow().library().recents())
            ids.push_back(track.id);
    } else if (const Playlist* playlist = appWindow().library().playlist(m_playlistId)) {
        ids = playlist->trackIds;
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

void PlaylistDetailPage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    m_subtitle->setGeometry({32, 14, rect.width - 64, 18});
    m_list->setGeometry({0, 42, rect.width, std::max(0.0, rect.height - 42)});
}

} // namespace music
