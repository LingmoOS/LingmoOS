// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "ui/header_button.h"
#include "ui/view.h"

namespace Lingmo::ui {

// A row of header buttons on a single shared plate, one square each, with a
// hairline divider between neighbours.  Hidden buttons give up their square.
// The plate uses the same frosted-glass style as an individual HeaderButton
// but groups them so they read as one control.
class HeaderButtonGroup : public View
{
public:
    // Each button is one segment square, 26 logical pixels unless set.
    static constexpr double kSegment = 26;

    explicit HeaderButtonGroup(double segment = kSegment);

    // Add a button showing one of the toolkit glyphs, e.g. "search" or "sidebar".
    HeaderButton* addButton(std::string glyph, double glyphSize = 16);
    // Add a button of the caller's — a window control that draws its own
    // artwork, say. The group takes it over and draws its plate and states:
    // a bead round each glyph inside one shared plate reads as a second
    // control laid on the first.
    HeaderButton* addButton(std::unique_ptr<HeaderButton> button);
    const std::vector<HeaderButton*>& buttons() const { return m_buttons; }
    double segmentSize() const { return m_segment; }

    SizeF sizeHint() const override;

protected:
    void layout() override;
    void paint(Painter& painter) override;

private:
    double m_segment = kSegment;
    std::vector<HeaderButton*> m_buttons;
};

} // namespace Lingmo::ui
