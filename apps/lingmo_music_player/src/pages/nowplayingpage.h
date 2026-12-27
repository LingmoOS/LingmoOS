// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "正在播放" page: the playing track's artwork, title and transport
// across the top, the play queue underneath with its sort menu.

#pragma once

#include "page.h"
#include "widgets/tracklistview.h"

#include "base/i18n.h"
#include "base/signal.h"

namespace Lingmo::ui {
class Icon;
class ImageView;
class Label;
class Painter;
class RoundImageButton;
class Slider;
}

namespace music {

class MusicWindow;

class NowPlayingPage : public Page
{
public:
    explicit NowPlayingPage(MusicWindow& window);

    std::string title() const override { return Lingmo::I18n::tr("Now Playing"); }
    void activate() override;

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;

private:
    void refreshTrack();
    void refreshRows();
    void refreshTransport();
    void showSortMenu();

    Lingmo::ui::ImageView* m_artwork = nullptr;
    Lingmo::ui::Icon* m_artworkNote = nullptr;
    Lingmo::ui::Label* m_title = nullptr;
    Lingmo::ui::Label* m_artist = nullptr;
    Lingmo::ui::Slider* m_seek = nullptr;
    Lingmo::ui::Label* m_elapsed = nullptr;
    Lingmo::ui::Label* m_duration = nullptr;
    Lingmo::ui::RoundImageButton* m_shuffle = nullptr;
    Lingmo::ui::RoundImageButton* m_previous = nullptr;
    Lingmo::ui::RoundImageButton* m_play = nullptr;
    Lingmo::ui::RoundImageButton* m_next = nullptr;
    Lingmo::ui::RoundImageButton* m_repeat = nullptr;
    Lingmo::ui::RoundImageButton* m_expand = nullptr;
    Lingmo::ui::Label* m_queueTitle = nullptr;
    Lingmo::ui::RoundImageButton* m_sort = nullptr;
    TrackListView* m_queueList = nullptr;
    // The controller's fan-out subscriptions live as long as the page.
    std::vector<Lingmo::base::Subscription> m_subscriptions;
    int m_sortMode = 0; // 0 added, 1 title, 2 artist
    uint64_t m_currentId = 0;
};

} // namespace music
