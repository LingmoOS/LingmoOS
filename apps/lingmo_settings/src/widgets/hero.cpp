// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgets/hero.h"

#include "ui/icon.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/metrics.h"
#include "widgets/picture.h"

using namespace Lingmo::ui;

namespace settings {

HeroCard::HeroCard()
    : Card(Card::Style::Padded)
{
    setPadding({metrics::xl, metrics::l, metrics::xl, metrics::l});
    setSpacing(metrics::l);
}

HeroChip::HeroChip(std::string text)
{
    m_label = addChild<Label>(std::move(text));
    m_label->setFontSize(metrics::points(8));
    m_label->setWeight(600);
    m_label->setColor(ColorId::Text);
    m_tone = Theme::current().highlight;
}

void HeroChip::setText(std::string text)
{
    m_label->setText(std::move(text));
    requestLayout();
}

void HeroChip::setTone(Color tone)
{
    if (m_tone == tone)
        return;
    m_tone = tone;
    m_label->setColor(tone);
    requestPaint();
}

SizeF HeroChip::sizeHint() const
{
    return {m_label->sizeHint().width + 2 * metrics::s, metrics::s * 2 + m_label->sizeHint().height};
}

void HeroChip::layout()
{
    const SizeF size = sizeHint();
    const double height = m_label->sizeHint().height;
    m_label->setGeometry({metrics::s, (size.height - height) / 2, geometry().width - 2 * metrics::s, height});
}

void HeroChip::paint(Painter& painter)
{
    const Theme& theme = Theme::current();
    const RectF bounds = localRect();
    painter.fillRoundedRect(bounds, bounds.height / 2,
                            m_tone.withAlpha(theme.darkMode ? 0.24 : 0.13));
    painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), bounds.height / 2 - 0.5,
                              m_tone.withAlpha(theme.darkMode ? 0.24 : 0.16),
                              painter.borderWidth(1));
}

GlyphTile::GlyphTile(std::string glyph, Color tint, double size)
    : m_glyph(std::move(glyph))
    , m_tint(tint)
    , m_size(size)
{
    const bool picture = m_glyph.ends_with(".svg");
    m_picture = addChild<Picture>();
    m_icon = addChild<Icon>(std::string(), 16);
    m_picture->setVisible(picture);
    m_icon->setVisible(!picture);
    if (picture) {
        m_picture->setPath(dataPath("images/sidebar/dark/" + m_glyph));
        m_picture->setTint(Color::rgb(0xFFFFFF));
    } else {
        m_icon->setIconName(m_glyph);
        m_icon->setColor(Color::rgb(0xFFFFFF));
    }
    const double iconSize = size * 0.5;
    m_icon->setSize(iconSize);
}

void GlyphTile::layout()
{
    const double iconSize = m_size * 0.5;
    const RectF glyph{(geometry().width - iconSize) / 2, (geometry().height - iconSize) / 2, iconSize, iconSize};
    m_picture->setGeometry(glyph);
    m_icon->setGeometry(glyph);
}

void GlyphTile::paint(Painter& painter)
{
    const RectF bounds = localRect();
    painter.fillRoundedRect(bounds, m_size * 0.28, m_tint);
}

void Hairline::paint(Painter& painter)
{
    painter.fillRect({0, 0, geometry().width, 1}, Theme::current().text.withAlpha(0.08));
}

} // namespace settings
