// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/navigation_buttons.h"

namespace Lingmo::ui {

NavigationButtons::NavigationButtons(double segment, double glyphSize)
    : HeaderButtonGroup(segment)
    , m_back(addButton("chevron-left", glyphSize))
    , m_forward(addButton("chevron-right", glyphSize))
{
}

} // namespace Lingmo::ui
