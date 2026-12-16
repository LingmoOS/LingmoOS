// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once


#include <functional>
#include <optional>
#include <string>

#include "shell/statusbar/bar_item.h"

namespace Lingmo::ui {
class Label;
class ThemeIcon;
}

namespace Lingmo::Shell {

// The efficient-mode shelf's status area, laid out as ChromeOS draws it: a
// row of chips on the taskbar's glass — the keyboard layout, the notification
// count, the date, and the time with the battery. The chips keep their own
// plates instead of bars and icons; the layout chip opens fcitx's input method
// switch, the date and the count open the notification centre, the time opens
// the control centre.
class ShelfTray final : public BarItem
{
public:
    enum class Chip {
        Layout,
        Count,
        Date,
        Time,
    };

    explicit ShelfTray(BarContext *bar);

    // The input method's theme icon, as fcitx5 names it; empty falls back to
    // the layout's short text.
    void setLayoutIcon(std::string iconName);
    void setLayoutCode(std::string code);
    void setDate(std::string text);
    void setTime(std::string text);
    // The number on the dark badge; 0 hides the count chip, as ChromeOS does.
    void setNotificationCount(int count);
    // The battery's artwork, and whether the machine has one at all.
    void setBattery(std::string file, bool present);
    void updateLook();

    double preferredWidth() const;
    std::function<void()> onPreferredWidthChanged;
    std::function<void(Chip)> onChipClicked;

    // Geometry in this item's coordinates; empty while the part is not shown.
    ui::RectF chipRect(Chip chip) const;
    ui::RectF countDotRect() const { return m_badgeRect; }
    ui::RectF countTextRect() const;
    ui::RectF batteryRect() const { return m_batteryRect; }

protected:
    void layout() override;
    void paint(ui::Painter &painter) override;
    void pointerMove(const ui::PointerEvent &event) override;
    void pointerLeave() override;
    void pointerPress(const ui::PointerEvent &event) override;
    void pointerRelease(const ui::PointerEvent &event) override;

private:
    // The taskbar's height every metric is a fraction of, as the reference
    // shelf's are of its own.
    double unit() const;
    double chipHeight() const;
    double chipGap() const;
    double chipPadding() const;
    double fontSize() const;
    double dotSize() const;
    double countGap() const;
    double innerGap() const;
    double batteryWidth() const;
    double batteryHeight() const;
    double countWidth() const;
    double dateWidth() const;
    double timeWidth() const;
    double edgeMargin() const;
    double contentWidth() const;

    std::optional<Chip> chipAt(const ui::PointF &position) const;
    void applyFonts();

    std::string m_layoutIcon;
    std::string m_layoutCode;
    std::string m_dateText;
    std::string m_timeText;
    std::string m_batteryFile;
    int m_count = 0;
    bool m_batteryPresent = false;
    int m_fontPx = 0;

    ui::ThemeIcon *m_layoutGlyph = nullptr;
    ui::Label *m_layout = nullptr;
    ui::Label *m_countLabel = nullptr;
    ui::Label *m_dateLabel = nullptr;
    ui::Label *m_timeLabel = nullptr;
    BarIcon *m_battery = nullptr;

    ui::RectF m_layoutRect;
    ui::RectF m_countRect;
    ui::RectF m_dateRect;
    ui::RectF m_timeRect;
    ui::RectF m_badgeRect;
    ui::RectF m_batteryRect;

    std::optional<Chip> m_hoverChip;
    std::optional<Chip> m_pressedChip;
};

} // namespace Lingmo::Shell
