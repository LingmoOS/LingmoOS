// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The full-screen now-playing overlay: the artwork over a backdrop tinted
// from the cover, the track's title and artist, the lyrics with the current
// line highlighted, and the transport. It covers the whole window; the
// collapse chevron returns to the pages.

#pragma once

#include "lyrics.h"
#include "playback.h"

#include "ui/scroll_view.h"
#include "ui/view.h"

namespace Lingmo::ui {
class Icon;
class ImageView;
class Label;
class RoundImageButton;
class Slider;
}

namespace music {

class MusicWindow;

class FullscreenOverlay : public Lingmo::ui::View
{
public:
    explicit FullscreenOverlay(MusicWindow& window);

    void refreshTrack();
    void refreshLyrics();
    void refreshTransport();
    void updatePosition(double position);

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;

private:
    void highlightLine(int index);

    MusicWindow& m_window;
    Lingmo::ui::ImageView* m_backdrop = nullptr;
    Lingmo::ui::ImageView* m_artwork = nullptr;
    Lingmo::ui::Icon* m_artworkNote = nullptr;
    Lingmo::ui::Label* m_title = nullptr;
    Lingmo::ui::Label* m_artist = nullptr;
    Lingmo::ui::ScrollView* m_lyricsScroll = nullptr;
    Lingmo::ui::View* m_lyricsHost = nullptr;
    Lingmo::ui::Slider* m_seek = nullptr;
    Lingmo::ui::Label* m_elapsed = nullptr;
    Lingmo::ui::Label* m_duration = nullptr;
    Lingmo::ui::RoundImageButton* m_shuffle = nullptr;
    Lingmo::ui::RoundImageButton* m_previous = nullptr;
    Lingmo::ui::RoundImageButton* m_play = nullptr;
    Lingmo::ui::RoundImageButton* m_next = nullptr;
    Lingmo::ui::RoundImageButton* m_repeat = nullptr;
    Lingmo::ui::RoundImageButton* m_collapse = nullptr;
    Lyrics m_lyrics;
    std::vector<Lingmo::ui::Label*> m_lyricLabels;
    int m_highlightedLine = -1;
    uint64_t m_trackId = 0;
};

} // namespace music
