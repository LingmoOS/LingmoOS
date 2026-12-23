// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include "ui/view.h"
#include "widgets/card.h"

namespace Lingmo::ui {
class Icon;
class Label;
}

namespace settings {

class Picture;

// The card at the top of a page: the standard card surface with the page's
// roomier padding, so the summary sits in the same visual language as every
// other card.
class HeroCard : public Card
{
public:
    HeroCard();
};

// A small rounded metadata pill, such as "Beta" or "5 packages".
class HeroChip : public Lingmo::ui::View
{
public:
    explicit HeroChip(std::string text = {});

    void setText(std::string text);
    void setTone(Lingmo::ui::Color tone);

    Lingmo::ui::SizeF sizeHint() const override;

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;

private:
    Lingmo::ui::Label* m_label = nullptr;
    Lingmo::ui::Color m_tone;
};

// A rounded, tinted icon tile with a white glyph, for hero cards and overview
// cards. The glyph is a sidebar picture when it ends in ".svg", otherwise a
// toolkit icon name.
class GlyphTile : public Lingmo::ui::View
{
public:
    GlyphTile(std::string glyph, Lingmo::ui::Color tint, double size = 32);

    Lingmo::ui::SizeF sizeHint() const override { return {m_size, m_size}; }

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;

private:
    std::string m_glyph;
    Lingmo::ui::Color m_tint;
    double m_size;
    Picture* m_picture = nullptr;
    Lingmo::ui::Icon* m_icon = nullptr;
};

// A one-pixel rule between groups inside a padded card.
class Hairline : public Lingmo::ui::View
{
protected:
    void paint(Lingmo::ui::Painter& painter) override;
};

} // namespace settings
