// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "diskmanagerwindow.h"

#include "lingmo/files/volume_manager.h"
#include "globalmenu.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "ui/about_dialog.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/header_button.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/scroll_view.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using Lingmo::I18n::tr;

namespace disk {

namespace {

constexpr double kHeaderHeight = 46;
constexpr double kSidebarWidth = 220;
constexpr double kSideMargin = 24;
constexpr double kCardSpacing = 14;
constexpr double kPropertyRow = 46;

// Formats a byte count the way the Finder does: binary units labelled with the
// decimal names, two decimals from a gigabyte up, as "511.57 GB".
std::string formatSize(uint64_t bytes)
{
    const char* units[] = {"bytes", "KB", "MB", "GB", "TB", "PB"};
    double value = double(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 5) {
        value /= 1024.0;
        ++unit;
    }
    char buffer[32];
    if (unit == 0)
        std::snprintf(buffer, sizeof(buffer), "%llu bytes", (unsigned long long)bytes);
    else if (unit == 1)
        std::snprintf(buffer, sizeof(buffer), "%.1f %s", value, units[unit]);
    else
        std::snprintf(buffer, sizeof(buffer), "%.2f %s", value, units[unit]);
    return buffer;
}

// The drive's bus as the Connection row names it: NVMe for the nvme devices,
// otherwise UDisks2's ConnectionBus (usb, sata, mmc), with SATA as the fallback
// for a fixed drive that reports none.
std::string connectionLabel(const Disk& disk)
{
    if (disk.connectionBus == "nvme" || disk.device.rfind("nvme", 0) == 0)
        return "NVMe";
    if (disk.connectionBus == "usb")
        return "USB";
    if (disk.connectionBus == "sata")
        return "SATA";
    if (disk.connectionBus == "mmc")
        return "MMC";
    if (!disk.connectionBus.empty())
        return disk.connectionBus;
    return disk.removable ? "USB" : "SATA";
}

// The filesystem as a short name: UDisks2's IdType, or a fallback when the
// device holds no recognised filesystem.
std::string filesystemLabel(const Disk& disk)
{
    if (!disk.idType.empty())
        return disk.idType;
    if (disk.encrypted)
        return "Encrypted";
    return disk.filesystem ? tr("Unknown") : "—";
}

// The disk's subtitle line, as "511.57 GB · ext4 · NVMe".
std::string diskSubtitle(const Disk& disk)
{
    return formatSize(disk.size) + " · " + filesystemLabel(disk) + " · " + connectionLabel(disk);
}

// A white rounded card with a soft shadow: the surface every disk stat sits on.
class Card : public Lingmo::ui::View
{
public:
    Card() = default;

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const Lingmo::ui::RectF rect = localRect();
        const double radius = theme.bigRadius;
        painter.drawOuterShadow(rect, radius, 8,
                                Lingmo::ui::Color{0, 0, 0, uint8_t(theme.darkMode ? 30 : 18)}, {0, 2},
                                Lingmo::ui::Corners::Circular);
        painter.fillRoundedRect(rect, radius, theme.darkMode ? Lingmo::ui::color(Lingmo::ui::ColorId::SecondBackground)
                                                             : Lingmo::ui::Color{255, 255, 255, 255});
    }
};

// The rounded tile standing in for the drive's picture, as the Finder draws a
// disk: a grey body, a lighter label face and a status slot.
class DiskGlyph : public Lingmo::ui::View
{
public:
    Lingmo::ui::SizeF sizeHint() const override { return {56, 56}; }

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::RectF rect = localRect();
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        painter.fillRoundedRect(rect, 12, theme.darkMode ? Lingmo::ui::Color{255, 255, 255, 18}
                                                         : Lingmo::ui::Color{0, 0, 0, 12});
        const double w = rect.width * 0.50;
        const double h = w * 0.76;
        const Lingmo::ui::RectF body{rect.x + (rect.width - w) / 2, rect.y + (rect.height - h) / 2, w, h};
        painter.fillRoundedRect(body, w * 0.18,
                                theme.darkMode ? Lingmo::ui::Color{170, 176, 188, 255}
                                               : Lingmo::ui::Color{148, 154, 166, 255});
        const Lingmo::ui::RectF face{body.x + w * 0.13, body.y + h * 0.13, w * 0.74, h * 0.46};
        painter.fillRoundedRect(face, w * 0.10,
                                theme.darkMode ? Lingmo::ui::Color{230, 233, 238, 255}
                                               : Lingmo::ui::Color{247, 248, 250, 255});
        painter.fillRoundedRect({body.x + w * 0.22, body.y + h * 0.74, w * 0.22, std::max(1.5, h * 0.06)},
                                h * 0.03, Lingmo::ui::Color{255, 255, 255, 150});
    }
};

// The capacity bar, split into the used, other and free shares.
class CapacityBar : public Lingmo::ui::View
{
public:
    void setShares(uint64_t used, uint64_t other, uint64_t freeBytes)
    {
        if (used == m_used && other == m_other && freeBytes == m_free)
            return;
        m_used = used;
        m_other = other;
        m_free = freeBytes;
        requestPaint();
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, 12}; }

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::RectF rect = localRect();
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const double radius = rect.height / 2;
        painter.fillRoundedRect(rect, radius, theme.text.withAlpha(0.10));
        const double total = double(m_used + m_other + m_free);
        if (total <= 0)
            return;
        painter.save();
        painter.clip(rect);
        const double usedWidth = rect.width * double(m_used) / total;
        const double otherWidth = rect.width * double(m_other) / total;
        if (m_used > 0)
            painter.fillRect({rect.x, rect.y, usedWidth, rect.height}, theme.highlight);
        if (m_other > 0)
            painter.fillRect({rect.x + usedWidth, rect.y, otherWidth, rect.height}, theme.text.withAlpha(0.32));
        painter.restore();
    }

private:
    uint64_t m_used = 0;
    uint64_t m_other = 0;
    uint64_t m_free = 0;
};

// One legend entry under the bar: a dot and a name on the first line, the
// figure indented under the name on the second.
class LegendEntry : public Lingmo::ui::View
{
public:
    enum class Dot { Filled, Hollow };

    LegendEntry(std::string title, Dot dot, Lingmo::ui::Color colour)
        : m_dot(dot)
        , m_dotColour(colour)
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        m_title = addChild<Lingmo::ui::Label>(std::move(title));
        m_title->setFontSize(theme.smallFontSize() + 1);
        m_title->setColor(Lingmo::ui::ColorId::Text);
        m_value = addChild<Lingmo::ui::Label>();
        m_value->setFontSize(theme.smallFontSize() + 1);
        m_value->setColor(Lingmo::ui::ColorId::DisabledText);
    }

    void setValue(std::string value) { m_value->setText(std::move(value)); }

    Lingmo::ui::SizeF sizeHint() const override { return {0, 40}; }

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const double r = 4;
        const double cx = localRect().x + r + 1;
        const double cy = localRect().y + 10;
        const Lingmo::ui::RectF dot{cx - r, cy - r, 2 * r, 2 * r};
        if (m_dot == Dot::Filled)
            painter.fillEllipse(dot, m_dotColour);
        else
            painter.strokeRoundedRect(dot, r, m_dotColour, 1.5);
    }

    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_title->setGeometry({rect.x + 15, 0, std::max(0.0, rect.width - 15), 20});
        m_value->setGeometry({rect.x + 15, 20, std::max(0.0, rect.width - 15), 18});
    }

private:
    Dot m_dot;
    Lingmo::ui::Color m_dotColour;
    Lingmo::ui::Label* m_title = nullptr;
    Lingmo::ui::Label* m_value = nullptr;
};

// The hero card: the drive's tile, name and type line, then the capacity bar
// and its used / other / free legend.
class HeroCard : public Card
{
public:
    HeroCard()
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        m_glyph = addChild<DiskGlyph>();
        m_name = addChild<Lingmo::ui::Label>();
        m_name->setFontSize(theme.fontSize() + 9);
        m_name->setWeight(600);
        m_name->setColor(Lingmo::ui::ColorId::Text);
        m_name->setElide(Lingmo::ui::Label::Elide::Right);
        m_subtitle = addChild<Lingmo::ui::Label>();
        m_subtitle->setFontSize(theme.fontSize());
        m_subtitle->setColor(Lingmo::ui::ColorId::DisabledText);
        m_subtitle->setElide(Lingmo::ui::Label::Elide::Right);
        m_bar = addChild<CapacityBar>();
        m_used = addChild<LegendEntry>(tr("Used"), LegendEntry::Dot::Filled, theme.highlight);
        m_other = addChild<LegendEntry>(tr("Other"), LegendEntry::Dot::Filled, theme.text.withAlpha(0.32));
        m_free = addChild<LegendEntry>(tr("Free"), LegendEntry::Dot::Hollow, theme.text.withAlpha(0.45));
    }

    void setDisk(const Disk& disk)
    {
        m_name->setText(disk.name.empty() ? disk.device : disk.name);
        m_subtitle->setText(diskSubtitle(disk));

        uint64_t size = disk.size;
        uint64_t used = 0;
        uint64_t available = 0;
        if (!disk.mounts.empty()) {
            const Mount& mount = disk.mounts.front();
            if (mount.size > 0)
                size = mount.size;
            used = std::min(mount.used, size);
            available = std::min(mount.available, size > used ? size - used : 0);
        }
        const uint64_t rest = size > used ? size - used : 0;
        const uint64_t other = rest > available ? rest - available : 0;

        m_bar->setShares(used, other, available);
        m_used->setValue(formatSize(used));
        m_other->setValue(formatSize(other));
        m_free->setValue(formatSize(available));
    }

    void setEmpty()
    {
        m_name->setText(tr("No disks found"));
        m_subtitle->setText({});
        m_bar->setShares(0, 0, 0);
        m_used->setValue("—");
        m_other->setValue("—");
        m_free->setValue("—");
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, 196}; }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double pad = 24;
        m_glyph->setGeometry({pad, pad, 56, 56});

        const double tx = pad + 56 + 18;
        const double textWidth = std::max(0.0, rect.width - pad - tx);
        const Lingmo::ui::SizeF nameHint = m_name->sizeHint();
        m_name->setGeometry({tx, pad + 2, textWidth, nameHint.height});
        m_subtitle->setGeometry({tx, pad + 2 + nameHint.height + 4, textWidth, m_subtitle->sizeHint().height});

        const double barY = pad + 56 + 22;
        m_bar->setGeometry({pad, barY, std::max(0.0, rect.width - 2 * pad), 12});

        const double legendY = barY + 12 + 18;
        const double columnWidth = std::max(0.0, rect.width - 2 * pad) / 3.0;
        LegendEntry* entries[3] = {m_used, m_other, m_free};
        for (int i = 0; i < 3; ++i)
            entries[i]->setGeometry({pad + columnWidth * i, legendY, std::max(0.0, columnWidth - 10), 40});
    }

private:
    DiskGlyph* m_glyph = nullptr;
    Lingmo::ui::Label* m_name = nullptr;
    Lingmo::ui::Label* m_subtitle = nullptr;
    CapacityBar* m_bar = nullptr;
    LegendEntry* m_used = nullptr;
    LegendEntry* m_other = nullptr;
    LegendEntry* m_free = nullptr;
};

// One of the two spec cards under the hero: a label and its value per row,
// divided by hairlines.
class PropertyCard : public Card
{
public:
    struct Row
    {
        std::string label;
        std::string value;
    };

    void setRows(std::vector<Row> rows)
    {
        while (!children().empty())
            takeChild(children().front().get());
        m_rows.clear();
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        for (const Row& row : rows) {
            auto* label = addChild<Lingmo::ui::Label>(row.label);
            label->setFontSize(theme.fontSize());
            label->setColor(Lingmo::ui::ColorId::Text);
            label->setVerticallyCentered(true);
            label->setElide(Lingmo::ui::Label::Elide::Right);
            auto* value = addChild<Lingmo::ui::Label>(row.value.empty() ? std::string("—") : row.value);
            value->setFontSize(theme.fontSize());
            value->setColor(Lingmo::ui::ColorId::Text);
            value->setTextAlignment(Lingmo::ui::Label::TextAlignment::Right);
            value->setVerticallyCentered(true);
            value->setElide(Lingmo::ui::Label::Elide::Middle);
            m_rows.push_back({label, value});
        }
        requestLayout();
        requestPaint();
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, kPadTop * 2 + kPropertyRow * double(m_rows.size())}; }

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        Card::paint(painter);
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const Lingmo::ui::RectF rect = localRect();
        for (size_t i = 1; i < m_rows.size(); ++i) {
            const double y = kPadTop + kPropertyRow * double(i);
            painter.fillRect({kPad, y, std::max(0.0, rect.width - 2 * kPad), 1}, theme.text.withAlpha(0.07));
        }
    }

    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double inner = std::max(0.0, rect.width - 2 * kPad);
        for (size_t i = 0; i < m_rows.size(); ++i) {
            const double y = kPadTop + kPropertyRow * double(i);
            m_rows[i].first->setGeometry({kPad, y, inner * 0.5, kPropertyRow});
            m_rows[i].second->setGeometry({kPad + inner * 0.5, y, inner * 0.5, kPropertyRow});
        }
    }

private:
    static constexpr double kPad = 20;
    static constexpr double kPadTop = 10;
    std::vector<std::pair<Lingmo::ui::Label*, Lingmo::ui::Label*>> m_rows;
};

} // namespace

// A row in the sidebar: an icon, a title and, for a mountable volume, a small
// mount toggle at the trailing edge.
class DiskSidebarRow : public Lingmo::ui::View
{
public:
    DiskSidebarRow(std::string id, std::string title, std::string icon)
        : m_id(std::move(id))
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        m_icon = addChild<Lingmo::ui::ThemeIcon>(std::move(icon), 16);
        m_icon->setColor(Lingmo::ui::ColorId::Text);
        m_title = addChild<Lingmo::ui::Label>(std::move(title));
        m_title->setFontSize(theme.fontSize());
        m_title->setVerticallyCentered(true);
        m_title->setElide(Lingmo::ui::Label::Elide::Right);
        m_mount = addChild<Lingmo::ui::ThemeIcon>("go-up", 14);
        m_mount->setColor(Lingmo::ui::ColorId::DisabledText);
        m_mount->setVisible(false);
        setTracksHover(true);
        setCursorShape(Lingmo::ui::CursorShape::Pointer);
        setToolTip(m_title->text());
    }

    const std::string& id() const { return m_id; }

    void setCurrent(bool current)
    {
        if (current == m_current)
            return;
        m_current = current;
        m_icon->setColor(current ? Lingmo::ui::ColorId::HighlightedText : Lingmo::ui::ColorId::Text);
        m_title->setColor(current ? Lingmo::ui::ColorId::HighlightedText : Lingmo::ui::ColorId::Text);
        m_mount->setColor(current ? Lingmo::ui::ColorId::HighlightedText : Lingmo::ui::ColorId::DisabledText);
        requestPaint();
    }

    void setMountVisible(bool visible)
    {
        if (visible == m_mount->isVisible())
            return;
        m_mount->setVisible(visible);
        requestLayout();
    }

    std::function<void()> onActivated;
    std::function<void()> onToggleMount;

    Lingmo::ui::SizeF sizeHint() const override { return {0, 34}; }
    bool acceptsPointer() const override { return true; }

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        if (m_current)
            painter.fillRoundedRect(localRect(), 8, theme.highlight);
        else if (isHovered())
            painter.fillRoundedRect(localRect(), 8, theme.text.withAlpha(theme.darkMode ? 0.06 : 0.045));
    }

    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_icon->setGeometry({10, (rect.height - 16) / 2, 16, 16});
        const double right = m_mount->isVisible() ? 30 : 10;
        m_title->setGeometry({34, 0, std::max(0.0, rect.width - 34 - right), rect.height});
        if (m_mount->isVisible())
            m_mount->setGeometry({std::max(0.0, rect.width - 26), (rect.height - 14) / 2, 14, 14});
    }

    void hoverChanged() override { requestPaint(); }

    void pointerRelease(const Lingmo::ui::PointerEvent& event) override
    {
        if (event.button != Lingmo::ui::MouseButton::Left || !localRect().contains(event.position))
            return;
        if (m_mount->isVisible() && event.position.x >= geometry().width - 34) {
            if (onToggleMount)
                onToggleMount();
            return;
        }
        if (onActivated)
            onActivated();
    }

private:
    std::string m_id;
    Lingmo::ui::ThemeIcon* m_icon = nullptr;
    Lingmo::ui::Label* m_title = nullptr;
    Lingmo::ui::ThemeIcon* m_mount = nullptr;
    bool m_current = false;
};

// The grouped sidebar: section headings over rows of disks, as the Finder's
// Disk Utility lists internal drives and disk images apart.
class DiskSidebar : public Lingmo::ui::View
{
public:
    struct Entry
    {
        std::string id;
        std::string title;
        std::string icon;
        bool mountable = false;
    };
    struct Section
    {
        std::string title;
        std::vector<Entry> entries;
    };

    DiskSidebar() = default;

    void setSections(std::vector<Section> sections)
    {
        while (!children().empty())
            takeChild(children().front().get());
        m_rows.clear();
        for (const Section& section : sections) {
            if (section.entries.empty())
                continue;
            auto* header = addChild<Lingmo::ui::Label>(section.title);
            header->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
            header->setColor(Lingmo::ui::ColorId::DisabledText);
            header->setVerticallyCentered(true);
            for (const Entry& entry : section.entries) {
                auto* row = addChild<DiskSidebarRow>(entry.id, entry.title, entry.icon);
                row->setMountVisible(entry.mountable);
                row->onActivated = [this, id = entry.id] { select(id); };
                row->onToggleMount = [this, id = entry.id] {
                    if (onToggleMount)
                        onToggleMount(id);
                };
                m_rows.push_back(row);
            }
        }
        requestLayout();
        applyCurrent();
    }

    void setCurrent(const std::string& id)
    {
        m_current = id;
        applyCurrent();
    }

    std::function<void(const std::string&)> onActivated;
    std::function<void(const std::string&)> onToggleMount;

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double inner = std::max(0.0, rect.width - 24);
        double y = 10;
        for (const auto& child : children()) {
            if (auto* header = dynamic_cast<Lingmo::ui::Label*>(child.get())) {
                y += 10;
                header->setGeometry({22, y, std::max(0.0, inner - 10), 20});
                y += 20 + 6;
            } else if (auto* row = dynamic_cast<DiskSidebarRow*>(child.get())) {
                row->setGeometry({12, y, inner, 34});
                y += 34 + 2;
            }
        }
    }

private:
    void select(const std::string& id)
    {
        m_current = id;
        applyCurrent();
        if (onActivated)
            onActivated(id);
    }
    void applyCurrent()
    {
        for (DiskSidebarRow* row : m_rows)
            row->setCurrent(row->id() == m_current);
    }

    std::vector<DiskSidebarRow*> m_rows;
    std::string m_current;
};

namespace {

// The scrolled content of the detail pane: the hero card, then the two spec
// cards side by side.
class DetailContent : public Lingmo::ui::View
{
public:
    DetailContent()
    {
        m_hero = addChild<HeroCard>();
        m_left = addChild<PropertyCard>();
        m_right = addChild<PropertyCard>();
    }

    HeroCard* hero() const { return m_hero; }
    PropertyCard* leftProperties() const { return m_left; }
    PropertyCard* rightProperties() const { return m_right; }

    double heightForWidth(double width) const override
    {
        (void)width;
        return kSideMargin + m_hero->sizeHint().height + kCardSpacing
             + std::max(m_left->sizeHint().height, m_right->sizeHint().height) + kSideMargin;
    }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double inner = std::max(0.0, rect.width - 2 * kSideMargin);
        double y = kSideMargin;

        const double heroHeight = m_hero->sizeHint().height;
        m_hero->setGeometry({kSideMargin, y, inner, heroHeight});
        y += heroHeight + kCardSpacing;

        const double rowHeight = std::max(m_left->sizeHint().height, m_right->sizeHint().height);
        const double half = std::max(0.0, (inner - kCardSpacing) / 2);
        m_left->setGeometry({kSideMargin, y, half, rowHeight});
        m_right->setGeometry({kSideMargin + half + kCardSpacing, y, half, rowHeight});
    }

private:
    HeroCard* m_hero = nullptr;
    PropertyCard* m_left = nullptr;
    PropertyCard* m_right = nullptr;
};

// The header's content: the menu fallback on the right.
class HeaderContent : public Lingmo::ui::View
{
public:
    HeaderContent()
    {
        menu = addChild<Lingmo::ui::HeaderButton>("menu", 32);
        menu->setName("menu-button");
    }

    Lingmo::ui::HeaderButton* menu = nullptr;

protected:
    void layout() override
    {
        const double height = geometry().height;
        const double right = geometry().width - 8;
        if (menu->isVisible())
            menu->setGeometry({right - 32, (height - 32) / 2, 32, 32});
    }
};

// The root: header across the top, then the sidebar and card content columns.
class DiskRoot : public Lingmo::ui::View
{
public:
    DiskRoot(DiskManagerWindow& owner, Lingmo::ui::WindowHeader* header)
        : m_owner(owner)
        , m_header(header)
    {
        setName("disk-root");
    }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_header->setGeometry({0, 0, rect.width, kHeaderHeight});
        if (Lingmo::ui::Window* surface = window())
            surface->setBackgroundBlur(rect, Lingmo::ui::Theme::current().windowRadius);
        m_owner.layoutContent({0, 0, rect.width, rect.height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::RectF rect = localRect();
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const double side = std::min(kSidebarWidth, rect.width);
        // Left sidebar + right content plane, both full-height so the
        // translucent header overlays them instead of becoming a separate band.
        painter.fillRect({side, 0, rect.width - side, rect.height}, theme.background);
        painter.fillRect({0, 0, side, rect.height}, theme.secondBackground);
        painter.fillRect({side, 0, 1, rect.height}, theme.text.withAlpha(0.08));
    }

private:
    DiskManagerWindow& m_owner;
    Lingmo::ui::WindowHeader* m_header;
};

} // namespace

DiskManagerWindow::DiskManagerWindow()
    : m_volumes(std::make_unique<Lingmo::Files::VolumeManager>())
    , m_model(std::make_unique<DiskModel>(*m_volumes))
    , m_window(std::make_unique<Lingmo::ui::Window>())
{
    m_window->setTitle(tr("Disk Utility"));
    m_window->setRestoresSize("diskManager");
    m_window->setMinimumSize({820, 560});
    m_window->resize({1040, 660});

    m_about = std::make_unique<Lingmo::ui::AboutDialog>(m_window.get());
    m_about->setName(tr("Disk Utility"));
    m_about->setIconSource("lingmo-disk-manager");
    m_about->setDescription(tr("Drives, volumes and their capacity."));

    m_menu = std::make_unique<GlobalMenu>(Lingmo::ui::Application::instance()->sessionBus(), [this](int32_t id) {
        if (id == 4) { // About
            showAbout();
        } else if (id == 2) { // Quit
            Lingmo::ui::Application::instance()->quit();
        }
    });

    auto header = std::make_unique<Lingmo::ui::WindowHeader>(kHeaderHeight);
    header->setMinimizeVisible(true);
    header->setMaximizeVisible(true);
    header->setCloseVisible(true);
    header->setButtonMargin(4);
    header->setButtonsCentered(true);
    m_header = header.get();
    auto headerContent = std::make_unique<HeaderContent>();
    m_menuButton = headerContent->menu;
    m_menuButton->onClicked = [this] { showMenu(); };
    header->setContentView(std::move(headerContent));

    auto root = std::make_unique<DiskRoot>(*this, m_header);
    m_root = root.get();
    root->addChild(std::move(header));

    // The app name sits at the top of the sidebar; the page title sits at the
    // top of the content plane, as the two halves of the header band.
    m_appTitle = root->addChild<Lingmo::ui::Label>(tr("Disks"));
    m_appTitle->setVerticallyCentered(true);
    m_appTitle->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
    m_appTitle->setColor(Lingmo::ui::ColorId::DisabledText);

    m_pageTitle = root->addChild<Lingmo::ui::Label>(tr("Disk Utility"));
    m_pageTitle->setVerticallyCentered(true);
    m_pageTitle->setFontSize(Lingmo::ui::Theme::current().fontSize() + 2);
    m_pageTitle->setWeight(600);
    m_pageTitle->setColor(Lingmo::ui::ColorId::Text);

    m_sidebar = root->addChild<DiskSidebar>();
    m_sidebar->onActivated = [this](const std::string& id) { selectDisk(id); };
    m_sidebar->onToggleMount = [this](const std::string& id) {
        const Disk* disk = m_model->disk(id);
        if (!disk)
            return;
        if (disk->mounted())
            m_model->unmount(id);
        else
            m_model->mount(id);
    };

    m_detail = root->addChild<Lingmo::ui::ScrollView>();
    m_detail->setName("disk-detail");
    m_detail->setScrollDirections(false, true);

    m_window->setContentView(std::move(root));

    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    const bool glass = m_window->backgroundGlassAvailable();
    m_window->setBackgroundColor(glass ? Lingmo::ui::Color{0, 0, 0, 0} : theme.background);
    if (glass) {
        Lingmo::ui::GlassMaterial material;
        material.blurSigma = 20;
        if (theme.darkMode) {
            material.tintRed = 0.18;
            material.tintGreen = 0.18;
            material.tintBlue = 0.20;
        }
        m_window->setBackgroundGlass(material);
    } else {
        m_window->setBackgroundGlass(std::nullopt);
    }
    m_window->setBackgroundBlur({0, 0, kSidebarWidth, 660}, theme.windowRadius);

    m_window->onCloseRequested = [this] {
        Lingmo::base::EventLoop::current()->post([this] { Lingmo::ui::Application::instance()->quit(); });
    };

    m_menuSubscription = m_menu->availabilityChanged.connect([this](bool available) {
        m_menuButton->setVisible(!available);
        m_header->requestLayout();
    });
    m_menuButton->setVisible(!m_menu->available());

    m_modelSubscription = m_model->changed.connect([this] {
        rebuildSidebar();
        refreshDetail();
    });
    rebuildSidebar();
}

DiskManagerWindow::~DiskManagerWindow() = default;

void DiskManagerWindow::show()
{
    m_window->show();
}

void DiskManagerWindow::showAbout()
{
    m_about->show();
}

void DiskManagerWindow::selectDisk(const std::string& id)
{
    m_current = id;
    m_sidebar->setCurrent(id);
    refreshDetail();
}

void DiskManagerWindow::rebuildSidebar()
{
    // Internal drives and disk images are listed apart, as Disk Utility does.
    DiskSidebar::Section internal{tr("Internal"), {}};
    DiskSidebar::Section images{tr("Disk Images"), {}};

    for (const Disk& disk : m_model->disks()) {
        DiskSidebar::Entry entry;
        entry.id = disk.id;
        entry.title = disk.name.empty() ? disk.device : disk.name;
        entry.icon = disk.icon.empty() ? "drive-harddisk" : disk.icon;
        entry.mountable = !disk.system;
        if (disk.system || (!disk.removable && !disk.optical))
            internal.entries.push_back(std::move(entry));
        else
            images.entries.push_back(std::move(entry));
    }

    m_sidebar->setSections({std::move(internal), std::move(images)});

    if (m_current.empty() && !m_model->disks().empty())
        m_current = m_model->disks().front().id;
    if (!m_current.empty())
        m_sidebar->setCurrent(m_current);
    refreshDetail();
}

void DiskManagerWindow::refreshDetail()
{
    auto content = std::make_unique<DetailContent>();

    const std::vector<Disk>& disks = m_model->disks();
    const Disk* selected = m_model->disk(m_current);
    if (!selected && !disks.empty())
        selected = &disks.front();

    if (!selected) {
        content->hero()->setEmpty();
        content->leftProperties()->setRows({});
        content->rightProperties()->setRows({});
    } else {
        content->hero()->setDisk(*selected);

        uint64_t size = selected->size;
        uint64_t used = 0;
        uint64_t available = 0;
        std::string mountPoint;
        if (!selected->mounts.empty()) {
            const Mount& mount = selected->mounts.front();
            if (mount.size > 0)
                size = mount.size;
            used = std::min(mount.used, size);
            available = std::min(mount.available, size > used ? size - used : 0);
            mountPoint = mount.path;
        }

        content->leftProperties()->setRows({
            {tr("Mount Point"), mountPoint},
            {tr("Capacity"), formatSize(size)},
            {tr("Available"), formatSize(available)},
            {tr("Used"), formatSize(used)},
            {tr("UUID"), selected->idUuid},
        });
        content->rightProperties()->setRows({
            {tr("Type"), filesystemLabel(*selected)},
            {tr("Owner"), selected->owner},
            {tr("Connection"), connectionLabel(*selected)},
            {tr("Device"), selected->device},
        });
    }

    m_detail->setContentView(std::move(content));
    m_root->requestLayout();
}

void DiskManagerWindow::showMenu()
{
    m_localMenu = std::make_unique<Lingmo::ui::Menu>();
    Lingmo::ui::Menu& menu = *m_localMenu;
    menu.addItem(tr("Quit"), [] { Lingmo::ui::Application::instance()->quit(); });
    menu.addSeparator();
    Lingmo::ui::Menu* help = menu.addSubmenu(tr("Help"));
    help->addItem(tr("About Disk Utility"), [this] { showAbout(); });
    menu.popupFor(m_menuButton, 4);
}

void DiskManagerWindow::layoutContent(const Lingmo::ui::RectF& area)
{
    // The app name sits at the top of the sidebar and the page title at the top
    // of the content plane, both inside the translucent header band; the list
    // and the detail content begin below it.
    m_appTitle->setGeometry({20, 0, kSidebarWidth - 40, kHeaderHeight});
    m_pageTitle->setGeometry({kSidebarWidth + kSideMargin, 0,
                              std::max(0.0, area.width - kSidebarWidth - 2 * kSideMargin), kHeaderHeight});
    m_sidebar->setGeometry({0, kHeaderHeight, kSidebarWidth, std::max(0.0, area.height - kHeaderHeight)});
    m_detail->setGeometry({kSidebarWidth, kHeaderHeight, std::max(0.0, area.width - kSidebarWidth),
                           std::max(0.0, area.height - kHeaderHeight)});
}

} // namespace disk
