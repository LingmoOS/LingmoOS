// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "ui/animation.h"
#include "ui/view.h"

namespace Lingmo::ui {

// A title bar button: window button artwork on a round plate that
// shows on hover, dimmed while the window is inactive.
class HeaderButton : public View
{
public:
    // An artwork such as "close", "minimize", "maximize", "restore", "add" or "menu".
    explicit HeaderButton(std::string artwork = {}, double size = 32);

    void setArtwork(std::string artwork);
    const std::string& artwork() const { return m_artwork; }
    // One of the toolkit's glyphs instead of window artwork, such as "chevron-left".
    void setGlyph(std::string name, double size = 16);
    // The pressed plate while set, as while the button's menu is open.
    void setChecked(bool checked);
    bool isChecked() const { return m_checked; }
    // The plate is the group's when the button is one of its segments: the
    // button then draws only its artwork, and the group draws the states.
    void setPlateVisible(bool visible);
    bool isPlateVisible() const { return m_plateVisible; }
    // What the plate or, in a group, the segment would be drawn from.
    double hoverAmount() const { return m_hoverAmount; }
    bool isDown() const { return m_pressed; }
    bool isHighlightedNow() const { return m_highlighted; }
    // The hovered plate without the pointer, as for a drop target.
    void setHighlighted(bool highlighted);

    // The plate's alpha over the header tint, hovered and pressed.
    struct PlateAlphas
    {
        double hovered;
        double pressed;
    };
    // 0.11/0.21 in light and 0.12/0.06 in dark unless set.
    void setPlateAlphas(PlateAlphas light, PlateAlphas dark);
    // The glyph or artwork in this colour instead of the header mode's tint;
    // the plates keep the tint.
    void setGlyphColor(std::optional<Color> color);

    SizeF sizeHint() const override { return {m_size, m_size}; }
    bool acceptsPointer() const override { return true; }

    std::function<void()> onClicked;

protected:
    // The artwork drawn now; a button may pick it from the window's state.
    virtual std::string currentArtwork() const { return m_artwork; }
    void paint(Painter& painter) override;
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerPress(const PointerEvent& event) override;
    void pointerRelease(const PointerEvent& event) override;

private:
    void animateHover(double target);
    // Repaints what shows the state: the button itself, and the group that
    // draws its plate when it is one segment of one.
    void paintState();

    std::string m_artwork;
    std::string m_glyph;
    double m_glyphSize = 16;
    double m_size;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_checked = false;
    bool m_highlighted = false;
    bool m_plateVisible = true;
    std::optional<Color> m_glyphColor;
    PlateAlphas m_light = {0.11, 0.21};
    PlateAlphas m_dark = {0.12, 0.06};
    // Hover fade: 0 = resting, 1 = fully hovered.
    double m_hoverAmount = 0;
    std::unique_ptr<Animation> m_hoverAnimation;
};

} // namespace Lingmo::ui
