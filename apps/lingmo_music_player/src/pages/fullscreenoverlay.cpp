// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fullscreenoverlay.h"

#include "lyrics.h"
#include "musicwindow.h"

#include "base/i18n.h"
#include "base/strings.h"
#include "ui/color_provider.h"
#include "ui/glass_surface.h"
#include "ui/icon.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/round_image_button.h"
#include "ui/slider.h"
#include "ui/theme.h"

using Lingmo::I18n::tr;

namespace music {

namespace {

constexpr double kArtworkSize = 220;
constexpr double kPadding = 48;

std::string formatTime(double seconds)
{
    if (seconds < 0)
        seconds = 0;
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%d:%02d", int(seconds) / 60, int(seconds) % 60);
    return buffer;
}

} // namespace

// The scrollable column of lyric lines.
class LyricsHost : public Lingmo::ui::View
{
public:
    Lingmo::ui::SizeF sizeHint() const override
    {
        double height = kTopPad;
        for (const std::unique_ptr<Lingmo::ui::View>& line : children())
            height += line->sizeHint().height + 14;
        return {0, height + kBottomPad};
    }

    static constexpr double kTopPad = 90;
    static constexpr double kBottomPad = 90;

protected:
    void layout() override
    {
        double y = kTopPad;
        for (const std::unique_ptr<Lingmo::ui::View>& line : children()) {
            const double height = line->sizeHint().height;
            line->setGeometry({0, y, localRect().width, height});
            y += height + 14;
        }
    }
};

FullscreenOverlay::FullscreenOverlay(MusicWindow& window)
    : m_window(window)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();

    m_backdrop = addChild<Lingmo::ui::ImageView>();
    m_backdrop->setFillMode(Lingmo::ui::ImageView::FillMode::PreserveAspectCrop);
    m_backdrop->setOpacity(0.30);

    m_artwork = addChild<Lingmo::ui::ImageView>();
    m_artwork->setFillMode(Lingmo::ui::ImageView::FillMode::PreserveAspectCrop);
    m_artwork->setCornerRadius(theme.bigRadius + 2);
    m_artwork->setSourceSize({kArtworkSize, kArtworkSize});
    m_artworkNote = addChild<Lingmo::ui::Icon>("music-note", 72);
    m_artworkNote->setColor(Lingmo::ui::color(Lingmo::ui::ColorId::Highlight));

    m_title = addChild<Lingmo::ui::Label>();
    m_title->setFontSize(theme.fontSize() + 10);
    m_title->setWeight(600);
    m_title->setElide(Lingmo::ui::Label::Elide::Right);
    m_artist = addChild<Lingmo::ui::Label>();
    m_artist->setFontSize(theme.fontSize());
    m_artist->setColor(Lingmo::ui::ColorId::DisabledText);
    m_artist->setElide(Lingmo::ui::Label::Elide::Right);

    m_lyricsScroll = addChild<Lingmo::ui::ScrollView>();
    {
        auto host = std::make_unique<LyricsHost>();
        m_lyricsHost = host.get();
        m_lyricsScroll->setContentView(std::move(host));
    }

    m_seek = addChild<Lingmo::ui::Slider>();
    m_seek->setRange(0, 1000);
    m_seek->onMoved = [this](double value) {
        const double duration = m_window.playback().player().duration();
        if (duration > 0)
            m_window.playback().seek(duration * value / 1000.0);
    };
    m_elapsed = addChild<Lingmo::ui::Label>("0:00");
    m_elapsed->setColor(Lingmo::ui::ColorId::DisabledText);
    m_duration = addChild<Lingmo::ui::Label>("0:00");
    m_duration->setColor(Lingmo::ui::ColorId::DisabledText);

    m_shuffle = addChild<Lingmo::ui::RoundImageButton>("media-shuffle", 34);
    m_shuffle->setIconMargins(9);
    m_shuffle->onClicked = [this] {
        m_window.playback().setShuffle(!m_window.playback().shuffle());
        refreshTransport();
    };
    m_previous = addChild<Lingmo::ui::RoundImageButton>("media-skip-backward", 38);
    m_previous->setIconMargins(10);
    m_previous->onClicked = [this] { m_window.playback().previous(); };
    m_play = addChild<Lingmo::ui::RoundImageButton>("media-play", 52);
    m_play->setIconMargins(14);
    m_play->setBackgroundColor(Lingmo::ui::color(Lingmo::ui::ColorId::Highlight));
    m_play->setIconColor(Lingmo::ui::color(Lingmo::ui::ColorId::HighlightedText));
    m_play->onClicked = [this] { m_window.playback().togglePause(); };
    m_next = addChild<Lingmo::ui::RoundImageButton>("media-skip-forward", 38);
    m_next->setIconMargins(10);
    m_next->onClicked = [this] { m_window.playback().next(); };
    m_repeat = addChild<Lingmo::ui::RoundImageButton>("media-repeat", 34);
    m_repeat->setIconMargins(9);
    m_repeat->onClicked = [this] {
        const LoopMode mode = m_window.playback().loop();
        const LoopMode next = mode == LoopMode::None ? LoopMode::Playlist
                                                     : mode == LoopMode::Playlist ? LoopMode::Track
                                                                                  : LoopMode::None;
        m_window.playback().setLoop(next);
        refreshTransport();
    };
    m_collapse = addChild<Lingmo::ui::RoundImageButton>("collapse", 32);
    m_collapse->setIconMargins(9);
    m_collapse->setToolTip(tr("Back"));
    m_collapse->onClicked = [this] { m_window.setFullscreen(false); };

    setVisible(false);
    refreshTrack();
    refreshTransport();
}

void FullscreenOverlay::refreshTrack()
{
    const uint64_t id = m_window.playback().currentTrackId();
    if (id == m_trackId)
        return;
    m_trackId = id;
    const Track* track = m_window.library().track(id);
    if (track) {
        m_title->setText(track->title);
        m_artist->setText(track->artist);
        m_artwork->setSource(track->coverPath);
        m_backdrop->setSource(track->coverPath);
        m_artworkNote->setVisible(track->coverPath.empty());
        m_duration->setText(formatTime(track->duration));
    } else {
        m_title->setText(tr("Nothing playing"));
        m_artist->setText(std::string());
        m_artwork->setSource(std::string());
        m_backdrop->setSource(std::string());
        m_artworkNote->setVisible(true);
    }
    refreshLyrics();
    layout();
}

void FullscreenOverlay::refreshLyrics()
{
    m_lyrics = m_trackId && m_window.library().track(m_trackId)
        ? lyrics::findFor(m_window.library().track(m_trackId)->path)
        : Lyrics();
    // Rebuild the lyric labels under the scroll host.
    while (!m_lyricsHost->children().empty())
        m_lyricsHost->takeChild(m_lyricsHost->children().back().get());
    m_lyricLabels.clear();
    m_highlightedLine = -1;
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    // One label per line, centred; the host stacks them.
    for (const LyricLine& line : m_lyrics.lines) {
        Lingmo::ui::Label* label = m_lyricsHost->addChild<Lingmo::ui::Label>(line.text);
        label->setFontSize(theme.fontSize() + 4);
        label->setColor(Lingmo::ui::ColorId::DisabledText);
        label->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
        label->setWrap(true);
        m_lyricLabels.push_back(label);
    }
    // No lyrics: a quiet hint in their place.
    if (m_lyricLabels.empty()) {
        Lingmo::ui::Label* hint = m_lyricsHost->addChild<Lingmo::ui::Label>(tr("No lyrics for this track"));
        hint->setFontSize(theme.fontSize());
        hint->setColor(Lingmo::ui::ColorId::DisabledText);
        hint->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
        m_lyricLabels.push_back(hint);
    }
    m_lyricsScroll->requestLayout();
}

void FullscreenOverlay::refreshTransport()
{
    const bool playing = m_window.playback().player().state() == PlaybackState::Playing;
    m_play->setIconName(playing ? "media-pause" : "media-play");
    m_shuffle->setChecked(m_window.playback().shuffle());
    const LoopMode mode = m_window.playback().loop();
    m_repeat->setIconName(mode == LoopMode::Track ? "media-repeat-one" : "media-repeat");
    m_repeat->setChecked(mode != LoopMode::None);
}

void FullscreenOverlay::updatePosition(double position)
{
    m_elapsed->setText(formatTime(position));
    const double duration = m_window.playback().player().duration();
    if (duration > 0 && !m_seek->isHovered())
        m_seek->setValue(position / duration * 1000.0);
    if (!m_lyrics.timed)
        return;
    highlightLine(m_lyrics.lineAt(position));
}

void FullscreenOverlay::highlightLine(int index)
{
    if (index == m_highlightedLine)
        return;
    m_highlightedLine = index;
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    for (size_t i = 0; i < m_lyricLabels.size(); ++i) {
        if (int(i) == index && i < m_lyrics.lines.size() && !m_lyrics.lines[i].text.empty()) {
            m_lyricLabels[i]->setColor(Lingmo::ui::ColorId::Highlight);
            m_lyricLabels[i]->setWeight(600);
        } else {
            m_lyricLabels[i]->setColor(Lingmo::ui::ColorId::DisabledText);
            m_lyricLabels[i]->setWeight(400);
        }
    }
    // Bring the current line towards the middle of the viewport.
    if (index >= 0 && index < int(m_lyricLabels.size())) {
        const Lingmo::ui::RectF rect = m_lyricLabels[size_t(index)]->geometry();
        const double viewport = m_lyricsScroll->geometry().height;
        m_lyricsScroll->ensureVisible({rect.x, rect.y - viewport / 2 + rect.height, rect.width,
                                       rect.height * 2});
    }
    requestPaint();
}

void FullscreenOverlay::paint(Lingmo::ui::Painter& painter)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    // The tinted backdrop over the window's glass: an opaque panel that
    // carries the page.
    painter.fillRect(localRect(), theme.background);
    // The artwork floats on a soft shadow; without a cover the plate is a
    // wash of the accent, the same language as the Now Playing hero.
    const Lingmo::ui::RectF art = m_artwork->geometry();
    if (art.width > 0) {
        painter.drawOuterShadow(art, theme.bigRadius + 2, 10,
                                theme.darkMode ? Lingmo::ui::Color{0, 0, 0, 90}
                                               : Lingmo::ui::Color{0, 0, 0, 36},
                                {0, 3}, Lingmo::ui::Corners::Circular);
        if (m_artwork->source().empty()) {
            const Lingmo::ui::Color accent = Lingmo::ui::color(Lingmo::ui::ColorId::Highlight);
            painter.fillRoundedRect(art, theme.bigRadius + 2,
                                    Lingmo::ui::LinearGradient::vertical(
                                        art, accent.withAlpha(theme.darkMode ? 0.32 : 0.20),
                                        accent.withAlpha(theme.darkMode ? 0.14 : 0.08)));
        }
    }
}

void FullscreenOverlay::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    m_backdrop->setGeometry({0, 0, rect.width, rect.height});
    m_collapse->setGeometry({kPadding, 24, 32, 32});

    // The left column: artwork, title and artist.
    const double leftWidth = std::max(260.0, rect.width * 0.34);
    const double leftX = (rect.width - leftWidth - kPadding) / 2 < kPadding
        ? kPadding
        : (rect.width - leftWidth - kPadding) / 2;
    const double artworkSize = std::min(kArtworkSize, leftWidth);
    m_artwork->setGeometry({leftX + (leftWidth - artworkSize) / 2, 72, artworkSize, artworkSize});
    m_artworkNote->setGeometry({leftX + (leftWidth - 72) / 2, 72 + (artworkSize - 72) / 2, 72, 72});
    m_title->setGeometry({leftX, 72 + artworkSize + 20, leftWidth, 28});
    m_artist->setGeometry({leftX, 72 + artworkSize + 54, leftWidth, 20});

    // The lyrics take the right side.
    const double lyricsLeft = leftX + leftWidth + 24;
    const double lyricsWidth = rect.width - lyricsLeft - kPadding;
    m_lyricsScroll->setGeometry({lyricsLeft, 40, std::max(0.0, lyricsWidth), rect.height - 200});

    // The seek row and the transport, centred across the whole width.
    const double seekY = rect.height - 138;
    const Lingmo::ui::SizeF elapsedHint = m_elapsed->sizeHint();
    m_elapsed->setGeometry({kPadding + 16, seekY + 6, elapsedHint.width, elapsedHint.height});
    const Lingmo::ui::SizeF durationHint = m_duration->sizeHint();
    m_duration->setGeometry({rect.width - kPadding - 16 - durationHint.width, seekY + 6,
                             durationHint.width, durationHint.height});
    m_seek->setGeometry({kPadding + 16 + elapsedHint.width + 12, seekY,
                         rect.width - 2 * (kPadding + 16) - elapsedHint.width - durationHint.width - 24,
                         m_seek->sizeHint().height});

    const double transportY = rect.height - 96;
    const double clusterW = 34 + 38 + 52 + 38 + 34 + 4 * 12;
    double x = (rect.width - clusterW) / 2;
    m_shuffle->setGeometry({x, transportY + 4, 34, 34});
    x += 46;
    m_previous->setGeometry({x, transportY + 2, 38, 38});
    x += 50;
    m_play->setGeometry({x, transportY, 52, 52});
    x += 64;
    m_next->setGeometry({x, transportY + 2, 38, 38});
    x += 50;
    m_repeat->setGeometry({x, transportY + 4, 34, 34});
}

} // namespace music
