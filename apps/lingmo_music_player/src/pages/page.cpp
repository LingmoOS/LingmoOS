// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "page.h"

#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace music {

namespace {

constexpr double kTileSize = 36;
constexpr double kCoverSize = 150;

} // namespace

// ---- NamedRow --------------------------------------------------------------

NamedRow::NamedRow(std::string glyph, Lingmo::ui::Color tileColor, std::string title, std::string subtitle)
    : m_glyph(std::move(glyph))
    , m_tileColor(tileColor)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    m_icon = addChild<Lingmo::ui::Icon>(m_glyph, 18);
    m_icon->setColor(m_tileColor);
    m_title = addChild<Lingmo::ui::Label>(std::move(title));
    m_title->setFontSize(theme.fontSize());
    m_title->setWeight(500);
    m_title->setElide(Lingmo::ui::Label::Elide::Right);
    m_subtitle = addChild<Lingmo::ui::Label>(std::move(subtitle));
    m_subtitle->setFontSize(theme.smallFontSize());
    m_subtitle->setColor(Lingmo::ui::ColorId::DisabledText);
    setCursorShape(Lingmo::ui::CursorShape::Pointer);
    setTracksHover(true);
}

void NamedRow::setSubtitle(std::string subtitle)
{
    m_subtitle->setText(std::move(subtitle));
}

void NamedRow::setSelected(bool selected)
{
    if (m_selected == selected)
        return;
    m_selected = selected;
    requestPaint();
}

void NamedRow::hoverChanged()
{
    m_hovered = isHovered();
    requestPaint();
}

void NamedRow::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    const double middle = rect.height / 2;
    m_icon->setGeometry({16 + (kTileSize - 18) / 2, middle - 9, 18, 18});
    const double textLeft = 16 + kTileSize + 12;
    m_title->setGeometry({textLeft, middle - 10, rect.width * 0.6, 20});
    m_subtitle->setGeometry({rect.width * 0.62, middle - 8, rect.width * 0.3, 16});
}

void NamedRow::paint(Lingmo::ui::Painter& painter)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    const Lingmo::ui::RectF rect = localRect();
    const Lingmo::ui::RectF tile = {16, rect.height / 2 - kTileSize / 2, kTileSize, kTileSize};
    painter.fillRoundedRect(tile, theme.mediumRadius, m_tileColor.withAlpha(0.16));
    if (m_selected || m_hovered)
        painter.fillRoundedRect(rect, theme.smallRadius,
                                m_selected ? theme.highlight.withAlpha(0.14) : theme.text.withAlpha(0.05));
}

void NamedRow::pointerRelease(const Lingmo::ui::PointerEvent& event)
{
    if (event.button != Lingmo::ui::MouseButton::Left)
        return;
    if (localRect().contains(event.position)) {
        if (onContextMenu && event.position.x > localRect().width - 40)
            onContextMenu();
        else if (onActivated)
            onActivated();
    }
}

// ---- AlbumCard ---------------------------------------------------------------

AlbumCard::AlbumCard(std::string coverPath)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    m_cover = addChild<Lingmo::ui::ImageView>(std::move(coverPath));
    m_cover->setFillMode(Lingmo::ui::ImageView::FillMode::PreserveAspectCrop);
    m_cover->setCornerRadius(theme.bigRadius);
    m_cover->setSourceSize({kCoverSize, kCoverSize});
    m_note = addChild<Lingmo::ui::Icon>("music-note", 44);
    m_note->setColor(Lingmo::ui::color(Lingmo::ui::ColorId::DisabledText));
    m_album = addChild<Lingmo::ui::Label>();
    m_album->setFontSize(theme.fontSize());
    m_album->setWeight(500);
    m_album->setElide(Lingmo::ui::Label::Elide::Right);
    m_album->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
    m_artist = addChild<Lingmo::ui::Label>();
    m_artist->setFontSize(theme.smallFontSize());
    m_artist->setColor(Lingmo::ui::ColorId::DisabledText);
    m_artist->setElide(Lingmo::ui::Label::Elide::Right);
    m_artist->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
    setCursorShape(Lingmo::ui::CursorShape::Pointer);
    setTracksHover(true);
}

void AlbumCard::setData(std::string album, std::string artist, std::string coverPath)
{
    m_album->setText(std::move(album));
    m_artist->setText(std::move(artist));
    m_cover->setSource(std::move(coverPath));
    m_note->setVisible(m_cover->source().empty());
    requestLayout();
}

void AlbumCard::hoverChanged()
{
    m_hovered = isHovered();
    requestPaint();
}

void AlbumCard::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    const double cover = std::min(kCoverSize, rect.width);
    m_cover->setGeometry({(rect.width - cover) / 2, 0, cover, cover});
    m_note->setGeometry({(rect.width - 44) / 2, cover / 2 - 22, 44, 44});
    m_album->setGeometry({0, cover + 8, rect.width, 18});
    m_artist->setGeometry({0, cover + 28, rect.width, 14});
}

void AlbumCard::paint(Lingmo::ui::Painter& painter)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    if (!m_cover->source().empty())
        return;
    // The placeholder plate behind the note glyph when there is no cover.
    const Lingmo::ui::RectF rect = localRect();
    const double cover = std::min(kCoverSize, rect.width);
    painter.fillRoundedRect({(rect.width - cover) / 2, 0, cover, cover}, theme.bigRadius,
                            theme.secondBackground);
    if (m_hovered)
        painter.fillRoundedRect({(rect.width - cover) / 2, 0, cover, cover}, theme.bigRadius,
                                theme.text.withAlpha(0.06));
}

void AlbumCard::pointerRelease(const Lingmo::ui::PointerEvent& event)
{
    if (event.button == Lingmo::ui::MouseButton::Left && localRect().contains(event.position)
        && onActivated)
        onActivated();
}

} // namespace music
