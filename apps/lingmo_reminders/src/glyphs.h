// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

namespace Lingmo::ui {
class Color;
class Painter;
struct RectF;
} // namespace Lingmo::ui

namespace Reminders::glyphs {

// Draws a glyph centred in `box`, in 24x24 units scaled to the box's smaller
// side. Stroked glyphs use `stroke` logical pixels; filled ones ignore it.
// Names: calendar, calendar-grid, tray, flag, check, person, list, heart,
// star, tent, pizza, book, sun, bubble, people, gear, share, sort, plus,
// search, chevron-down, sidebar, rows.
void draw(ui::Painter& painter, const std::string& name, const ui::RectF& box,
          const ui::Color& color, double stroke = 1.6);

} // namespace Reminders::glyphs
