// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bottom mini player: thumbnail, title and artist, the transport
// controls, volume, and the queue button. Sits at the bottom of the right,
// opaque content pane; a hairline separates it from the page above.

#pragma once

#include "ui/view.h"

#include <functional>
#include <memory>

namespace Lingmo::ui {
class Icon;
class ImageView;
class Label;
class RoundImageButton;
class Slider;
class Window;
}

namespace music {

class Minibar : public Lingmo::ui::View
{
public:
    Minibar();

    void setTrack(const std::string& title, const std::string& artist, const std::string& coverPath);
    void setPlaying(bool playing);
    void setVolume(double volume); // 0..100, without onVolumeChanged
    void setShuffle(bool shuffle);
    void setRepeatMode(int mode); // 0 none, 1 playlist, 2 single

    std::function<void()> onPlayPauseClicked;
    std::function<void()> onNextClicked;
    std::function<void()> onPreviousClicked;
    std::function<void()> onShuffleClicked;
    std::function<void()> onRepeatClicked;
    std::function<void(double)> onVolumeChanged; // 0..100
    std::function<void()> onOpenQueueClicked;    // the ⋮ button: the queue page
    std::function<void()> onOpenFullscreen;      // a click on the track info

    Lingmo::ui::SizeF sizeHint() const override { return {0, 56}; }

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;

private:
    Lingmo::ui::ImageView* m_thumb;
    Lingmo::ui::Icon* m_thumbNote;
    Lingmo::ui::Label* m_title;
    Lingmo::ui::Label* m_artist;
    Lingmo::ui::RoundImageButton* m_shuffle;
    Lingmo::ui::RoundImageButton* m_previous;
    Lingmo::ui::RoundImageButton* m_play;
    Lingmo::ui::RoundImageButton* m_next;
    Lingmo::ui::RoundImageButton* m_repeat;
    Lingmo::ui::Icon* m_volumeIcon;
    Lingmo::ui::Slider* m_volume;
    Lingmo::ui::RoundImageButton* m_queue;
};

} // namespace music
