// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "nowplayingpage.h"

#include "musicwindow.h"

#include "base/collator.h"
#include "base/i18n.h"
#include "base/strings.h"
#include "ui/color_provider.h"
#include "ui/glass_surface.h"
#include "ui/icon.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/round_image_button.h"
#include "ui/slider.h"
#include "ui/theme.h"

using Lingmo::I18n::tr;

namespace music {

namespace {

constexpr double kArtworkSize = 200;
constexpr double kPagePadding = 32;
constexpr double kHeroHeight = 240;

std::string formatTime(double seconds)
{
    if (seconds < 0)
        seconds = 0;
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%d:%02d", int(seconds) / 60, int(seconds) % 60);
    return buffer;
}

// "artist · album", skipping the empty parts.
std::string artistAlbumLine(const Track& track)
{
    std::vector<std::string> parts;
    if (!track.artist.empty())
        parts.push_back(track.artist);
    if (!track.album.empty())
        parts.push_back(track.album);
    return Lingmo::base::strings::join(parts, " · ");
}

} // namespace

NowPlayingPage::NowPlayingPage(MusicWindow& window)
    : Page(window)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();

    m_artwork = addChild<Lingmo::ui::ImageView>();
    m_artwork->setFillMode(Lingmo::ui::ImageView::FillMode::PreserveAspectCrop);
    m_artwork->setCornerRadius(theme.bigRadius);
    m_artwork->setSourceSize({kArtworkSize, kArtworkSize});
    m_artworkNote = addChild<Lingmo::ui::Icon>("music-note", 64);
    m_artworkNote->setColor(Lingmo::ui::color(Lingmo::ui::ColorId::Highlight));

    m_title = addChild<Lingmo::ui::Label>();
    m_title->setFontSize(theme.fontSize() + 10);
    m_title->setWeight(600);
    m_title->setElide(Lingmo::ui::Label::Elide::Right);
    m_artist = addChild<Lingmo::ui::Label>();
    m_artist->setFontSize(theme.fontSize());
    m_artist->setColor(Lingmo::ui::ColorId::DisabledText);
    m_artist->setElide(Lingmo::ui::Label::Elide::Right);

    m_seek = addChild<Lingmo::ui::Slider>();
    m_seek->setRange(0, 1000);
    m_elapsed = addChild<Lingmo::ui::Label>("0:00");
    m_elapsed->setFontSize(theme.smallFontSize());
    m_elapsed->setColor(Lingmo::ui::ColorId::DisabledText);
    m_duration = addChild<Lingmo::ui::Label>("0:00");
    m_duration->setFontSize(theme.smallFontSize());
    m_duration->setColor(Lingmo::ui::ColorId::DisabledText);
    m_seek->onMoved = [this](double value) {
        const double duration = appWindow().playback().player().duration();
        if (duration > 0)
            appWindow().playback().seek(duration * value / 1000.0);
    };

    m_shuffle = addChild<Lingmo::ui::RoundImageButton>("media-shuffle", 34);
    m_shuffle->setIconMargins(9);
    m_shuffle->setToolTip(tr("Shuffle"));
    m_shuffle->onClicked = [this] {
        appWindow().toggleShuffle();
        refreshTransport();
    };
    m_previous = addChild<Lingmo::ui::RoundImageButton>("media-skip-backward", 38);
    m_previous->setIconMargins(10);
    m_previous->setToolTip(tr("Previous"));
    m_previous->onClicked = [this] { appWindow().playback().previous(); };
    m_play = addChild<Lingmo::ui::RoundImageButton>("media-play", 52);
    m_play->setIconMargins(14);
    m_play->setBackgroundColor(Lingmo::ui::color(Lingmo::ui::ColorId::Highlight));
    m_play->setIconColor(Lingmo::ui::color(Lingmo::ui::ColorId::HighlightedText));
    m_play->setToolTip(tr("Play"));
    m_play->onClicked = [this] { appWindow().playback().togglePause(); };
    m_next = addChild<Lingmo::ui::RoundImageButton>("media-skip-forward", 38);
    m_next->setIconMargins(10);
    m_next->setToolTip(tr("Next"));
    m_next->onClicked = [this] { appWindow().playback().next(); };
    m_repeat = addChild<Lingmo::ui::RoundImageButton>("media-repeat", 34);
    m_repeat->setIconMargins(9);
    m_repeat->setToolTip(tr("Repeat"));
    m_repeat->onClicked = [this] {
        appWindow().cycleLoopMode();
        refreshTransport();
    };
    m_expand = addChild<Lingmo::ui::RoundImageButton>("expand", 30);
    m_expand->setIconMargins(8);
    m_expand->setToolTip(tr("Full screen"));
    m_expand->onClicked = [this] { appWindow().setFullscreen(true); };

    m_queueTitle = addChild<Lingmo::ui::Label>();
    m_queueTitle->setFontSize(theme.fontSize() + 2);
    m_queueTitle->setWeight(600);
    m_sort = addChild<Lingmo::ui::RoundImageButton>("sort", 30);
    m_sort->setIconMargins(8);
    m_sort->setToolTip(tr("Sort"));
    m_sort->onClicked = [this] { showSortMenu(); };

    m_queueList = addChild<TrackListView>();
    m_queueList->onPlayRequested = [this](uint64_t id) {
        // The row is somewhere in the queue; find it and play it.
        const std::vector<uint64_t>& queue = appWindow().playback().state().queue;
        for (size_t i = 0; i < queue.size(); ++i) {
            if (queue[i] == id) {
                appWindow().playback().playQueue(queue, int(i));
                return;
            }
        }
        appWindow().playback().playTrack(id);
    };
    m_queueList->onPlayNextRequested = [this](uint64_t id) { appWindow().playback().playNext(id); };
    m_queueList->onToggleLikeRequested = [this](uint64_t id) {
        const Track* track = appWindow().library().track(id);
        if (track)
            appWindow().library().setLiked(id, !track->liked);
    };
    m_queueList->playlistProvider = [this] { return appWindow().playlistChoices(); };
    m_queueList->onAddToPlaylistRequested = [this](uint64_t trackId, uint64_t playlistId) {
        appWindow().library().addToPlaylist(playlistId, trackId);
    };

    // Live updates from the controller and the library. The subscriptions
    // are kept, or they would disconnect as soon as the statement ends.
    std::vector<Lingmo::base::Subscription>& subs = m_subscriptions;
    subs.push_back(appWindow().playbackPosition.connect([this](double position, double duration) {
        m_elapsed->setText(formatTime(position));
        m_duration->setText(formatTime(duration));
        // A drag over the seek slider means the user is moving it; leave it.
        if (duration > 0 && !m_seek->isHovered())
            m_seek->setValue(position / duration * 1000.0);
        requestPaint();
    }));
    subs.push_back(appWindow().trackChanged.connect([this](uint64_t) {
        refreshTrack();
        refreshTransport();
        refreshRows();
    }));
    subs.push_back(appWindow().playbackStateChanged.connect([this] { refreshTransport(); }));
    subs.push_back(appWindow().queueChanged.connect([this] { refreshRows(); }));
    subs.push_back(appWindow().libraryChanged.connect([this] { refreshRows(); }));

    refreshTrack();
    refreshTransport();
}

void NowPlayingPage::activate()
{
    refreshTrack();
    refreshTransport();
    refreshRows();
}

void NowPlayingPage::refreshTrack()
{
    const PlaybackController& playback = appWindow().playback();
    m_currentId = playback.currentTrackId();
    const Track* track = appWindow().library().track(m_currentId);
    if (track) {
        m_title->setText(track->title);
        m_artist->setText(artistAlbumLine(*track));
        m_artwork->setSource(track->coverPath);
        m_artworkNote->setVisible(track->coverPath.empty());
        m_duration->setText(formatTime(track->duration));
    } else {
        m_title->setText(tr("Nothing playing"));
        m_artist->setText(tr("Import music from Local Files to begin"));
        m_artwork->setSource(std::string());
        m_artworkNote->setVisible(true);
    }
}

void NowPlayingPage::refreshTransport()
{
    PlaybackController& playback = appWindow().playback();
    const bool playing = playback.player().state() == PlaybackState::Playing;
    m_play->setIconName(playing ? "media-pause" : "media-play");
    m_play->setToolTip(playing ? tr("Pause") : tr("Play"));
    m_shuffle->setChecked(playback.shuffle());
    const LoopMode mode = playback.loop();
    m_repeat->setIconName(mode == LoopMode::Track ? "media-repeat-one" : "media-repeat");
    m_repeat->setChecked(mode != LoopMode::None);
}

void NowPlayingPage::refreshRows()
{
    PlaybackController& playback = appWindow().playback();
    const MusicLibrary& library = appWindow().library();
    std::vector<uint64_t> ids = playback.state().queue;
    if (ids.empty())
        ids = library.defaultQueue();
    // Sorting is display-only; the play order stays the controller's.
    std::vector<Track> tracks;
    for (uint64_t id : ids) {
        if (const Track* track = library.track(id))
            tracks.push_back(*track);
    }
    if (m_sortMode == 1) {
        Lingmo::base::Collator collator;
        collator.setCaseSensitive(false);
        std::sort(tracks.begin(), tracks.end(), [&collator](const Track& a, const Track& b) {
            return collator.compare(a.title, b.title) < 0;
        });
    } else if (m_sortMode == 2) {
        Lingmo::base::Collator collator;
        collator.setCaseSensitive(false);
        std::sort(tracks.begin(), tracks.end(), [&collator](const Track& a, const Track& b) {
            return collator.compare(a.artist, b.artist) < 0;
        });
    }
    const bool playing = playback.player().state() == PlaybackState::Playing;
    std::vector<TrackRow> rows;
    for (const Track& track : tracks) {
        rows.push_back({track.id, track.title, track.artist, track.duration, track.coverPath,
                        track.id == m_currentId && m_currentId != 0, playing, track.liked});
    }
    m_queueList->setRows(std::move(rows));
    m_queueTitle->setText(
        Lingmo::I18n::format(tr("Play queue ({n})"), {{"n", Lingmo::base::strings::number(tracks.size())}}));
}

void NowPlayingPage::showSortMenu()
{
    std::unique_ptr<Lingmo::ui::Menu> menu = std::make_unique<Lingmo::ui::Menu>();
    const auto modes = {tr("By date added"), tr("By title"), tr("By artist")};
    int index = 0;
    for (const std::string& label : modes) {
        const int mode = index++;
        const size_t row = menu->addItem(label, [this, mode] {
            m_sortMode = mode;
            refreshRows();
        });
        menu->setItemGlyph(row, m_sortMode == mode ? "check" : std::string());
    }
    menu->popupFor(m_sort, 2);
}

void NowPlayingPage::paint(Lingmo::ui::Painter& painter)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    const Lingmo::ui::RectF art = m_artwork->geometry();
    // The artwork floats on a soft shadow, cover or placeholder alike.
    painter.drawOuterShadow(art, theme.bigRadius, 8,
                            theme.darkMode ? Lingmo::ui::Color{0, 0, 0, 90}
                                           : Lingmo::ui::Color{0, 0, 0, 36},
                            {0, 3}, Lingmo::ui::Corners::Circular);
    if (m_artwork->source().empty()) {
        // Placeholder: a wash of the accent rather than a flat grey slab.
        const Lingmo::ui::Color accent = Lingmo::ui::color(Lingmo::ui::ColorId::Highlight);
        painter.fillRoundedRect(art, theme.bigRadius,
                                Lingmo::ui::LinearGradient::vertical(
                                    art, accent.withAlpha(theme.darkMode ? 0.32 : 0.20),
                                    accent.withAlpha(theme.darkMode ? 0.14 : 0.08)));
    }
}

void NowPlayingPage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    // A centred content column keeps the hero and the queue together on
    // wide windows instead of spreading them across the whole pane.
    const double contentW = std::min(rect.width - 2 * kPagePadding, 760.0);
    const double contentX = (rect.width - contentW) / 2;
    // Hero: artwork left, everything else right of it.
    const double artworkY = 24;
    m_artwork->setGeometry({contentX, artworkY, kArtworkSize, kArtworkSize});
    m_artworkNote->setGeometry({contentX + (kArtworkSize - 64) / 2,
                                artworkY + (kArtworkSize - 64) / 2, 64, 64});
    const double textLeft = contentX + kArtworkSize + 32;
    const double textRight = contentX + contentW - 44;
    m_title->setGeometry({textLeft, artworkY + 10, textRight - textLeft, 36});
    m_artist->setGeometry({textLeft, artworkY + 54, textRight - textLeft, 20});

    const double seekLeft = textLeft + 8;
    const Lingmo::ui::SizeF seekHint = m_seek->sizeHint();
    const double seekY = artworkY + 102;
    const Lingmo::ui::SizeF timeHint = m_elapsed->sizeHint();
    m_seek->setGeometry({seekLeft, seekY, textRight - seekLeft - timeHint.width * 2 - 24, seekHint.height});
    m_elapsed->setGeometry({seekLeft, seekY + (seekHint.height - timeHint.height) / 2, timeHint.width,
                            timeHint.height});
    const Lingmo::ui::SizeF durationHint = m_duration->sizeHint();
    m_duration->setGeometry({m_seek->geometry().x + m_seek->geometry().width + 12,
                             seekY + (seekHint.height - durationHint.height) / 2, durationHint.width,
                             durationHint.height});
    m_duration->setTextAlignment(Lingmo::ui::Label::TextAlignment::Right);

    // Transport row, centred on the text column.
    const double transportY = seekY + seekHint.height + 20;
    const double clusterW = 34 + 38 + 52 + 38 + 34 + 4 * 12;
    double x = textLeft + ((textRight - textLeft) - clusterW) / 2;
    m_shuffle->setGeometry({x, transportY + 4, 34, 34});
    x += 46;
    m_previous->setGeometry({x, transportY + 2, 38, 38});
    x += 50;
    m_play->setGeometry({x, transportY, 52, 52});
    x += 64;
    m_next->setGeometry({x, transportY + 2, 38, 38});
    x += 50;
    m_repeat->setGeometry({x, transportY + 4, 34, 34});
    m_expand->setGeometry({contentX + contentW - 30 + 12, artworkY + 4, 30, 30});

    // The queue below the hero, in the same column.
    const double queueTop = kPagePadding + kHeroHeight + 8;
    m_queueTitle->setGeometry({contentX, queueTop, 240, 24});
    m_sort->setGeometry({contentX + contentW - 30 + 12, queueTop - 2, 30, 30});
    m_queueList->setGeometry({contentX - 12, queueTop + 32, contentW + 24,
                              std::max(0.0, rect.height - queueTop - 32)});
}

} // namespace music
