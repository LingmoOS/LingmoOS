// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ui/color_mixer.h"
#include "ui/label.h"
#include "ui/theme.h"

namespace fm::widgetstyle {

// Apple's widget metrics: a standard 16 pt margin inside every card, so the
// twelve widget kinds share one rhythm instead of each choosing its own.
inline constexpr double kPadding = 16;
inline constexpr double kGap = 8;

// One type ramp for card content. Captions are the quiet, secondary lines;
// titles name the card's subject; values are the glanceable figures.
inline constexpr double kCaption = 13;
inline constexpr double kCaptionLarge = 14;
inline constexpr double kTitle = 15;
inline constexpr double kTitleLarge = 16;

// Secondary and tertiary text, matching the muted look of macOS widgets.
inline constexpr double kSecondaryAlpha = 0.62;
inline constexpr double kTertiaryAlpha = 0.45;

// Apple's system colours, used by the full-colour widgets. Monochrome mode
// replaces them with the theme's text colour at the call site.
inline ui::Color systemBlue() { return {0, 122, 255, 255}; }
inline ui::Color systemGreen() { return {52, 199, 89, 255}; }
inline ui::Color systemOrange() { return {255, 149, 0, 255}; }
inline ui::Color systemRed() { return {255, 59, 48, 255}; }
inline ui::Color systemYellow() { return {255, 214, 10, 255}; }

inline ui::Color secondary(const ui::Theme& theme)
{
    return theme.text.withAlpha(kSecondaryAlpha);
}

inline ui::Color tertiary(const ui::Theme& theme)
{
    return theme.text.withAlpha(kTertiaryAlpha);
}

// A muted caption: small, medium weight, secondary colour.
inline void applyCaption(ui::Label* label, const ui::Theme& theme, double size = kCaption)
{
    label->setFontSize(size);
    label->setWeight(500);
    label->setColor(ui::ColorRecipe(secondary(theme)));
}

// A card title: semibold and in the primary text colour.
inline void applyTitle(ui::Label* label, const ui::Theme& theme, double size = kTitle)
{
    label->setFontSize(size);
    label->setWeight(600);
    label->setColor(ui::ColorRecipe(theme.text));
}

// A hero figure, drawn light so it reads as an instrument rather than a label.
inline void applyValue(ui::Label* label, double size)
{
    label->setFontSize(size);
    label->setWeight(300);
    label->setVerticallyCentered(true);
}

} // namespace fm::widgetstyle
