// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ui/color_mixer.h"
#include "ui/view.h"

namespace Lingmo::ui {

class Animation;

// A row of equal buttons, one of them current: a segmented control, a pill, or
// its tab bar, a rounded box. Each button is a Tab stop of its own; Space
// presses it and picks it on release.
class SegmentedControl : public View
{
public:
    enum class Style {
        Segmented,
        Tabs,
    };

    explicit SegmentedControl(std::vector<std::string> items = {}, Style style = Style::Segmented);
    ~SegmentedControl() override;

    void setItems(std::vector<std::string> items);
    size_t count() const { return m_segments.size(); }
    int currentIndex() const { return m_current; }
    // Does not call onCurrentChanged.
    void setCurrentIndex(int index);
    // The buttons' height inside the padding: 32 for a segmented control, 38
    // for a tab bar.
    void setContentHeight(double height);
    // Logical pixels; 0 follows the theme.
    void setFontSize(double size);
    // The segmented track; unset is the translucent one.
    void setTrackColor(std::optional<ColorRecipe> color);
    // Around the buttons: 2 for a segmented control, none for a tab bar.
    double padding() const;
    // A button's own width, its label's.
    double implicitItemWidth(size_t index) const;

    // The buttons' own widths, the padding and a small spacing; the buttons
    // share the width given equally.
    SizeF sizeHint() const override;
    bool acceptsPointer() const override { return true; }

    // After the user picked a button.
    std::function<void(int index)> onCurrentChanged;

protected:
    void layout() override;
    void paint(Painter& painter) override;
    void enabledChanged() override;
    void pointerPress(const PointerEvent& event) override;
    void pointerRelease(const PointerEvent& event) override;
    void pointerMove(const PointerEvent& event) override;
    void pointerEnter() override;
    void pointerLeave() override;

private:
    class Segment;

    RectF itemRect(size_t index) const;
    // The same at a fractional index: where the plate is while it slides.
    RectF itemRectAt(double index) const;
    int itemAt(PointF point) const;
    void pick(int index);
    void setPressed(int index);
    void updateColors();
    void updateHover();
    void animatePlate(double to);

    Style m_style;
    std::vector<Segment*> m_segments;
    int m_current = 0;
    int m_pressed = -1;
    int m_hovered = -1;
    bool m_pressShown = false;
    int m_pressTimer = 0;
    double m_contentHeight;
    double m_fontSize = 0;
    std::optional<ColorRecipe> m_trackColor;
    // Where the selected plate is drawn, in items: an integer at rest, a
    // fraction while it travels.
    double m_plateAt = 0;
    std::unique_ptr<Animation> m_plateAnimation;
};

// A tab bar.
class TabBar : public SegmentedControl
{
public:
    explicit TabBar(std::vector<std::string> items = {})
        : SegmentedControl(std::move(items), Style::Tabs)
    {
    }
};

} // namespace Lingmo::ui
