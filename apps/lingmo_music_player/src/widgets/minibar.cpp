// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "minibar.h"

#include "base/i18n.h"
#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/round_image_button.h"
#include "ui/slider.h"
#include "ui/theme.h"

using Lingmo::I18n::tr;

namespace music {

Minibar::Minibar()
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();

    m_thumb = addChild<Lingmo::ui::ImageView>();
    m_thumb->setFillMode(Lingmo::ui::ImageView::FillMode::PreserveAspectCrop);
    m_thumb->setCornerRadius(8);
    m_thumb->setSourceSize({40, 40});
    m_thumbNote = addChild<Lingmo::ui::Icon>("music-note", 18);
    m_thumbNote->setColor(Lingmo::ui::color(Lingmo::ui::ColorId::DisabledText));

    m_title = addChild<Lingmo::ui::Label>();
    m_title->setFontSize(theme.fontSize());
    m_title->setWeight(600);
    m_title->setElide(Lingmo::ui::Label::Elide::Right);
    m_artist = addChild<Lingmo::ui::Label>();
    m_artist->setFontSize(theme.smallFontSize());
    m_artist->setColor(Lingmo::ui::ColorId::DisabledText);
    m_artist->setElide(Lingmo::ui::Label::Elide::Right);

    m_shuffle = addChild<Lingmo::ui::RoundImageButton>("media-shuffle", 30);
    m_shuffle->setIconMargins(8);
    m_shuffle->setToolTip(tr("Shuffle"));
    m_shuffle->onClicked = [this] { if (onShuffleClicked) onShuffleClicked(); };
    m_previous = addChild<Lingmo::ui::RoundImageButton>("media-skip-backward", 34);
    m_previous->setIconMargins(9);
    m_previous->setToolTip(tr("Previous"));
    m_previous->onClicked = [this] { if (onPreviousClicked) onPreviousClicked(); };
    m_play = addChild<Lingmo::ui::RoundImageButton>("media-play", 40);
    m_play->setIconMargins(11);
    m_play->setBackgroundColor(Lingmo::ui::color(Lingmo::ui::ColorId::Highlight));
    m_play->setIconColor(Lingmo::ui::color(Lingmo::ui::ColorId::HighlightedText));
    m_play->setToolTip(tr("Play"));
    m_play->onClicked = [this] { if (onPlayPauseClicked) onPlayPauseClicked(); };
    m_next = addChild<Lingmo::ui::RoundImageButton>("media-skip-forward", 34);
    m_next->setIconMargins(9);
    m_next->setToolTip(tr("Next"));
    m_next->onClicked = [this] { if (onNextClicked) onNextClicked(); };
    m_repeat = addChild<Lingmo::ui::RoundImageButton>("media-repeat", 30);
    m_repeat->setIconMargins(8);
    m_repeat->setToolTip(tr("Repeat"));
    m_repeat->onClicked = [this] { if (onRepeatClicked) onRepeatClicked(); };

    m_volumeIcon = addChild<Lingmo::ui::Icon>("audio-volume-high", 16);
    m_volumeIcon->setColor(Lingmo::ui::color(Lingmo::ui::ColorId::DisabledText));
    m_volume = addChild<Lingmo::ui::Slider>();
    m_volume->setRange(0, 100);
    m_volume->setValue(100);
    m_volume->onMoved = [this](double value) { if (onVolumeChanged) onVolumeChanged(value); };
    m_queue = addChild<Lingmo::ui::RoundImageButton>("queue-music", 30);
    m_queue->setIconMargins(7);
    m_queue->setToolTip(tr("Play queue"));
    m_queue->onClicked = [this] { if (onOpenQueueClicked) onOpenQueueClicked(); };
}

void Minibar::setTrack(const std::string& title, const std::string& artist, const std::string& coverPath)
{
    m_title->setText(title);
    m_artist->setText(artist);
    m_thumb->setSource(coverPath);
    m_thumbNote->setVisible(coverPath.empty());
    requestLayout();
}

void Minibar::setPlaying(bool playing)
{
    m_play->setIconName(playing ? "media-pause" : "media-play");
    m_play->setToolTip(playing ? tr("Pause") : tr("Play"));
}

void Minibar::setVolume(double volume)
{
    m_volume->setValue(volume);
    const std::string icon = volume <= 0 ? "audio-volume-zero"
                                         : volume < 35 ? "audio-volume-low"
                                                       : volume < 70 ? "audio-volume-mid" : "audio-volume-high";
    m_volumeIcon->setIconName(icon);
}

void Minibar::setShuffle(bool shuffle)
{
    m_shuffle->setChecked(shuffle);
}

void Minibar::setRepeatMode(int mode)
{
    m_repeat->setIconName(mode == 2 ? "media-repeat-one" : "media-repeat");
    m_repeat->setChecked(mode != 0);
}

void Minibar::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    const double middle = rect.height / 2;
    m_thumb->setGeometry({16, middle - 20, 40, 40});
    m_thumbNote->setGeometry({16 + 11, middle - 9, 18, 18});
    // The transport cluster sits in the middle of the bar.
    const double shuffleW = 30, prevW = 34, playW = 40, nextW = 34, repeatW = 30;
    const double gap = 10;
    const double clusterW = shuffleW + prevW + playW + nextW + repeatW + 4 * gap;
    double x = (rect.width - clusterW) / 2;
    m_shuffle->setGeometry({x, middle - 15, shuffleW, shuffleW});
    x += shuffleW + gap;
    m_previous->setGeometry({x, middle - 17, prevW, prevW});
    x += prevW + gap;
    m_play->setGeometry({x, middle - 20, playW, playW});
    x += playW + gap;
    m_next->setGeometry({x, middle - 17, nextW, nextW});
    x += nextW + gap;
    m_repeat->setGeometry({x, middle - 15, repeatW, repeatW});

    // Title and artist to the right of the thumbnail, before the cluster.
    const double infoLeft = 16 + 40 + 12;
    const double infoRight = std::max(infoLeft, (rect.width - clusterW) / 2 - 12);
    const Lingmo::ui::SizeF titleHint = m_title->sizeHint();
    m_title->setGeometry({infoLeft, middle - titleHint.height - 2, std::max(0.0, infoRight - infoLeft),
                          titleHint.height});
    const Lingmo::ui::SizeF artistHint = m_artist->sizeHint();
    m_artist->setGeometry({infoLeft, middle + 2, std::max(0.0, infoRight - infoLeft), artistHint.height});

    // Volume and the queue button at the right end.
    const Lingmo::ui::SizeF iconHint = m_volumeIcon->sizeHint();
    const double volumeRight = rect.width - 16 - 30 - 12;
    m_queue->setGeometry({rect.width - 16 - 30, middle - 15, 30, 30});
    const double volumeLeft = volumeRight - 96;
    m_volumeIcon->setGeometry({volumeLeft, middle - iconHint.height / 2, iconHint.width, iconHint.height});
    m_volume->setGeometry({volumeLeft + iconHint.width + 8, middle - m_volume->sizeHint().height / 2,
                           volumeRight - volumeLeft - iconHint.width - 16, m_volume->sizeHint().height});
}

void Minibar::paint(Lingmo::ui::Painter& painter)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    // The hairline that separates the bar from the page above it.
    painter.drawHorizontalLine(0, 0, localRect().width, theme.text.withAlpha(0.10), 1);
}

} // namespace music
