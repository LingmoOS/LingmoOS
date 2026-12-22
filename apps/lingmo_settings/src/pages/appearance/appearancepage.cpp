// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/paths.h"
#include "base/settings.h"
#include "lingmo/appearance/appearance.h"
#include "ui/cell_layout.h"
#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/choicerow.h"
#include "widgets/imageselectionitem.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo::ui;
using Lingmo::appearance::Appearance;
using Lingmo::i18n::tr;

namespace settings {

namespace {

constexpr std::array<Color, 7> kAccentColors = {accent::blue, accent::red, accent::green, accent::purple,
                                                accent::pink, accent::orange, accent::grey};

void fillGradientRect(Painter& painter, const RectF& area, const LinearGradient& gradient)
{
    Path path;
    path.addRect(area);
    painter.fillPath(path, gradient);
}

// ── miniature desktop drawing ─────────────────────────────────────────────
// The mode tiles and the control-style previews paint a small desktop from
// the real theme, accent colour, control style and widget colour style. No
// screenshot or fixed bitmap is baked in, so the previews stay legible in
// both themes and follow the accent.

void paintWallpaper(Painter& painter, const RectF& area, bool dark, Color accent)
{
    const Color top = dark ? Color::rgb(0x17263D) : Color::rgb(0xD7E5FF);
    const Color bottom = dark ? Color::rgb(0x0D1522) : Color::rgb(0xEBDDF8);
    fillGradientRect(painter, area, LinearGradient::vertical(area, top, bottom));

    const Color glow = dark ? accent.darker(1.45) : accent.lighter(1.65);
    painter.fillEllipse({area.x + area.width * 0.01, area.y - area.height * 0.38,
                         area.width * 0.56, area.height * 1.02},
                        glow.withAlpha(dark ? 0.55 : 0.48));
    painter.fillEllipse({area.x + area.width * 0.52, area.y + area.height * 0.22,
                         area.width * 0.58, area.height * 0.95},
                        (dark ? Color::rgb(0x6A4DFF) : Color::rgb(0xF5D8EF))
                                .withAlpha(dark ? 0.34 : 0.56));
    painter.fillEllipse({area.x + area.width * 0.25, area.y + area.height * 0.36,
                         area.width * 0.52, area.height * 0.38},
                        Color::rgb(0xFFFFFF).withAlpha(dark ? 0.06 : 0.18));
}

void paintMiniDesktop(Painter& painter, const RectF& area, bool dark, bool liquid,
                      int widgetStyle, Color accent)
{
    paintWallpaper(painter, area, dark, accent);

    const Color surface = dark ? Color::rgb(0x252932) : Color::rgb(0xFFFFFF);
    const Color ink = dark ? Color::rgb(0xF2F4F8) : Color::rgb(0x2A303C);
    const double width = area.width;
    const double height = area.height;

    // Menu bar: flat translucent in Classic, a finer glass strip in Liquid
    // Glass. The left has the app mark and menus, the right status glyphs.
    const double barHeight = std::max(5.0, height * 0.115);
    const Color barFill = liquid
            ? (dark ? Color::rgb(0x1D222B).withAlpha(0.64) : Color::rgb(0xFFFFFF).withAlpha(0.56))
            : (dark ? Color::rgb(0x191C22).withAlpha(0.86) : Color::rgb(0xFFFFFF).withAlpha(0.82));
    painter.fillRect({area.x, area.y, width, barHeight}, barFill);
    if (liquid)
        painter.fillRect({area.x, area.y, width, std::max(0.5, barHeight * 0.10)},
                         Color::rgb(0xFFFFFF).withAlpha(dark ? 0.18 : 0.55));
    painter.fillRect({area.x, area.y + barHeight - 0.5, width, 0.5},
                     ink.withAlpha(dark ? 0.12 : 0.08));
    const double mark = std::max(2.2, std::min(barHeight * 0.42, 4.4));
    painter.fillRoundedRect({area.x + width * 0.045, area.y + (barHeight - mark) / 2, mark, mark},
                            mark * 0.30, ink);
    const double dashHeight = std::max(1.0, barHeight * 0.16);
    painter.fillRoundedRect({area.x + width * 0.11, area.y + (barHeight - dashHeight) / 2,
                             width * 0.10, dashHeight},
                            dashHeight / 2, ink.withAlpha(0.72));
    painter.fillRoundedRect({area.x + width * 0.235, area.y + (barHeight - dashHeight) / 2,
                             width * 0.07, dashHeight},
                            dashHeight / 2, ink.withAlpha(0.42));
    for (int i = 0; i < 3; ++i) {
        const double statusHeight = barHeight * (0.16 + i * 0.07);
        painter.fillRoundedRect({area.right() - width * 0.195 + i * barHeight * 0.17,
                                 area.y + barHeight * 0.55 - statusHeight,
                                 std::max(0.9, barHeight * 0.10), statusHeight},
                                barHeight * 0.05, ink.withAlpha(0.72));
    }
    painter.drawRoundedRect({area.right() - width * 0.095, area.y + barHeight * 0.29,
                             width * 0.055, barHeight * 0.42},
                            {barHeight * 0.11, 0, Corners::Circular}, Color {0, 0, 0, 0}, 1,
                            ink.withAlpha(0.72));

    // Widget at the top-right, coloured by the real widget colour style.
    const double gap = std::max(3.0, width * 0.045);
    const double widgetW = width * 0.20;
    const double widgetH = height * 0.27;
    const double widgetX = area.right() - gap - widgetW;
    const double widgetY = area.y + barHeight + gap * 0.7;
    const double widgetR = std::min(6.0, widgetW * 0.22);
    const Color widgetTop = widgetStyle == 1
            ? (dark ? Color::rgb(0x575C67) : Color::rgb(0xCBD0DA))
            : accent.lighter(dark ? 1.18 : 1.10);
    const Color widgetBottom = widgetStyle == 1
            ? (dark ? Color::rgb(0x3E434D) : Color::rgb(0xB4BBC8))
            : accent;
    const RectF widget{widgetX, widgetY, widgetW, widgetH};
    painter.drawShadow(widget, widgetR, 2.5, Color::rgb(0x000000).withAlpha(dark ? 0.32 : 0.16), {0, 1});
    painter.fillRoundedRect(widget, widgetR,
                            LinearGradient::vertical(widget, widgetTop, widgetBottom));
    const Color widgetInk = widgetStyle == 1 ? ink.withAlpha(0.86) : Color::rgb(0xFFFFFF);
    const double sun = widgetW * 0.24;
    painter.fillEllipse({widget.x + widgetW * 0.18, widget.y + widgetH * 0.17, sun, sun},
                        widgetStyle == 1 ? widgetInk : Color::rgb(0xFFE08A));
    painter.fillEllipse({widget.x + widgetW * 0.32, widget.y + widgetH * 0.28,
                         widgetW * 0.36, widgetH * 0.26},
                        Color::rgb(0xFFFFFF).withAlpha(0.90));
    painter.fillRoundedRect({widget.x + widgetW * 0.18,
                             widget.y + widgetH * 0.67,
                             widgetW * 0.56, std::max(1.4, widgetH * 0.10)},
                            widgetH * 0.05, Color::rgb(0xFFFFFF).withAlpha(0.78));

    // Main window: opaque Classic surface or frosted Liquid Glass sheet.
    const double winX = area.x + width * 0.08;
    const double winY = area.y + barHeight + height * 0.16;
    const double winW = width * 0.66;
    const double winH = height * 0.52;
    const RectF window{winX, winY, winW, winH};
    const double windowRadius = liquid ? std::min(12.0, winH * 0.23)
                                       : std::min(6.0, winH * 0.13);
    if (liquid) {
        painter.drawShadow(window, windowRadius, 4.0,
                           Color::rgb(0x000000).withAlpha(dark ? 0.36 : 0.18), {0, 1.5});
        const Color glassTop = dark ? Color::rgb(0xFFFFFF).withAlpha(0.22)
                                    : Color::rgb(0xFFFFFF).withAlpha(0.72);
        const Color glassBottom = dark ? Color::rgb(0xFFFFFF).withAlpha(0.08)
                                       : Color::rgb(0xFFFFFF).withAlpha(0.38);
        painter.fillRoundedRect(window, windowRadius,
                                LinearGradient::vertical(window, glassTop, glassBottom));
        painter.fillRoundedRect({window.x + 2, window.y + 2, window.width - 4,
                                 window.height * 0.34},
                                std::max(2.0, windowRadius * 0.65),
                                Color::rgb(0xFFFFFF).withAlpha(dark ? 0.10 : 0.34));
        painter.drawRoundedRect(window, {windowRadius, 0, Corners::Circular},
                                Color {0, 0, 0, 0}, painter.borderWidth(1),
                                Color::rgb(0xFFFFFF).withAlpha(dark ? 0.36 : 0.78));
    } else {
        painter.drawShadow(window, windowRadius, 2.5,
                           Color::rgb(0x000000).withAlpha(dark ? 0.30 : 0.14), {0, 1});
        painter.fillRoundedRect(window, windowRadius, surface);
        painter.drawRoundedRect(window, {windowRadius, 0, Corners::Circular},
                                Color {0, 0, 0, 0}, painter.borderWidth(1),
                                ink.withAlpha(dark ? 0.16 : 0.10));
    }

    const double titleHeight = std::max(5.0, window.height * 0.17);
    const double dot = std::max(1.3, window.height * 0.038);
    const Color dotColors[] = {Color::rgb(0xFF5F57), Color::rgb(0xFEBC2E), Color::rgb(0x28C840)};
    for (int i = 0; i < 3; ++i) {
        painter.fillEllipse({window.x + window.width * 0.055 + i * dot * 2.4,
                             window.y + titleHeight * 0.5 - dot / 2, dot, dot},
                            dotColors[i].withAlpha(liquid ? 0.94 : 1.0));
    }

    painter.save();
    painter.clipRoundedRect(window, windowRadius, Corners::Circular);
    const double sidebarW = window.width * 0.30;
    painter.fillRect({window.x, window.y + titleHeight, sidebarW,
                      window.height - titleHeight},
                     ink.withAlpha(dark ? 0.07 : 0.055));
    painter.fillRoundedRect({window.x + window.width * 0.05,
                             window.y + titleHeight + window.height * 0.08,
                             window.width * 0.20, std::max(2.4, window.height * 0.085)},
                            std::max(1.2, window.height * 0.04), accent.withAlpha(0.32));
    const double lineHeight = std::max(1.1, window.height * 0.036);
    const double contentX = window.x + window.width * 0.37;
    const double contentW = window.width * 0.54;
    painter.fillRoundedRect({contentX, window.y + titleHeight + window.height * 0.11,
                             contentW * 0.56, lineHeight},
                            lineHeight / 2, ink.withAlpha(0.44));
    painter.fillRoundedRect({contentX, window.y + titleHeight + window.height * 0.23,
                             contentW * 0.82, lineHeight},
                            lineHeight / 2, ink.withAlpha(0.22));
    painter.fillRoundedRect({contentX, window.y + titleHeight + window.height * 0.34,
                             contentW * 0.68, lineHeight},
                            lineHeight / 2, ink.withAlpha(0.16));
    const RectF button{contentX + contentW * 0.46,
                       window.y + titleHeight + window.height * 0.55,
                       std::max(8.0, contentW * 0.52),
                       std::max(4.4, window.height * 0.14)};
    const double buttonRadius = button.height / 2;
    if (liquid)
        painter.fillRoundedRect(button, buttonRadius,
                                LinearGradient::vertical(button, accent.lighter(1.18), accent));
    else
        painter.fillRoundedRect(button, buttonRadius, accent);
    painter.fillRoundedRect({button.x + button.width * 0.28,
                             button.y + (button.height - std::max(1.0, button.height * 0.20)) / 2,
                             button.width * 0.44, std::max(1.0, button.height * 0.20)},
                            button.height * 0.10,
                            Color::rgb(0xFFFFFF).withAlpha(0.92));
    painter.restore();

    // Dock: a floating translucent pill with four small app marks.
    const double dockW = width * 0.44;
    const double dockH = std::max(6.0, height * 0.11);
    const RectF dock{area.x + (width - dockW) / 2,
                     area.bottom() - dockH - std::max(2.0, height * 0.035),
                     dockW, dockH};
    const double dockR = dockH / 2;
    painter.drawShadow(dock, dockR, 2.5, Color::rgb(0x000000).withAlpha(dark ? 0.30 : 0.15), {0, 1});
    if (liquid) {
        painter.fillRoundedRect(dock, dockR,
                                LinearGradient::vertical(dock,
                                                         Color::rgb(0xFFFFFF).withAlpha(dark ? 0.22 : 0.66),
                                                         Color::rgb(0xFFFFFF).withAlpha(dark ? 0.08 : 0.36)));
        painter.drawRoundedRect(dock, {dockR, 0, Corners::Circular}, Color {0, 0, 0, 0},
                                painter.borderWidth(1), Color::rgb(0xFFFFFF).withAlpha(dark ? 0.32 : 0.72));
    } else {
        painter.fillRoundedRect(dock, dockR, surface.withAlpha(dark ? 0.86 : 0.90));
        painter.drawRoundedRect(dock, {dockR, 0, Corners::Circular}, Color {0, 0, 0, 0},
                                painter.borderWidth(1), ink.withAlpha(dark ? 0.18 : 0.12));
    }
    const Color dockColors[] = {accent, Color::rgb(0xFF9F0A), Color::rgb(0x34C759),
                                Color::rgb(0xBF5AF2)};
    const double iconSize = dockH * 0.56;
    const double iconGap = dockH * 0.24;
    const double totalIcons = 4 * iconSize + 3 * iconGap;
    const double iconsX = dock.x + (dock.width - totalIcons) / 2;
    for (int i = 0; i < 4; ++i) {
        const double iconX = iconsX + i * (iconSize + iconGap);
        painter.fillRoundedRect({iconX, dock.y + (dock.height - iconSize) / 2, iconSize, iconSize},
                                iconSize * 0.28, dockColors[i]);
    }
}

// A responsive row of Auto, Light and Dark tiles. Each tile paints its own
// live mini desktop, so the previews scale with the window instead of
// stretching a fixed picture.
class ModeTile : public View
{
public:
    enum class Mode { Auto, Light, Dark };

    ModeTile(Mode mode, std::string text)
        : m_mode(mode)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(metrics::points(10));
        m_label->setWeight(500);
        m_label->setElide(Label::Elide::Right);
        m_label->setTextAlignment(Label::TextAlignment::Center);
        m_check = addChild<Icon>("check", 10);
        m_check->setColor(Color::rgb(0xFFFFFF));
        m_check->setVisible(false);
        setAccessibleName(m_label->text());
        setCursorShape(CursorShape::Pointer);
    }

    void setChecked(bool checked)
    {
        if (checked == m_checked)
            return;
        m_checked = checked;
        m_check->setVisible(checked);
        applyLabelColor();
        requestPaint();
    }

    bool isChecked() const { return m_checked; }

    void setLook(Color accent, bool liquid, int widgetStyle)
    {
        if (m_accent == accent && m_liquid == liquid && m_widgetStyle == widgetStyle) {
            applyLabelColor();
            return;
        }
        m_accent = accent;
        m_liquid = liquid;
        m_widgetStyle = widgetStyle;
        requestPaint();
    }

    std::function<void()> onClicked;

    SizeF sizeHint() const override { return {0, heightForWidth(160)}; }
    double heightForWidth(double width) const override
    {
        return 3 + previewHeightFor(width) + 6 + m_label->sizeHint().height + 3;
    }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

protected:
    void layout() override
    {
        const RectF preview = previewRect(localRect());
        const double labelHeight = m_label->sizeHint().height;
        m_label->setGeometry({0, preview.bottom() + 6, geometry().width, labelHeight});
        applyLabelColor();
        if (m_checked) {
            const double radius = badgeRadius(preview);
            const double icon = radius * 1.15;
            const double cx = preview.right() - radius - 3;
            const double cy = preview.y + radius + 3;
            m_check->setSize(icon);
            m_check->setGeometry({cx - icon / 2, cy - icon / 2, icon, icon});
        }
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF preview = previewRect(localRect());
        const double radius = std::min(10.0, preview.height * 0.16);
        painter.save();
        painter.clipRoundedRect(preview, radius, Corners::Circular);
        if (m_mode == Mode::Auto) {
            const double split = preview.x + preview.width * 0.5;
            painter.save();
            painter.clip({preview.x, preview.y, split - preview.x, preview.height});
            paintMiniDesktop(painter, preview, false, m_liquid, m_widgetStyle, m_accent);
            painter.restore();
            painter.save();
            painter.clip({split, preview.y, preview.right() - split, preview.height});
            paintMiniDesktop(painter, preview, true, m_liquid, m_widgetStyle, m_accent);
            painter.restore();
            painter.fillRect({split - 0.5, preview.y, 1, preview.height},
                             Color::rgb(0xFFFFFF).withAlpha(0.40));
        } else {
            paintMiniDesktop(painter, preview, m_mode == Mode::Dark, m_liquid,
                             m_widgetStyle, m_accent);
        }
        if (m_pressed)
            painter.fillRect(preview, Color::rgb(0x000000).withAlpha(theme.darkMode ? 0.14 : 0.06));
        painter.restore();

        const Color border = m_checked ? m_accent
                : (m_hovered || hasVisibleFocus() ? m_accent.withAlpha(0.55)
                                                  : theme.text.withAlpha(theme.darkMode ? 0.16 : 0.10));
        painter.drawRoundedRect(preview, {radius, 0, Corners::Circular}, Color {0, 0, 0, 0},
                                m_checked ? painter.borderWidth(2.5) : painter.borderWidth(1), border);
        if (m_checked) {
            const double badge = badgeRadius(preview);
            const double cx = preview.right() - badge - 3;
            const double cy = preview.y + badge + 3;
            painter.drawRoundedRect({cx - badge, cy - badge, badge * 2, badge * 2},
                                    {badge, 0, Corners::Circular}, m_accent,
                                    painter.borderWidth(1.5), Color::rgb(0xFFFFFF).withAlpha(0.92));
        }
        if (hasVisibleFocus())
            painter.strokeRoundedRect(preview.adjusted(-2, -2, 2, 2), radius + 2,
                                      color(ColorId::ButtonFocusRing), painter.borderWidth(2),
                                      Corners::Circular);
    }

    void pointerEnter() override
    {
        m_hovered = true;
        requestPaint();
    }

    void pointerLeave() override
    {
        m_hovered = false;
        m_pressed = false;
        requestPaint();
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;
        m_pressed = true;
        requestPaint();
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

    bool keyPress(const KeyEvent& event) override
    {
        if (event.key == key::Space || event.key == key::Return || event.key == key::KeypadEnter) {
            if (onClicked)
                onClicked();
            return true;
        }
        return false;
    }

    void focusIn(FocusReason) override { requestPaint(); }
    void focusOut() override { requestPaint(); }

private:
    static double previewHeightFor(double width)
    {
        return std::clamp(width / 1.55, 36.0, 148.0);
    }

    static RectF previewRect(const RectF& bounds)
    {
        return {3, 3, std::max(0.0, bounds.width - 6), previewHeightFor(bounds.width)};
    }

    static double badgeRadius(const RectF& preview)
    {
        return std::clamp(preview.height * 0.07, 6.5, 9.0);
    }

    void applyLabelColor()
    {
        const Theme& theme = Theme::current();
        m_label->setColor(m_checked ? m_accent : theme.text);
    }

    Mode m_mode;
    Label* m_label = nullptr;
    Icon* m_check = nullptr;
    Color m_accent = accent::blue;
    bool m_liquid = false;
    int m_widgetStyle = 0;
    bool m_checked = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

class ModeGrid : public View
{
public:
    ModeGrid() { setLayoutHints({.fillWidth = true}); }

    ModeTile* addTile(ModeTile::Mode mode, std::string text)
    {
        auto* tile = addChild<ModeTile>(mode, std::move(text));
        m_tiles.push_back(tile);
        return tile;
    }

    void setLook(Color accent, bool liquid, int widgetStyle)
    {
        for (ModeTile* tile : m_tiles)
            tile->setLook(accent, liquid, widgetStyle);
    }

    SizeF sizeHint() const override { return {0, heightForWidth(560)}; }
    double heightForWidth(double width) const override
    {
        const double cell = cellWidth(width);
        double tileHeight = 0;
        for (const ModeTile* tile : m_tiles)
            tileHeight = std::max(tileHeight, tile->heightForWidth(cell));
        return kPadV * 2 + tileHeight;
    }

protected:
    void layout() override
    {
        const double cell = cellWidth(geometry().width);
        double tileHeight = 0;
        for (ModeTile* tile : m_tiles)
            tileHeight = std::max(tileHeight, tile->heightForWidth(cell));
        double x = kPadH;
        for (ModeTile* tile : m_tiles) {
            tile->setGeometry({x, kPadV, cell, tileHeight});
            x += cell + kGap;
        }
    }

private:
    static constexpr double kPadH = 18;
    static constexpr double kPadV = 18;
    static constexpr double kGap = 14;

    static double cellWidth(double width)
    {
        return std::max(0.0, (width - 2 * kPadH - 2 * kGap) / 3);
    }

    std::vector<ModeTile*> m_tiles;
};

// The top card: the usual rounded card surface with a faint wash in the live
// accent colour, like the update hero.
class LookCard : public Card
{
public:
    LookCard()
        : Card(Card::Style::List)
    {
        setName("appearance:modes");
    }

protected:
    void paint(Painter& painter) override
    {
        Card::paint(painter);
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const Color tint = theme.highlight;
        const LinearGradient wash{{0, 0}, {bounds.width, bounds.height},
                                  {{0.0, tint.withAlpha(theme.darkMode ? 0.18 : 0.09)},
                                   {0.55, tint.withAlpha(theme.darkMode ? 0.05 : 0.025)},
                                   {1.0, tint.withAlpha(0.0)}}};
        painter.fillRoundedRect(bounds, 18, wash, themeCorners());
        painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), 17.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.08 : 0.05),
                                  painter.borderWidth(1), themeCorners());
    }
};

// One accent colour: a filled dot inside a ring drawn in the same colour
// while chosen, hovered or pressed. The dot is a parallel curve of the ring,
// so both stay concentric and the gap is even all round.
class AccentSwatch : public View
{
public:
    AccentSwatch(Color color, std::string name)
        : m_color(color)
    {
        m_check = addChild<Icon>("check", 11);
        m_check->setColor(Color::rgb(0xFFFFFF));
        m_check->setVisible(false);
        setAccessibleName(std::move(name));
        setCursorShape(CursorShape::Pointer);
    }

    void setChecked(bool checked)
    {
        if (checked == m_checked)
            return;
        m_checked = checked;
        m_check->setVisible(checked);
        requestLayout();
        requestPaint();
    }

    bool isChecked() const { return m_checked; }

    SizeF sizeHint() const override { return {36, 36}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    std::function<void()> onClicked;

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        const RectF dot = localRect().shrunk(Margins::all(6));
        const double size = 12;
        m_check->setSize(size);
        m_check->setColor(theme.highlightedText);
        m_check->setGeometry({dot.x + (dot.width - size) / 2, dot.y + (dot.height - size) / 2,
                              size, size});
    }

    void paint(Painter& painter) override
    {
        const RectF ring = localRect().shrunk(Margins::all(2));
        const RoundedShape circle{ring.width / 2, 0, Corners::Circular};
        if (m_checked)
            painter.drawRoundedRect(ring, circle, Color {0, 0, 0, 0}, painter.borderWidth(2),
                                    m_color.withAlpha(0.55));
        else if (m_pressed || m_hovered)
            painter.drawRoundedRect(ring, circle, Color {0, 0, 0, 0}, painter.borderWidth(1.5),
                                    m_color.withAlpha(m_pressed ? 0.55 : 0.28));
        const RectF dot = ring.shrunk(Margins::all(4));
        painter.drawRoundedRect(dot, {dot.width / 2, 0, Corners::Circular}, m_color);
        if (hasVisibleFocus())
            painter.strokeRoundedRect(localRect().adjusted(0.5, 0.5, -0.5, -0.5),
                                      localRect().width / 2 - 0.5,
                                      color(ColorId::ButtonFocusRing), painter.borderWidth(2),
                                      Corners::Circular);
    }

    void pointerEnter() override
    {
        m_hovered = true;
        requestPaint();
    }

    void pointerLeave() override
    {
        m_hovered = false;
        m_pressed = false;
        requestPaint();
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;
        m_pressed = true;
        requestPaint();
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

    bool keyPress(const KeyEvent& event) override
    {
        if (event.key == key::Space || event.key == key::Return || event.key == key::KeypadEnter) {
            if (onClicked)
                onClicked();
            return true;
        }
        return false;
    }

    void focusIn(FocusReason) override { requestPaint(); }
    void focusOut() override { requestPaint(); }

private:
    Color m_color;
    Icon* m_check;
    bool m_checked = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

// A responsive accent row: label and a short explanation on the left, the
// seven swatches on the right, stacking below the text on narrow windows.
class AccentPicker : public View
{
public:
    AccentPicker(std::string title, std::string subtitle)
    {
        setLayoutHints({.fillWidth = true});
        m_title = addChild<Label>(std::move(title));
        m_title->setFontSize(14);
        m_title->setWeight(500);
        m_subtitle = addChild<Label>(std::move(subtitle));
        m_subtitle->setFontSize(metrics::points(8));
        m_subtitle->setColor(ColorId::DisabledText);
        m_subtitle->setElide(Label::Elide::Right);
        m_row = addChild<Row>();
        m_row->setSpacing(6);
    }

    Row* options() const { return m_row; }

    SizeF sizeHint() const override { return {0, heightForWidth(600)}; }
    double heightForWidth(double width) const override
    {
        const SizeF options = m_row->sizeHint();
        const double titleHeight = m_title->sizeHint().height;
        const double subtitleHeight = m_subtitle->sizeHint().height;
        const double labelHeight = titleHeight + 2 + subtitleHeight;
        if (stacked(width, options.width))
            return kPadY + labelHeight + 12 + options.height + kPadY;
        return kPadY * 2 + std::max(labelHeight, options.height);
    }

protected:
    void layout() override
    {
        const SizeF options = m_row->sizeHint();
        const double titleHeight = m_title->sizeHint().height;
        const double subtitleHeight = m_subtitle->sizeHint().height;
        const double labelHeight = titleHeight + 2 + subtitleHeight;
        const double width = geometry().width;
        if (stacked(width, options.width)) {
            const double inner = std::max(0.0, width - 2 * kPadX);
            m_title->setGeometry({kPadX, kPadY, inner, titleHeight});
            m_subtitle->setGeometry({kPadX, kPadY + titleHeight + 2, inner, subtitleHeight});
            m_row->setGeometry({kPadX, kPadY + labelHeight + 12,
                                std::min(options.width, inner), options.height});
            return;
        }
        const double columnWidth = std::max(0.0, width - 2 * kPadX - options.width - kGap);
        const double contentHeight = std::max(labelHeight, options.height);
        const double top = (geometry().height - contentHeight) / 2;
        m_title->setGeometry({kPadX, top, columnWidth, titleHeight});
        m_subtitle->setGeometry({kPadX, top + titleHeight + 2, columnWidth, subtitleHeight});
        m_row->setGeometry({width - kPadX - options.width,
                            (geometry().height - options.height) / 2,
                            options.width, options.height});
    }

private:
    static constexpr double kPadX = 18;
    static constexpr double kPadY = 18;
    static constexpr double kGap = 24;

    bool stacked(double width, double optionsWidth) const
    {
        const double labelWidth = std::max(m_title->sizeHint().width, m_subtitle->sizeHint().width);
        return width < 2 * kPadX + optionsWidth + kGap + std::min(labelWidth, 280.0);
    }

    Label* m_title = nullptr;
    Label* m_subtitle = nullptr;
    Row* m_row = nullptr;
};

// A live Classic / Liquid Glass preview for the control style choice. The
// preview uses the current theme and accent, so the card stays coherent in
// dark mode and never shows a fixed light screenshot.
class ControlStylePreview : public View
{
public:
    enum class Style { Classic, Liquid };
    explicit ControlStylePreview(Style style)
        : m_style(style)
    {
    }

    SizeF sizeHint() const override { return {92, 64}; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const Color accent = theme.highlight;
        const bool dark = theme.darkMode;
        const RectF bounds = localRect();
        if (m_style == Style::Classic) {
            fillGradientRect(painter, bounds,
                             LinearGradient::vertical(bounds,
                                                      dark ? Color::rgb(0x282D36) : Color::rgb(0xEDF0F5),
                                                      dark ? Color::rgb(0x171B22) : Color::rgb(0xDDE2EC)));
            const RectF window{10, 8, 72, 48};
            const double radius = 6;
            painter.drawShadow(window, radius, 2.5,
                               Color::rgb(0x000000).withAlpha(dark ? 0.34 : 0.16), {0, 1});
            painter.fillRoundedRect(window, radius,
                                    dark ? Color::rgb(0x2C3038) : Color::rgb(0xF8F9FB));
            painter.drawRoundedRect(window, {radius, 0, Corners::Circular}, Color {0, 0, 0, 0},
                                    painter.borderWidth(1),
                                    dark ? Color::rgb(0x454B58) : Color::rgb(0xC6CBD6));
            const double dot = 2.8;
            const Color dots[] = {Color::rgb(0xFF5F57), Color::rgb(0xFEBC2E), Color::rgb(0x28C840)};
            for (int i = 0; i < 3; ++i)
                painter.fillEllipse({15.0 + i * 5.2, 13.5, dot, dot}, dots[i]);
            painter.fillRect({10, 20, 19, 36}, dark ? Color::rgb(0x262A31) : Color::rgb(0xEFF1F6));
            painter.fillRoundedRect({13, 25, 12, 3}, 1.5, accent.withAlpha(0.30));
            painter.fillRoundedRect({13, 31, 9, 2}, 1, (dark ? Color::rgb(0xF2F4F8) : Color::rgb(0x6E7685))
                                                              .withAlpha(0.45));
            painter.fillRoundedRect({33, 27, 28, 2.4}, 1.2,
                                    (dark ? Color::rgb(0xF2F4F8) : Color::rgb(0x59616E)).withAlpha(0.55));
            painter.fillRoundedRect({33, 33, 40, 2.4}, 1.2,
                                    (dark ? Color::rgb(0xF2F4F8) : Color::rgb(0x59616E)).withAlpha(0.22));
            painter.fillRoundedRect({33, 39, 22, 2.4}, 1.2,
                                    (dark ? Color::rgb(0xF2F4F8) : Color::rgb(0x59616E)).withAlpha(0.16));
            const RectF button{56, 43, 21, 8};
            painter.fillRoundedRect(button, 4, accent);
            painter.fillRoundedRect({63, 46, 7, 1.6}, 0.8, Color::rgb(0xFFFFFF).withAlpha(0.9));
        } else {
            const LinearGradient wallpaper{{bounds.x, bounds.y}, {bounds.right(), bounds.bottom()},
                                           {{0.0, accent.lighter(dark ? 1.25 : 1.35)},
                                            {0.55, accent},
                                            {1.0, accent.darker(dark ? 1.35 : 1.15)}}};
            fillGradientRect(painter, bounds, wallpaper);
            painter.fillEllipse({bounds.x - 18, bounds.y - 12, 50, 42},
                                Color::rgb(0xFFFFFF).withAlpha(dark ? 0.08 : 0.16));
            painter.fillEllipse({bounds.right() - 32, bounds.bottom() - 28, 50, 42},
                                Color::rgb(0xFFFFFF).withAlpha(dark ? 0.07 : 0.14));
            const RectF window{8, 8, 76, 48};
            const double radius = 13;
            painter.drawShadow(window, radius, 4.0,
                               Color::rgb(0x000000).withAlpha(dark ? 0.35 : 0.18), {0, 1.5});
            painter.fillRoundedRect(window, radius,
                                    LinearGradient::vertical(window,
                                                             Color::rgb(0xFFFFFF).withAlpha(dark ? 0.24 : 0.70),
                                                             Color::rgb(0xFFFFFF).withAlpha(dark ? 0.08 : 0.26)));
            painter.fillRoundedRect({window.x + 3, window.y + 3, window.width - 6, 14},
                                    radius * 0.68,
                                    Color::rgb(0xFFFFFF).withAlpha(dark ? 0.10 : 0.34));
            painter.drawRoundedRect(window, {radius, 0, Corners::Circular}, Color {0, 0, 0, 0},
                                    painter.borderWidth(1.5),
                                    Color::rgb(0xFFFFFF).withAlpha(dark ? 0.36 : 0.72));
            painter.fillRoundedRect({17, 35, 24, 11}, 5.5,
                                    Color::rgb(0xFFFFFF).withAlpha(dark ? 0.16 : 0.34));
            painter.fillRoundedRect({45, 35, 30, 11}, 5.5,
                                    Color::rgb(0xFFFFFF).withAlpha(dark ? 0.10 : 0.22));
            painter.fillRoundedRect({22, 39, 14, 2.2}, 1.1,
                                    Color::rgb(0xFFFFFF).withAlpha(dark ? 0.55 : 0.70));
            painter.fillRoundedRect({50, 39, 20, 2.2}, 1.1,
                                    Color::rgb(0xFFFFFF).withAlpha(dark ? 0.38 : 0.52));
        }
    }

private:
    Style m_style;
};

class AppearancePage : public Page
{
public:
    explicit AppearancePage(SettingsWindow& window)
        : Page(window, tr("Appearance"))
    {
        // Appearance mode: three live desktop previews.
        LookCard* modeCard = content()->addChild<LookCard>();
        modeCard->setLayoutHints({.fillWidth = true});
        m_modeGrid = modeCard->addChild<ModeGrid>();
        m_modeGrid->setName("appearance:mode-grid");
        m_auto = m_modeGrid->addTile(ModeTile::Mode::Auto, tr("Auto"));
        m_auto->setName("appearance:mode-auto");
        m_light = m_modeGrid->addTile(ModeTile::Mode::Light, tr("Light"));
        m_light->setName("appearance:mode-light");
        m_dark = m_modeGrid->addTile(ModeTile::Mode::Dark, tr("Dark"));
        m_dark->setName("appearance:mode-dark");
        m_auto->onClicked = [this] { m_appearance.setDarkModeSchedule(Appearance::SunsetToSunrise); };
        m_light->onClicked = [this] { chooseDarkMode(false); };
        m_dark->onClicked = [this] { chooseDarkMode(true); };

        // Theme: accent colour and widget colour style.
        Section* theme = content()->addChild<Section>(tr("Theme"));
        theme->setName("appearance:theme");

        Card* accentCard = theme->addChild<Card>(Card::Style::List);
        accentCard->setName("appearance:accent-card");
        m_accentPicker = accentCard->addChild<AccentPicker>(
                tr("Accent color"), tr("Used for buttons, selections and highlights."));
        m_accentPicker->setName("appearance:accent");
        m_accentPicker->options()->setName("appearance:accent-options");
        const std::array<std::string, 7> accentNames = {
                tr("Blue"), tr("Red"), tr("Green"), tr("Purple"),
                tr("Pink"), tr("Orange"), tr("Grey")};
        for (size_t i = 0; i < kAccentColors.size(); ++i) {
            auto* swatch = m_accentPicker->options()->addChild<AccentSwatch>(
                    kAccentColors[i], accentNames[i]);
            swatch->setName("appearance:accent-" + std::to_string(i));
            swatch->setToolTip(accentNames[i]);
            swatch->onClicked = [this, i] { m_appearance.setAccentColor(int(i)); };
            m_swatches.push_back(swatch);
        }

        Card* styleCard = theme->addChild<Card>(Card::Style::List);
        styleCard->setName("appearance:widget-card");
        auto* styles = styleCard->addChild<ChoiceRow>(tr("Widget color style"));
        const char* names[] = {tr("Automatic"), tr("Monochrome"), tr("Full Color")};
        for (int i = 0; i < 3; ++i) {
            auto* choice = styles->options()->addChild<ImageSelectionItem>(
                    std::make_unique<ShellPreview>(i == 0 ? ShellPreview::Style::WidgetAutomatic
                                                          : i == 1 ? ShellPreview::Style::WidgetMonochrome
                                                                   : ShellPreview::Style::WidgetColor),
                    names[i], SizeF{92, 64}, 0, ImageSelectionItem::PreviewFit::Cover);
            choice->setName("appearance:widget-style-" + std::to_string(i));
            choice->onClicked = [this, i] {
                Lingmo::base::Settings config(Lingmo::base::paths::lingmoConfig("filemanager"));
                config.setValue("DesktopWidgets/colorMode", i);
                config.sync();
                Lingmo::base::dbus::Proxy(Lingmo::base::dbus::Connection::session(),
                                          "org.lingmo.FileManager", "/FileManager",
                                          "org.lingmo.FileManager").send("RefreshWidgets");
                update();
            };
            m_widgetStyles.push_back(choice);
        }
        theme->addChild<Footnote>(tr("Automatic keeps widgets colorful on the active desktop and uses monochrome in the background."));

        // Control style (Liquid Glass / Classic). The installed settings
        // service reads the same Appearance/ControlStyle key from services.conf;
        // the page keeps writing it and notifying the service through D-Bus.
        Section* controlSection = content()->addChild<Section>(tr("Control style"));
        controlSection->setName("appearance:control");
        Card* controlCard = controlSection->addChild<Card>(Card::Style::List);
        controlCard->setName("appearance:control-card");
        auto* controlStyles = controlCard->addChild<ChoiceRow>(tr("Window style"));
        const char* styleNames[] = {tr("Classic"), tr("Liquid Glass")};
        for (int i = 0; i < 2; ++i) {
            auto* choice = controlStyles->options()->addChild<ImageSelectionItem>(
                    std::make_unique<ControlStylePreview>(
                            i == 0 ? ControlStylePreview::Style::Classic
                                   : ControlStylePreview::Style::Liquid),
                    styleNames[i], SizeF{92, 64}, 0, ImageSelectionItem::PreviewFit::Cover);
            choice->setName("appearance:control-style-" + std::to_string(i));
            choice->onClicked = [this, i] {
                Lingmo::base::Settings config(Lingmo::base::paths::lingmoConfig("services"));
                config.setValue("Appearance/ControlStyle", int64_t(i));
                config.sync();
                // Notify the compositor / appearance service via D-Bus.
                Lingmo::base::dbus::Proxy(Lingmo::base::dbus::Connection::session(),
                                          "org.lingmo.Services", "/org/lingmo/Services/Appearance",
                                          "org.lingmo.Services.Appearance")
                        .send("setControlStyle", int32_t(i));
                update();
            };
            m_controlStyles.push_back(choice);
        }
        controlSection->addChild<Footnote>(tr("Liquid Glass uses a frosted-glass material with subtle highlights and depth. Changes apply immediately without restarting."));

        // Desktop surfaces: the real Menu Bar and Desktop & Dock pages.
        Section* surfaces = content()->addChild<Section>(tr("Desktop surfaces"));
        surfaces->setName("appearance:surfaces");
        Card* surfaceCard = surfaces->addChild<Card>(Card::Style::List);
        auto* menu = surfaceCard->addChild<NavigationItem>(tr("Menu Bar"));
        menu->setName("appearance:menu-bar");
        menu->setLeading<RowIcon>("topbar.svg", Color::rgb(0x8585FC));
        menu->onClicked = [&window] { window.switchToPage("statusbar"); };
        auto* dock = surfaceCard->addChild<NavigationItem>(tr("Desktop & Dock"));
        dock->setName("appearance:desktop-dock");
        dock->setLeading<RowIcon>("dock.svg", Color::rgb(0x8585FC));
        dock->onClicked = [&window] { window.switchToPage("dock"); };

        // Text and icons: the real Fonts, Icon Theme and Cursor Style pages.
        Section* details = content()->addChild<Section>(tr("Text and icons"));
        details->setName("appearance:text-icons");
        Card* links = details->addChild<Card>(Card::Style::List);
        const std::array<std::tuple<const char*, const char*, Color, const char*>, 3> pages = {
                std::tuple{tr("Fonts"), "fonts.svg", Color::rgb(0xFE8433), "fonts"},
                {tr("Icon Theme"), "icontheme.svg", Color::rgb(0x2EC347), "icontheme"},
                {tr("Cursor Style"), "cursor.svg", Color::rgb(0x3385FF), "cursortheme"}};
        for (const auto& [title, icon, tint, id] : pages) {
            NavigationItem* item = links->addChild<NavigationItem>(title);
            item->setName(std::string("appearance:") + id);
            item->setLeading<RowIcon>(icon, tint);
            const std::string page = id;
            item->onClicked = [&window, page] { window.pushPage(page); };
        }

        m_subscription = m_appearance.changed.connect([this] { update(); });
        update();
    }

protected:
    void layout() override
    {
        // The theme follows the service too; its colours decide the checks.
        update();
        Page::layout();
    }

private:
    bool autoDarkMode() const { return m_appearance.darkModeSchedule() == Appearance::SunsetToSunrise; }

    void chooseDarkMode(bool dark)
    {
        m_appearance.setDarkModeSchedule(Appearance::Never);
        m_appearance.setDarkMode(dark);
    }

    int accentIndex(const Theme& theme) const
    {
        if (m_appearance.isAvailable()) {
            const int accent = m_appearance.accentColor();
            if (accent >= 0 && accent < int(kAccentColors.size()))
                return accent;
        }
        for (size_t i = 0; i < kAccentColors.size(); ++i)
            if (theme.highlight == kAccentColors[i])
                return int(i);
        return -1;
    }

    void update()
    {
        const Theme& theme = Theme::current();
        const bool automatic = autoDarkMode();
        const bool dark = m_appearance.isAvailable() ? m_appearance.darkMode() : theme.darkMode;
        const int widgetStyle = std::clamp(int(Lingmo::base::Settings(
                Lingmo::base::paths::lingmoConfig("filemanager")).intValue("DesktopWidgets/colorMode", 0)),
                0, 2);
        // Read control style directly from the settings file, as before.
        const int controlStyle = std::clamp(int(Lingmo::base::Settings(
                Lingmo::base::paths::lingmoConfig("services")).intValue("Appearance/ControlStyle", 0)),
                0, 1);
        const int accent = accentIndex(theme);
        const Color accentColor = accent >= 0 ? kAccentColors[accent] : theme.highlight;

        m_light->setChecked(!automatic && !dark);
        m_dark->setChecked(!automatic && dark);
        m_auto->setChecked(automatic);
        m_modeGrid->setLook(accentColor, controlStyle == 1, widgetStyle);
        for (size_t i = 0; i < m_swatches.size(); ++i)
            m_swatches[i]->setChecked(int(i) == accent);
        for (size_t i = 0; i < m_widgetStyles.size(); ++i)
            m_widgetStyles[i]->setChecked(int(i) == widgetStyle);
        for (size_t i = 0; i < m_controlStyles.size(); ++i)
            m_controlStyles[i]->setChecked(int(i) == controlStyle);
    }

    Appearance m_appearance;
    Lingmo::base::Subscription m_subscription;
    ModeGrid* m_modeGrid = nullptr;
    ModeTile* m_auto = nullptr;
    ModeTile* m_light = nullptr;
    ModeTile* m_dark = nullptr;
    AccentPicker* m_accentPicker = nullptr;
    std::vector<AccentSwatch*> m_swatches;
    std::vector<ImageSelectionItem*> m_widgetStyles;
    std::vector<ImageSelectionItem*> m_controlStyles;
};

} // namespace

static const PageRegistration registration("appearance", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<AppearancePage>(window);
});

} // namespace settings
