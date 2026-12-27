// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string_view>

#include "lingmo/graphics/canvas.h"
#include "lingmo/graphics/color.h"
#include "lingmo/graphics/rect.h"

namespace Lingmo::render
{

// A small built-in vector icon set, so controls do not depend on an icon font.
enum class Icon
{
    Check,
    Close,
    Wifi,
    Bluetooth,
    Moon,
};

std::optional< Icon > iconFromName( std::string_view name );

// Draws the icon centred in `box`. `background` is only used by cut-out glyphs
// such as the crescent moon; pass the colour that is already behind the icon.
void drawIcon( Canvas& canvas,
               Icon icon,
               const Rect& box,
               Color ink,
               Color background = { 0, 0, 0, 0 } );

}  // namespace Lingmo::render
