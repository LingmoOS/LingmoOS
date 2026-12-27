// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "reminderswindow.h"

#include <algorithm>
#include <fstream>
#include <pwd.h>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "duetext.h"
#include "glyphs.h"
#include "noticeservice.h"
#include "ui/about_dialog.h"
#include "ui/animation.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/clipboard.h"
#include "ui/dialog_window.h"
#include "ui/file_chooser.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/motion.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/scroll_view.h"
#include "ui/sidebar.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/toast.h"
#include "ui/view.h"
#include "ui/window.h"
#include "ui/window_header.h"

namespace Reminders {
namespace {

using namespace Lingmo;
using ui::Color;
using ui::Label;
using ui::Painter;
using ui::RectF;
using ui::ScrollView;
using ui::SizeF;
using I18n::format;
using I18n::tr;
using I18n::trNoop;

constexpr double kHeaderHeight = 46;
constexpr double kSidebarWidth = RemindersWindow::kSidebarDefaultWidth;
constexpr double kMargin = 16;
constexpr double kCardGap = 12;
constexpr double kCardHeight = 92;
constexpr double kCardRadius = 12;
// The narrowest a card can be and still read: below two of these the grid is
// one column, which is also the narrowest the sidebar goes.
constexpr double kCardMinWidth = 148;
constexpr double kListRowHeight = 40;
constexpr double kListRowGap = 2;
constexpr double kRowHeight = 42;
constexpr double kSectionHeader = 34;
constexpr double kPageMargin = 28;
// The splitter's hit area, wider than the line it draws.
constexpr double kSplitterWidth = 11;

// The blue a selected list sits in, as the reference does.
const Color kSelection = Color::rgb(0x2F8BF5);

// Whether this session can show a spring at all. The preview and the tests
// draw one frame and look at it, so a value caught half way would be no
// reference: there the value jumps to where it is going.
bool animates()
{
    auto* app = ui::Application::instance();
    return app && app->platform() == ui::Application::Platform::Wayland;
}

// Moves a value towards `to` on a spring, handing every step to `apply`. With
// nowhere to show the movement the last step is the only one.
void springTo(ui::View* view, std::unique_ptr<ui::Animation>& animation, double from, double to,
              ui::Motion::Spring spring, std::function<void(double)> apply)
{
    if (!view->window() || !animates()) {
        apply(to);
        return;
    }
    if (!animation) {
        animation = std::make_unique<ui::Animation>(view->window());
        animation->setSpring(spring);
    }
    animation->stop();
    animation->onUpdate = [from, to, apply = std::move(apply)](double value) {
        apply(from + (to - from) * value);
    };
    animation->start();
}

Color fromHex(const std::string& hex, Color fallback)
{
    if (hex.size() != 7 || hex.front() != '#')
        return fallback;
    char* end = nullptr;
    const unsigned long value = std::strtoul(hex.c_str() + 1, &end, 16);
    if (end != hex.c_str() + 7)
        return fallback;
    return Color::rgb(uint32_t(value));
}

Color listColor(const List& list) { return fromHex(list.color, kSelection); }

Color mixColour(const Color& from, const Color& to, double t)
{
    const auto channel = [t](uint8_t a, uint8_t b) {
        return uint8_t(std::lround(double(a) + (double(b) - double(a)) * t));
    };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b),
            channel(from.a, to.a)};
}

// The icon the system's theme has for a list. The lists keep the handful of
// names the app started with, so a sidebar row drawn by the toolkit still
// says what each list is about.
const char* themeIconFor(const std::string& glyph)
{
    if (glyph == "heart")
        return "emblem-favorite-symbolic";
    if (glyph == "star")
        return "starred-symbolic";
    if (glyph == "tent")
        return "accessories-character-map-symbolic";
    if (glyph == "pizza")
        return "shopping-cart-symbolic";
    if (glyph == "book")
        return "addressbook-symbolic";
    if (glyph == "sun")
        return "weather-clear-symbolic";
    if (glyph == "bubble")
        return "view-grid-symbolic";
    if (glyph == "people")
        return "system-users-symbolic";
    return "view-list-symbolic";
}

// The people a reminder can be given to: the accounts on this machine.
std::vector<std::string> localPeople()
{
    std::vector<std::string> people;
    setpwent();
    while (const passwd* entry = getpwent()) {
        if (entry->pw_uid < 1000 || entry->pw_uid == 65534)
            continue;
        const std::string shell = entry->pw_shell ? entry->pw_shell : "";
        if (shell.empty() || shell.rfind("/usr/sbin/nologin", 0) == 0
            || shell.rfind("/sbin/nologin", 0) == 0
            || shell.rfind("/usr/bin/false", 0) == 0)
            continue;
        std::string name = entry->pw_name ? entry->pw_name : "";
        if (entry->pw_gecos && *entry->pw_gecos) {
            const std::string gecos = entry->pw_gecos;
            const std::string full = gecos.substr(0, gecos.find(','));
            if (!full.empty())
                name = full;
        }
        if (!name.empty())
            people.push_back(name);
    }
    endpwent();
    std::sort(people.begin(), people.end());
    people.erase(std::unique(people.begin(), people.end()), people.end());
    return people;
}

bool isShared(const List& list)
{
    for (const Section& section : list.sections)
        for (const Item& item : section.items)
            if (!item.assignee.empty())
                return true;
    return false;
}

struct SmartInfo {
    Smart smart;
    const char* label;
    const char* glyph;
    uint32_t color;
};

const SmartInfo kSmartInfo[] = {
    {Smart::Today, trNoop("Today"), "calendar", 0x4A9DF0},
    {Smart::Scheduled, trNoop("Scheduled"), "calendar-grid", 0xEE6D72},
    {Smart::All, trNoop("All"), "tray", 0x5C5C60},
    {Smart::Flagged, trNoop("Flagged"), "flag", 0xF1A45F},
    {Smart::Completed, trNoop("Completed"), "check", 0x8F8F94},
    {Smart::Assigned, trNoop("Assigned"), "person", 0x7BC878},
};

const SmartInfo& smartInfo(Smart smart)
{
    for (const SmartInfo& info : kSmartInfo)
        if (info.smart == smart)
            return info;
    return kSmartInfo[0];
}

std::string lowered(std::string text)
{
    for (char& c : text)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool matches(const std::string& needle, const std::string& title)
{
    return needle.empty() || lowered(title).find(needle) != std::string::npos;
}

// A word in the page that answers a press: Clear, Hide.
class LinkLabel : public Label
{
public:
    using Label::Label;
    std::function<void()> onClicked;
    bool acceptsPointer() const override { return true; }

protected:
    void pointerPress(const ui::PointerEvent&) override
    {
        if (onClicked)
            onClicked();
    }
};

class GlyphButton : public ui::View
{
public:
    explicit GlyphButton(std::string glyph, double size = 16)
        : m_glyph(std::move(glyph))
        , m_size(size)
    {
        setName("glyph-");
        setTracksHover(true);
    }
    std::function<void()> onClicked;
    SizeF sizeHint() const override { return {28, 28}; }
    bool acceptsPointer() const override { return true; }

protected:
    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        const RectF rect = localRect();
        // The plate arrives with the pointer and deepens under a press, both
        // on the state spring instead of blinking between three alphas.
        if (m_hover > 0.002 || m_pressed)
            painter.fillRoundedRect(rect, 7, theme.text.withAlpha(0.07 * m_hover + (m_pressed ? 0.05 : 0)));
        const RectF box {(rect.width - m_size) / 2, (rect.height - m_size) / 2, m_size, m_size};
        glyphs::draw(painter, m_glyph, box, theme.text.withAlpha(0.8), 1.7);
    }
    void pointerPress(const ui::PointerEvent&) override
    {
        m_pressed = true;
        requestPaint();
    }
    void pointerRelease(const ui::PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }
    void hoverChanged() override
    {
        springTo(this, m_hoverAnimation, m_hover, isHovered() ? 1.0 : 0.0, ui::Motion::state(),
                 [this](double value) {
                     m_hover = value;
                     requestPaint();
                 });
    }

private:
    std::string m_glyph;
    double m_size;
    double m_hover = 0;
    bool m_pressed = false;
    std::unique_ptr<ui::Animation> m_hoverAnimation;
};

// One of the six coloured cards above My Lists.
class SmartCard : public ui::View
{
public:
    SmartCard(Smart smart, int count)
        : m_smart(smart)
        , m_color(Color::rgb(smartInfo(smart).color))
    {
        setName("smart-card");
        setTracksHover(true);
        m_count = addChild<Label>(std::to_string(count));
        m_count->setFontSize(19);
        m_count->setWeight(500);
        m_count->setColor(ui::ColorRecipe{Color{255, 255, 255, 255}});
        m_count->setTextAlignment(Label::TextAlignment::Right);
        m_count->setVerticallyCentered(true);
        m_name = addChild<Label>(tr(smartInfo(smart).label));
        m_name->setFontSize(13.5);
        m_name->setWeight(500);
        m_name->setColor(ui::ColorRecipe{Color{255, 255, 255, 232}});
        m_name->setElide(Label::Elide::Right);
        m_name->setVerticallyCentered(true);
    }
    std::function<void()> onClicked;
    bool acceptsPointer() const override { return true; }
    SizeF sizeHint() const override { return {0, kCardHeight}; }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        m_count->setGeometry({rect.width - 64, 11, 48, 26});
        m_name->setGeometry({kMargin, rect.height - 33, std::max(0.0, rect.width - 2 * kMargin), 20});
    }
    void paint(Painter& painter) override
    {
        const RectF rect = localRect();
        // The card lifts towards the pointer, and settles a little deeper
        // under a press: colour on a spring instead of switching as the
        // pointer crosses the edge.
        const Color top = m_color.lighter(1.0 + 0.07 + 0.05 * m_hover + 0.03 * m_press);
        painter.fillRoundedRect(rect, kCardRadius, ui::LinearGradient::vertical(rect, top, m_color));
        glyphs::draw(painter, smartInfo(m_smart).glyph, {kMargin, 12, 21, 21},
                     Color{255, 255, 255, 245}, 1.8);
    }
    void hoverChanged() override
    {
        springTo(this, m_hoverAnimation, m_hover, isHovered() ? 1.0 : 0.0, ui::Motion::state(),
                 [this](double value) {
                     m_hover = value;
                     requestPaint();
                 });
    }
    void pointerPress(const ui::PointerEvent& event) override
    {
        if (event.button != ui::MouseButton::Left)
            return;
        springTo(this, m_pressAnimation, m_press, 1.0, ui::Motion::state(),
                 [this](double value) {
                     m_press = value;
                     requestPaint();
                 });
    }
    void pointerRelease(const ui::PointerEvent& event) override
    {
        springTo(this, m_pressAnimation, m_press, 0.0, ui::Motion::state(),
                 [this](double value) {
                     m_press = value;
                     requestPaint();
                 });
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

private:
    Smart m_smart;
    Color m_color;
    double m_hover = 0;
    double m_press = 0;
    std::unique_ptr<ui::Animation> m_hoverAnimation;
    std::unique_ptr<ui::Animation> m_pressAnimation;
    Label* m_count = nullptr;
    Label* m_name = nullptr;
};

// A list in the sidebar: the toolkit's own sidebar row — its plate, its hover,
// its focus ring, its keyboard — carrying the list's count on the right and
// its name open for renaming.
class ListRow : public ui::SidebarItem
{
public:
    ListRow(const List& list, int count, bool current, bool shared)
        : ui::SidebarItem(list.id, std::string(), themeIconFor(list.icon))
        , m_nameText(list.name)
        , m_selected(current ? 1.0 : 0.0)
    {
        setName("list-row");
        // A tile behind every row would be nine accents down the side; the
        // bare icon is what the system's own sidebars show.
        setIconBackgroundVisible(false);
        setToolTip(list.name);

        const auto& theme = ui::Theme::current();
        m_name = addChild<Label>(list.name);
        m_name->setFontSize(theme.fontSize());
        m_name->setElide(Label::Elide::Right);
        m_name->setVerticallyCentered(true);
        m_count = addChild<Label>(std::to_string(count));
        m_count->setFontSize(theme.fontSize() - 1);
        m_count->setTextAlignment(Label::TextAlignment::Right);
        m_count->setVerticallyCentered(true);
        m_shared = shared;
        applySelection(m_selected);

        m_editor = addChild<ui::TextField>();
        m_editor->setFrameVisible(false);
        m_editor->setFontSize(theme.fontSize());
        m_editor->setTextMargins(0, 0);
        m_editor->setVisible(false);
        m_editor->onAccepted = [this] { commitRename(); };
        m_editor->onEditingFinished = [this] { commitRename(); };

        if (current)
            ui::SidebarItem::setCurrent(true);
    }

    // The toolkit selects instantly; the row's own ink follows on a spring, so
    // the name does not blink white while the plate arrives.
    void setCurrent(bool current)
    {
        const bool changed = isCurrent() != current;
        ui::SidebarItem::setCurrent(current);
        if (!changed) {
            applySelection(m_selected);
            return;
        }
        springTo(this, m_selection, m_selected, current ? 1.0 : 0.0, ui::Motion::state(),
                 [this](double value) { applySelection(value); });
    }

    // Called with the typed name once the editor closes on a change.
    std::function<void(const std::string&)> onRename;
    bool acceptsPointer() const override { return true; }
    SizeF sizeHint() const override { return {0, kListRowHeight}; }

    const std::string& listName() const { return m_nameText; }

    void beginRename()
    {
        if (m_renaming)
            return;
        m_renaming = true;
        m_editor->setText(m_nameText);
        m_name->setVisible(false);
        m_count->setVisible(false);
        m_editor->setVisible(true);
        m_editor->setFocus();
        m_editor->selectAll();
    }

protected:
    void layout() override
    {
        ui::SidebarItem::layout();
        const RectF rect = localRect();
        const double countWidth = 34;
        m_name->setGeometry({40, 0, std::max(0.0, rect.width - 40 - countWidth - 6), rect.height});
        m_count->setGeometry({rect.width - countWidth - 8, 0, countWidth, rect.height});
        m_editor->setGeometry({38, (rect.height - 26) / 2,
                               std::max(0.0, rect.width - 38 - countWidth - 10), 26});
    }
    void paint(Painter& painter) override
    {
        ui::SidebarItem::paint(painter);
        if (m_shared) {
            const auto& theme = ui::Theme::current();
            const Color ink = mixColour(theme.text.withAlpha(0.38), theme.highlightedText.withAlpha(0.8),
                                        m_selected);
            glyphs::draw(painter, "person", {localRect().width - 70, (localRect().height - 12) / 2, 12, 12},
                         ink, 1.3);
        }
    }
    // A double click on the name renames the list in place; a single one
    // selects it, which the row already does.
    void pointerPress(const ui::PointerEvent& event) override
    {
        if (event.button == ui::MouseButton::Left && event.clickCount >= 2) {
            beginRename();
            return;
        }
        ui::SidebarItem::pointerPress(event);
    }

private:
    void applySelection(double value)
    {
        m_selected = value;
        const auto& theme = ui::Theme::current();
        m_name->setColor(ui::ColorRecipe{mixColour(theme.text, theme.highlightedText, value)});
        m_count->setColor(ui::ColorRecipe{mixColour(theme.text.withAlpha(0.42),
                                                   theme.highlightedText.withAlpha(0.85), value)});
        requestPaint();
    }

    void commitRename()
    {
        if (!m_renaming)
            return;
        m_renaming = false;
        const std::string value = m_editor->text();
        m_editor->setVisible(false);
        m_name->setVisible(true);
        m_count->setVisible(true);
        if (value.empty() || value == m_nameText)
            return;
        m_nameText = value;
        m_name->setText(value);
        if (onRename)
            onRename(value);
    }

    std::string m_nameText;
    bool m_shared = false;
    bool m_renaming = false;
    // 0 while another list is current, 1 while this one is.
    double m_selected = 0;
    std::unique_ptr<ui::Animation> m_selection;
    Label* m_name = nullptr;
    Label* m_count = nullptr;
    ui::TextField* m_editor = nullptr;
};

} // namespace

// A reminder: a checkbox, its emoji and its title, and the day it is due on,
// with a mark beside it when it comes back round. A press on the box ticks it
// off; a double click on the title renames it.
class ItemRow : public ui::View
{
public:
    ItemRow(RemindersWindow& owner, std::string listId, int section, int item, const Item& data)
        : m_owner(owner)
        , m_listId(std::move(listId))
        , m_section(section)
        , m_item(item)
        , m_done(data.done)
        , m_startEmpty(data.title.empty())
        , m_repeats(data.repeat != Repeat::Never)
        , m_late(Store::daysBetween(Store::today(), data.due) < 0)
    {
        setName("item-row-" + std::to_string(section) + "-" + std::to_string(item));
        setTracksHover(true);
        m_text = addChild<Label>(labelText(data));
        m_text->setFontSize(14.5);
        m_text->setElide(Label::Elide::Right);
        m_text->setVerticallyCentered(true);
        m_text->setColor(ui::ColorRecipe{data.done ? ui::Theme::current().text.withAlpha(0.35)
                                                   : ui::Theme::current().text});
        m_due = addChild<Label>();
        m_due->setFontSize(12.5);
        m_due->setTextAlignment(Label::TextAlignment::Right);
        m_due->setVerticallyCentered(true);
        m_due->setElide(Label::Elide::Right);
        m_due->setText(m_late ? dueSummary(data.due, Store::today()) : dueText(data.due, Store::today()));
        // What wants attention says so in red, as the date of a reminder that
        // has been waiting should; the rest stay quiet beside the title, and a
        // finished one is not asking for anything any more.
        m_due->setColor(ui::ColorRecipe{m_late && !data.done
                                            ? ui::accent::red
                                            : ui::Theme::current().text.withAlpha(data.done ? 0.28 : 0.42)});
        m_due->setVisible(!data.due.empty());
        m_editor = addChild<ui::TextField>();
        m_editor->setFrameVisible(false);
        m_editor->setFontSize(14.5);
        m_editor->setTextMargins(0, 0);
        m_editor->setVisible(false);
        m_editor->onAccepted = [this] { commit(); };
        m_editor->onEditingFinished = [this] { commit(); };
    }
    bool acceptsPointer() const override { return true; }
    SizeF sizeHint() const override { return {0, kRowHeight}; }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        // The date sits at the right end, and the repeat mark in front of it,
        // so a row reads title, then when, then how often.
        const bool dated = m_due->isVisible();
        const double dueWidth = dated ? std::min(96.0, std::max(0.0, rect.width - 120)) : 0;
        const double dueLeft = rect.width - dueWidth - 8;
        m_due->setGeometry({dueLeft, 0, dueWidth, rect.height});
        m_markX = dueLeft - 18;
        const double textWidth = std::max(0.0, (dated ? dueLeft - (m_repeats ? 22 : 4) : rect.width) - 36);
        m_text->setGeometry({36, 0, textWidth, rect.height});
        m_editor->setGeometry({34, (rect.height - 28) / 2, std::max(0.0, textWidth + 2), 28});
        if (m_startEmpty && !m_editing) {
            m_startEmpty = false;
            begin(true);
        }
    }
    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        const RectF rect = localRect();
        // A quiet plate under the row the pointer is on, arriving on a spring
        // rather than blinking on.
        if (m_hover > 0.002)
            painter.fillRoundedRect(rect, 8, theme.text.withAlpha(0.045 * m_hover));
        const double side = 20;
        const RectF box {4, (rect.height - side) / 2, side, side};
        if (m_done) {
            painter.fillEllipse(box, theme.highlight);
            glyphs::draw(painter, "check", {box.x + 4, box.y + 4, side - 8, side - 8},
                         Color{255, 255, 255, 255}, 2.0);
        } else {
            painter.strokeRoundedRect(box, side / 2, theme.text.withAlpha(isHovered() ? 0.34 : 0.2), 1);
        }
        if (m_repeats) {
            glyphs::draw(painter, "repeat", {m_markX, (rect.height - 13) / 2, 13, 13},
                         m_late && !m_done ? ui::accent::red.withAlpha(0.75)
                                           : theme.text.withAlpha(m_done ? 0.22 : 0.34),
                         1.5);
        }
    }
    void hoverChanged() override
    {
        springTo(this, m_hoverAnimation, m_hover, isHovered() ? 1.0 : 0.0, ui::Motion::state(),
                 [this](double value) {
                     m_hover = value;
                     requestPaint();
                 });
    }
    void pointerPress(const ui::PointerEvent& event) override
    {
        if (event.button == ui::MouseButton::Right)
            return;
        const RectF box {2, (localRect().height - 28) / 2, 24, 28};
        if (box.contains(event.position)) {
            m_owner.toggleItem(m_listId, m_section, m_item);
            return;
        }
        if (event.clickCount >= 2)
            begin(false);
    }
    void pointerRelease(const ui::PointerEvent& event) override
    {
        if (event.button == ui::MouseButton::Right && localRect().contains(event.position)
            && onContextMenu)
            onContextMenu(event.position);
    }

public:
    // The page places the menu; the row only reports where it was pressed.
    std::function<void(ui::PointF)> onContextMenu;

private:
    static std::string labelText(const Item& item)
    {
        return item.emoji.empty() ? item.title : item.emoji + "   " + item.title;
    }
    void begin(bool fresh)
    {
        const Item* data = m_owner.itemAt(m_listId, m_section, m_item);
        m_before = data ? data->title : std::string();
        if (!fresh)
            m_editor->setText(m_before);
        m_text->setVisible(false);
        m_editor->setVisible(true);
        m_editor->setFocus();
        m_editor->selectAll();
        m_editing = true;
    }
    void commit()
    {
        if (!m_editing)
            return;
        m_editing = false;
        const std::string value = m_editor->text();
        m_editor->setVisible(false);
        m_text->setVisible(true);
        if (value.empty() && m_before.empty()) {
            m_owner.removeItem(m_listId, m_section, m_item);
            return;
        }
        if (value != m_before)
            m_owner.renameItem(m_listId, m_section, m_item, value);
    }

    RemindersWindow& m_owner;
    std::string m_listId;
    int m_section;
    int m_item;
    bool m_done;
    bool m_startEmpty;
    bool m_repeats;
    bool m_late;
    double m_markX = 0;
    // 0 with the pointer elsewhere, 1 on the row.
    double m_hover = 0;
    std::unique_ptr<ui::Animation> m_hoverAnimation;
    bool m_editing = false;
    std::string m_before;
    Label* m_text = nullptr;
    Label* m_due = nullptr;
    ui::TextField* m_editor = nullptr;
};

// A section of the page: a bold name, a chevron, a hairline, its rows, and the
// empty circle that adds another.
class SectionBlock : public ui::View
{
public:
    struct RowRef {
        int section = 0;
        int item = 0;
    };

    SectionBlock(RemindersWindow& owner, std::string listId, std::string title,
                 std::vector<RowRef> rows, bool collapsed, bool showHeader = true)
        : m_owner(owner)
        , m_listId(std::move(listId))
        , m_sectionName(std::move(title))
        , m_rows(std::move(rows))
        , m_collapsed(collapsed)
        , m_showHeader(showHeader)
        , m_expand(collapsed ? 0.0 : 1.0)
    {
        setName("section");
        // While the body grows and shrinks its rows are clipped to what is
        // left of it, which also keeps them out of the pointer's way.
        setClipsChildren(true);
        m_title = addChild<Label>(m_sectionName);
        m_title->setFontSize(18);
        m_title->setWeight(600);
        m_title->setElide(Label::Elide::Right);
        m_title->setVerticallyCentered(true);
        m_title->setColor(ui::ColorRecipe{ui::Theme::current().text});
        m_editor = addChild<ui::TextField>();
        m_editor->setFrameVisible(false);
        m_editor->setFontSize(18);
        m_editor->setTextMargins(0, 0);
        m_editor->setVisible(false);
        m_editor->onAccepted = [this] { commitRename(); };
        m_editor->onEditingFinished = [this] { commitRename(); };
        for (const RowRef& row : m_rows) {
            const Item* data = m_owner.itemAt(m_listId, row.section, row.item);
            if (!data)
                continue;
            auto* view = addChild<ItemRow>(m_owner, m_listId, row.section, row.item, *data);
            view->onContextMenu = [this, view, section = row.section, item = row.item](ui::PointF at) {
                if (onRowMenu)
                    onRowMenu(section, item, view, at);
            };
            m_items.push_back(view);
        }
    }

    bool acceptsPointer() const override { return true; }
    std::function<void(bool)> onCollapsed;
    // A reminder asked for its menu, from the row it was pressed on.
    std::function<void(int section, int item, ui::View* anchor, ui::PointF)> onRowMenu;
    // The section was renamed in place.
    std::function<void(const std::string& from, const std::string& to)> onRename;
    // Pressed with the right button on its title.
    std::function<void(ui::PointF)> onContextMenu;
    // Puts the title into its editor, from the menu.
    const std::string& sectionName() const { return m_sectionName; }

    void beginRename()
    {
        m_editor->setText(m_sectionName);
        m_title->setVisible(false);
        m_editor->setVisible(true);
        m_editor->setFocus();
        m_editor->selectAll();
        m_renaming = true;
    }
    double heightForWidth(double) const override
    {
        const double open = contentTop() + double(m_rows.size()) * kRowHeight + kRowHeight + 14;
        const double closed = m_showHeader ? kSectionHeader + 12 : 12;
        return closed + (open - closed) * m_expand;
    }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        m_title->setGeometry({0, 0, std::max(0.0, rect.width - 30), kSectionHeader});
        m_title->setVisible(m_showHeader);
        m_editor->setGeometry({0, (kSectionHeader - 30) / 2, std::max(0.0, rect.width - 30), 30});
        double y = contentTop();
        for (ItemRow* item : m_items) {
            item->setGeometry({0, y, rect.width, kRowHeight});
            y += kRowHeight;
        }
    }
    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        const RectF rect = localRect();
        if (m_showHeader) {
            painter.drawHorizontalLine(0, kSectionHeader + 4, rect.width, theme.text.withAlpha(0.09), 1);
            const double side = 16;
            const RectF chevron {rect.width - side - 2, 8, side, side};
            // The chevron turns as the body folds away, on the same spring.
            const double turn = 180 * (1 - m_expand);
            painter.save();
            if (turn > 0.01)
                painter.rotate(turn, {chevron.x + side / 2, chevron.y + side / 2});
            glyphs::draw(painter, "chevron-down", chevron, theme.text.withAlpha(0.42), 1.8);
            painter.restore();
        }
        if (m_expand < 0.01)
            return;
        // The empty circle under the last row: add another reminder here.
        const double addTop = contentTop() + double(m_rows.size()) * kRowHeight;
        const RectF box {4, addTop + (kRowHeight - 20) / 2, 20, 20};
        const Color ink = theme.text.withAlpha(isHovered() ? 0.34 : 0.16);
        painter.strokeRoundedRect(box, 10, ink, 1);
    }
    void hoverChanged() override { requestPaint(); }
    void pointerRelease(const ui::PointerEvent& event) override
    {
        if (m_showHeader && event.position.y <= kSectionHeader
            && event.button == ui::MouseButton::Right) {
            if (onContextMenu)
                onContextMenu(event.position);
            return;
        }
        if (m_showHeader && event.position.y <= kSectionHeader) {
            if (event.clickCount >= 2) {
                beginRename();
                return;
            }
            setCollapsed(!m_collapsed);
            return;
        }
        const double addTop = contentTop() + double(m_rows.size()) * kRowHeight;
        if (event.position.y >= addTop)
            m_owner.addItem(m_listId, m_sectionName);
    }

public:
    const std::string& listId() const { return m_listId; }

private:
    double contentTop() const { return m_showHeader ? kSectionHeader + 12 : 8; }

    // Folds the body away or unfolds it: the block's height and the chevron
    // both follow one spring, so the page below slides up as it closes.
    void setCollapsed(bool collapsed)
    {
        if (m_collapsed == collapsed)
            return;
        m_collapsed = collapsed;
        springTo(this, m_expandAnimation, m_expand, collapsed ? 0.0 : 1.0, ui::Motion::sheet(),
                 [this](double value) {
                     m_expand = value;
                     if (ui::View* host = parent())
                         host->requestLayout();
                     requestPaint();
                 });
        if (onCollapsed)
            onCollapsed(m_collapsed);
    }
    void commitRename()
    {
        if (!m_renaming)
            return;
        m_renaming = false;
        const std::string value = m_editor->text();
        m_editor->setVisible(false);
        m_title->setVisible(true);
        if (value.empty() || value == m_sectionName)
            return;
        const std::string before = m_sectionName;
        m_sectionName = value;
        if (onRename)
            onRename(before, value);
    }

    RemindersWindow& m_owner;
    std::string m_listId;
    std::string m_sectionName;
    std::vector<RowRef> m_rows;
    std::vector<ItemRow*> m_items;
    bool m_collapsed;
    bool m_showHeader;
    // 1 with the body open, 0 folded away, and the way between on a spring.
    double m_expand = 1;
    std::unique_ptr<ui::Animation> m_expandAnimation;
    bool m_renaming = false;
    Label* m_title = nullptr;
    ui::TextField* m_editor = nullptr;
};

class SidebarView : public ui::View
{
public:
    explicit SidebarView(RemindersWindow& owner)
        : m_owner(owner)
    {
        setName("reminders-sidebar");
    }

    void refresh()
    {
        // A row can ask for this refresh from inside its own press handler, so
        // the rows are detached now and freed on the next one: destroying the
        // row that is still dispatching would pull it out from under the event.
        m_retired.clear();
        while (!children().empty())
            m_retired.push_back(takeChild(children().front().get()));
        m_cards.clear();
        m_rows.clear();
        m_listsTitle = nullptr;
        m_addButton = nullptr;

        const SmartCounts counts = m_owner.store().counts();
        auto* grid = addChild<ui::View>();
        grid->setName("smart-grid");
        for (const SmartInfo& info : kSmartInfo) {
            auto* card = grid->addChild<SmartCard>(info.smart, counts.of(info.smart));
            card->onClicked = [this, smart = info.smart] { m_owner.selectSmart(smart); };
            m_cards.push_back(card);
        }

        m_listsTitle = addChild<Label>(tr("My Lists"));
        m_listsTitle->setFontSize(12.5);
        m_listsTitle->setWeight(500);
        m_listsTitle->setVerticallyCentered(true);
        m_listsTitle->setColor(ui::ColorRecipe{ui::Theme::current().text.withAlpha(0.4)});
        m_addButton = addChild<GlyphButton>("plus", 13);
        m_addButton->setName("new-list");
        m_addButton->setToolTip(tr("New List"));
        m_addButton->onClicked = [this] { m_owner.createList(); };

        for (const List& list : m_owner.store().lists()) {
            const bool current = m_owner.mode() == RemindersWindow::Mode::List && m_owner.listId() == list.id;
            auto* row = addChild<ListRow>(list, m_owner.store().open(list), current, isShared(list));
            row->onActivated = [this, id = list.id] { m_owner.selectList(id); };
            row->onRename = [this, id = list.id](const std::string& name) { m_owner.renameList(id, name); };
            row->onContextMenu = [this, row](ui::PointF at) { showListMenu(row, at); };
            m_rows.push_back(row);
        }
        requestLayout();
    }

    // Puts the list's row into its editor, for a name that was just created.
    void beginRename(const std::string& id)
    {
        for (ListRow* row : m_rows) {
            if (row->id() == id) {
                row->beginRename();
                return;
            }
        }
    }

    // Moves the highlight without rebuilding the rows: a row that is destroyed
    // and made again cannot show the plate arriving, and selection is the one
    // change the sidebar sees most often.
    void syncSelection()
    {
        for (ListRow* row : m_rows) {
            row->setCurrent(m_owner.mode() == RemindersWindow::Mode::List
                            && m_owner.listId() == row->id());
        }
    }

    double heightForWidth(double width) const override { return contentHeight(width); }
    SizeF sizeHint() const override { return {kSidebarWidth, contentHeight(kSidebarWidth)}; }

    // How many cards stand side by side at this width. One column is where the
    // sidebar stops: a card narrower than the narrowest would not read.
    static int columnsFor(double width)
    {
        const double room = width - 2 * kMargin;
        return (room - kCardGap) / 2 >= kCardMinWidth ? 2 : 1;
    }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        const int columns = columnsFor(rect.width);
        const int rows = m_cards.empty() ? 0 : (int(m_cards.size()) + columns - 1) / columns;
        const double cardWidth = columns == 1
            ? std::max(0.0, rect.width - 2 * kMargin)
            : std::max(0.0, (rect.width - 2 * kMargin - kCardGap) / 2);
        double y = 10;
        if (!m_cards.empty()) {
            ui::View* grid = m_cards.front()->parent();
            const double gridHeight = rows * kCardHeight + (rows - 1) * kCardGap;
            grid->setGeometry({kMargin, y, std::max(0.0, rect.width - 2 * kMargin), gridHeight});
            for (size_t i = 0; i < m_cards.size(); ++i) {
                const int column = int(i % size_t(columns));
                const int row = int(i / size_t(columns));
                m_cards[i]->setGeometry({column * (cardWidth + kCardGap), row * (kCardHeight + kCardGap),
                                         cardWidth, kCardHeight});
            }
            y += gridHeight;
        }
        y += 18;
        if (m_listsTitle) {
            m_listsTitle->setGeometry({kMargin + 6, y, std::max(0.0, rect.width - 2 * kMargin - 40), 18});
            if (m_addButton)
                m_addButton->setGeometry({rect.width - kMargin - 20, y - 3, 24, 24});
            y += 25;
        }
        for (ListRow* row : m_rows) {
            row->setGeometry({kMargin - 4, y, std::max(0.0, rect.width - 2 * kMargin + 8), kListRowHeight});
            y += kListRowHeight + kListRowGap;
        }
    }

private:
    void showListMenu(ListRow* row, ui::PointF at)
    {
        m_menu = std::make_unique<ui::Menu>();
        const std::string id = row->id();
        const std::string name = row->listName();
        m_menu->addItem(tr("Rename List"), [this, id] { beginRename(id); });
        m_menu->addItem(tr("New Section"), [this, id] { m_owner.addSection(id); });
        m_menu->addItem(tr("Move Up"), [this, id] { m_owner.moveList(id, -1); });
        m_menu->addItem(tr("Move Down"), [this, id] { m_owner.moveList(id, 1); });
        m_menu->addSeparator();
        m_menu->addItem(tr("Delete List"), [this, id, name] { confirmDelete(id, name); });
        m_menu->popupFor(row, 0, RectF{at.x, at.y, 0, 0});
    }

    void confirmDelete(const std::string& id, const std::string& name)
    {
        m_confirm = std::make_unique<ui::ConfirmDialog>(
            &m_owner.window(), tr("Delete List"),
            format(tr("“{name}” and its reminders will be deleted."),
                   {{"name", name}}));
        m_confirm->setConfirmText(tr("Delete"));
        m_confirm->setDestructive(true);
        m_confirm->onAccepted = [this, id] { m_owner.deleteList(id); };
        m_confirm->show();
    }

    double contentHeight(double width) const
    {
        const int columns = columnsFor(width > 0 ? width : kSidebarWidth);
        const int rows = m_cards.empty() ? 0 : (int(m_cards.size()) + columns - 1) / columns;
        double height = 10 + rows * kCardHeight + std::max(0, rows - 1) * kCardGap;
        height += 18 + 25;
        height += double(m_rows.size()) * (kListRowHeight + kListRowGap);
        return height + 20;
    }

    RemindersWindow& m_owner;
    std::vector<SmartCard*> m_cards;
    std::vector<ListRow*> m_rows;
    Label* m_listsTitle = nullptr;
    GlyphButton* m_addButton = nullptr;
    std::unique_ptr<ui::Menu> m_menu;
    std::unique_ptr<ui::ConfirmDialog> m_confirm;
    std::vector<std::unique_ptr<ui::View>> m_retired;
};

// What a page with nothing on it says.
class EmptyState : public ui::View
{
public:
    explicit EmptyState(std::string message)
    {
        setName("empty-state");
        m_title = addChild<Label>(std::move(message));
        m_title->setFontSize(15);
        m_title->setWeight(500);
        m_title->setTextAlignment(Label::TextAlignment::Center);
        m_title->setVerticallyCentered(true);
        m_hint = addChild<Label>(tr("Click here, or press + to add one"));
        m_hint->setFontSize(12.5);
        m_hint->setTextAlignment(Label::TextAlignment::Center);
        m_hint->setVerticallyCentered(true);
        m_hint->setColor(ui::ColorRecipe{ui::Theme::current().text.withAlpha(0.42)});
        setTracksHover(true);
        setCursorShape(ui::CursorShape::Pointer);
    }

    // A press anywhere on the page's empty state asks for the first reminder.
    std::function<void()> onAdd;
    bool acceptsPointer() const override { return true; }
    double heightForWidth(double) const override { return 190; }
    SizeF sizeHint() const override { return {0, 190}; }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        m_title->setGeometry({0, 84, rect.width, 24});
        m_hint->setGeometry({0, 110, rect.width, 20});
    }
    void pointerRelease(const ui::PointerEvent& event) override
    {
        if (localRect().contains(event.position) && onAdd)
            onAdd();
    }
    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        const RectF rect = localRect();
        const double side = 54;
        const RectF disc {(rect.width - side) / 2, 22, side, side};
        painter.fillEllipse(disc, theme.text.withAlpha(0.045 + 0.03 * m_hover));
        glyphs::draw(painter, "check", {disc.x + 17, disc.y + 17, side - 34, side - 34},
                     theme.text.withAlpha(0.22), 2.0);
    }
    void hoverChanged() override
    {
        springTo(this, m_hoverAnimation, m_hover, isHovered() ? 1.0 : 0.0, ui::Motion::state(),
                 [this](double value) {
                     m_hover = value;
                     requestPaint();
                 });
    }

private:
    Label* m_title = nullptr;
    Label* m_hint = nullptr;
    double m_hover = 0;
    std::unique_ptr<ui::Animation> m_hoverAnimation;
};

class DetailView : public ui::View
{
public:
    explicit DetailView(RemindersWindow& owner)
        : m_owner(owner)
    {
        setName("reminders-detail");
        m_title = addChild<Label>();
        m_title->setFontSize(33);
        m_title->setWeight(700);
        m_title->setElide(Label::Elide::Right);
        m_title->setVerticallyCentered(true);
        m_count = addChild<Label>();
        m_count->setFontSize(29);
        m_count->setWeight(600);
        m_count->setTextAlignment(Label::TextAlignment::Right);
        m_count->setVerticallyCentered(true);
        m_completed = addChild<LinkLabel>();
        m_completed->setFontSize(13);
        m_completed->setVerticallyCentered(true);
        m_completed->setColor(ui::ColorRecipe{ui::Theme::current().text.withAlpha(0.4)});
        m_clear = addChild<LinkLabel>(tr("Clear"));
        m_clear->setFontSize(13);
        m_clear->setVerticallyCentered(true);
        m_clear->onClicked = [this] {
            m_owner.clearCompleted();
            m_owner.scheduleRefresh();
        };
        m_hide = addChild<LinkLabel>();
        m_hide->setFontSize(13);
        m_hide->setVerticallyCentered(true);
        m_hide->setTextAlignment(Label::TextAlignment::Right);
        m_hide->onClicked = [this] {
            m_owner.toggleHideCompleted();
            m_owner.scheduleRefresh();
        };
    }

    void refresh()
    {
        // Another list, another smart view, or entering and leaving a search is
        // a new page: it fades and lifts into place instead of being cut in.
        std::string page = m_owner.mode() == RemindersWindow::Mode::List
            ? "list:" + m_owner.listId()
            : "smart:" + std::to_string(int(m_owner.smart()));
        if (!m_owner.search().empty())
            page += ":search";
        // Reordering or hiding the finished rows changes the page's shape, so
        // it takes the same arrival as another list does.
        page += ":sort" + std::to_string(int(m_owner.sort()));
        if (m_owner.hideCompleted())
            page += ":hidden";
        const bool pageChanged = page != m_pageKey;
        m_pageKey = page;

        std::vector<ui::View*> keep {m_title, m_count, m_completed, m_clear, m_hide};
        std::vector<ui::View*> drop;
        for (const auto& child : children())
            if (std::find(keep.begin(), keep.end(), child.get()) == keep.end())
                drop.push_back(child.get());
        // Rows ask for this refresh from their own handlers: detach now, free
        // on the next one, so no view is destroyed while it is dispatching.
        m_retired.clear();
        for (ui::View* view : drop)
            m_retired.push_back(takeChild(view));
        m_sections.clear();
        m_empty = nullptr;

        const Color accent = m_owner.accent();
        m_title->setText(m_owner.heading());
        m_title->setColor(ui::ColorRecipe{accent});
        m_count->setText(std::to_string(headingCount()));
        m_count->setColor(ui::ColorRecipe{accent});
        m_clear->setColor(ui::ColorRecipe{accent});
        m_hide->setColor(ui::ColorRecipe{accent});
        const bool searching = !m_owner.search().empty();
        m_completed->setVisible(!searching);
        // Nothing to clear is not an offer: the link stays away until a
        // finished reminder is there to go.
        m_clear->setVisible(!searching && completedCount() > 0);
        m_hide->setVisible(!searching);
        m_hide->setText(m_owner.hideCompleted() ? tr("Show") : tr("Hide"));
        m_completed->setText(format(tr("{n} completed"), {{"n", std::to_string(completedCount())}}));

        for (auto& entry : buildSections()) {
            SectionBlock* block = entry.second.release();
            block->onRowMenu = [this, block](int section, int item, ui::View* anchor, ui::PointF at) {
                showItemMenu(block->listId(), section, item, anchor, at);
            };
            block->onRename = [this, block](const std::string& from, const std::string& to) {
                m_owner.renameSection(block->listId(), from, to);
            };
            block->onContextMenu = [this, block](ui::PointF at) { showSectionMenu(block, at); };
            addChild(std::unique_ptr<ui::View>(block));
            m_sections.push_back(block);
        }
        if (m_sections.empty()) {
            const bool searching = !m_owner.search().empty();
            m_empty = addChild<EmptyState>(searching ? tr("No matching reminders") : tr("No Reminders"));
            m_empty->onAdd = [this] { m_owner.addItemToCurrent(); };
        }
        requestLayout();
        if (ui::View* host = parent())
            host->requestLayout();
        if (pageChanged && animates()) {
            setOpacity(0);
            m_offset = 10;
            springTo(this, m_pageFade, 0, 1, ui::Motion::fade(),
                     [this](double value) { setOpacity(value); });
            springTo(this, m_pageSlide, 10, 0, ui::Motion::state(),
                     [this](double value) {
                         m_offset = value;
                         requestLayout();
                     });
        }
    }

    double heightForWidth(double width) const override
    {
        double height = 118;
        if (m_sections.empty())
            height += 190;
        for (const SectionBlock* section : m_sections)
            height += section->heightForWidth(std::max(0.0, width - 2 * kPageMargin));
        return height + 40;
    }
    SizeF sizeHint() const override { return {640, heightForWidth(640)}; }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        const double width = std::max(0.0, rect.width - 2 * kPageMargin);
        double y = 26;
        m_title->setGeometry({kPageMargin, y, std::max(0.0, width - 96), 44});
        m_count->setGeometry({kPageMargin + width - 96, y, 96, 44});
        y += 44;
        m_completed->setGeometry({kPageMargin, y, std::max(0.0, width - 140), 22});
        m_clear->setGeometry({kPageMargin + width - 118, y, 56, 22});
        m_hide->setGeometry({kPageMargin + width - 60, y, 60, 22});
        y = 118 + m_offset;
        if (m_empty)
            m_empty->setGeometry({kPageMargin, y, width, 190});
        for (SectionBlock* section : m_sections) {
            const double height = section->heightForWidth(width);
            section->setGeometry({kPageMargin, y, width, height});
            y += height;
        }
    }

    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        const RectF rect = localRect();
        painter.drawHorizontalLine(kPageMargin, 100, std::max(0.0, rect.width - 2 * kPageMargin),
                                   theme.text.withAlpha(0.09), 1);
    }

private:
    using BlockEntry = std::pair<std::string, std::unique_ptr<SectionBlock>>;

    // The menu a reminder opens: flag it, date it, move it to another list, or
    // throw it away.
    void showItemMenu(const std::string& listId, int section, int item, ui::View* anchor,
                      ui::PointF at)
    {
        const Item* data = m_owner.itemAt(listId, section, item);
        if (!data)
            return;
        m_menu = std::make_unique<ui::Menu>();
        ui::Menu& menu = *m_menu;
        const bool flagged = data->flagged;
        const bool done = data->done;
        menu.addItem(flagged ? tr("Remove Flag") : tr("Flag"), [this, listId, section, item] {
            m_owner.toggleFlag(listId, section, item);
        });
        menu.addSeparator();
        menu.addItem(tr("Due Today"), [this, listId, section, item] {
            m_owner.setDue(listId, section, item, Store::isoDay(0));
        });
        menu.addItem(tr("Due Tomorrow"), [this, listId, section, item] {
            m_owner.setDue(listId, section, item, Store::isoDay(1));
        });
        menu.addItem(tr("Due in a Week"), [this, listId, section, item] {
            m_owner.setDue(listId, section, item, Store::isoDay(7));
        });
        menu.addItem(tr("Custom Date…"), [this, listId, section, item] {
            m_owner.showDueDateDialog(listId, section, item);
        });
        menu.addItem(tr("No Due Date"), [this, listId, section, item] {
            m_owner.setDue(listId, section, item, std::string());
        });
        // When it is due and how it comes back are one question, so the rule
        // sits right under the dates.
        ui::Menu* repeat = menu.addSubmenu(tr("Repeat"));
        const Repeat rule = data->repeat;
        const Repeat kRules[] = {Repeat::Never, Repeat::Daily, Repeat::Weekdays,
                                 Repeat::Weekly, Repeat::Monthly, Repeat::Yearly};
        for (Repeat candidate : kRules) {
            const size_t row = repeat->addItem(repeatText(candidate), [this, listId, section, item, candidate] {
                m_owner.setRepeat(listId, section, item, candidate);
            });
            repeat->setItemChecked(row, rule == candidate);
        }
        menu.addSeparator();
        ui::Menu* assign = menu.addSubmenu(tr("Assign to"));
        for (const std::string& person : localPeople())
            assign->addItem(person, [this, listId, section, item, person] {
                m_owner.assignItem(listId, section, item, person);
            });
        if (!data->assignee.empty()) {
            assign->addSeparator();
            assign->addItem(tr("Nobody"), [this, listId, section, item] {
                m_owner.assignItem(listId, section, item, std::string());
            });
        }
        std::vector<const List*> others;
        for (const List& candidate : m_owner.store().lists())
            if (candidate.id != listId)
                others.push_back(&candidate);
        if (!others.empty()) {
            menu.addSeparator();
            ui::Menu* move = menu.addSubmenu(tr("Move to"));
            for (const List* target : others)
                move->addItem(target->name, [this, listId, section, item, id = target->id] {
                    m_owner.moveItem(listId, section, item, id);
                });
        }
        menu.addSeparator();
        menu.addItem(tr("Delete Reminder"), [this, listId, section, item] {
            m_owner.removeItem(listId, section, item);
        });
        menu.popupFor(anchor, 0, RectF{at.x, at.y, 0, 0});
    }

    // The menu a section title opens.
    void showSectionMenu(SectionBlock* block, ui::PointF at)
    {
        m_menu = std::make_unique<ui::Menu>();
        const std::string listId = block->listId();
        const std::string name = block->sectionName();
        m_menu->addItem(tr("Rename Section"), [block] { block->beginRename(); });
        m_menu->addSeparator();
        m_menu->addItem(tr("Delete Section"), [this, listId, name] { confirmDeleteSection(listId, name); });
        m_menu->popupFor(block, 0, RectF{at.x, at.y, 0, 0});
    }

    void confirmDeleteSection(const std::string& listId, const std::string& name)
    {
        m_confirm = std::make_unique<ui::ConfirmDialog>(
            &m_owner.window(), tr("Delete Section"),
            format(tr("\u201c{name}\u201d and its reminders will be deleted."),
                   {{"name", name}}));
        m_confirm->setConfirmText(tr("Delete"));
        m_confirm->setDestructive(true);
        m_confirm->onAccepted = [this, listId, name] { m_owner.deleteSection(listId, name); };
        m_confirm->show();
    }

    // The page order the toolbar asks for; the store keeps its own order.
    void sortRows(const List& list, std::vector<SectionBlock::RowRef>& rows) const
    {
        const RemindersWindow::Sort sort = m_owner.sort();
        if (sort == RemindersWindow::Sort::Manual)
            return;
        std::stable_sort(rows.begin(), rows.end(), [&](const SectionBlock::RowRef& a,
                                                       const SectionBlock::RowRef& b) {
            const Item& left = list.sections[size_t(a.section)].items[size_t(a.item)];
            const Item& right = list.sections[size_t(b.section)].items[size_t(b.item)];
            if (sort == RemindersWindow::Sort::Title)
                return lowered(left.title) < lowered(right.title);
            // Soonest first, the reminders with no date last.
            if (left.due.empty() != right.due.empty())
                return !left.due.empty();
            return left.due < right.due;
        });
    }

    int headingCount() const
    {
        if (!m_owner.search().empty()) {
            int found = 0;
            const std::string needle = lowered(m_owner.search());
            for (const List& list : m_owner.store().lists())
                for (const Section& section : list.sections)
                    for (const Item& item : section.items)
                        if (!(m_owner.hideCompleted() && item.done) && matches(needle, item.title))
                            ++found;
            return found;
        }
        if (m_owner.mode() == RemindersWindow::Mode::Smart)
            return m_owner.store().counts().of(m_owner.smart());
        const List* list = m_owner.store().list(m_owner.listId());
        return list ? m_owner.store().open(*list) : 0;
    }
    int completedCount() const
    {
        if (m_owner.mode() == RemindersWindow::Mode::Smart)
            return m_owner.smart() == Smart::Completed
                ? m_owner.store().counts().completed
                : 0;
        const List* list = m_owner.store().list(m_owner.listId());
        return list ? m_owner.store().completed(*list) : 0;
    }

    std::vector<BlockEntry> buildSections()
    {
        const std::string needle = lowered(m_owner.search());
        const bool hideDone = m_owner.hideCompleted();
        std::vector<BlockEntry> blocks;

        // A search looks through every list, not only the page that happens to
        // be open: a reminder is found where it is, whatever the sidebar shows.
        if (!needle.empty()) {
            for (const List& list : m_owner.store().lists()) {
                std::vector<SectionBlock::RowRef> rows;
                for (size_t s = 0; s < list.sections.size(); ++s) {
                    const Section& section = list.sections[s];
                    for (size_t i = 0; i < section.items.size(); ++i) {
                        const Item& item = section.items[i];
                        if (hideDone && item.done)
                            continue;
                        if (!matches(needle, item.title))
                            continue;
                        rows.push_back({int(s), int(i)});
                    }
                }
                if (rows.empty())
                    continue;
                sortRows(list, rows);
                blocks.push_back({list.id + "/search", std::make_unique<SectionBlock>(
                    m_owner, list.id, list.name, std::move(rows), false)});
            }
            return blocks;
        }

        if (m_owner.mode() == RemindersWindow::Mode::List) {
            const List* list = m_owner.store().list(m_owner.listId());
            if (!list)
                return blocks;
            for (size_t s = 0; s < list->sections.size(); ++s) {
                const Section& section = list->sections[s];
                std::vector<SectionBlock::RowRef> rows;
                for (size_t i = 0; i < section.items.size(); ++i) {
                    const Item& item = section.items[i];
                    if (hideDone && item.done)
                        continue;
                    if (!matches(needle, item.title))
                        continue;
                    rows.push_back({int(s), int(i)});
                }
                // A section emptied by the search or by hiding what is done
                // drops out; one that is simply empty stays, so its circle is
                // there to add into.
                if (rows.empty() && !section.items.empty())
                    continue;
                sortRows(*list, rows);
                const std::string key = list->id + "/" + std::to_string(s);
                // One section named after the list is the list, not a part of
                // it: drawing its name again under the page title says nothing.
                const bool showHeader = !(list->sections.size() == 1 && section.name == list->name);
                blocks.push_back({key, std::make_unique<SectionBlock>(
                                            m_owner, list->id, section.name, std::move(rows),
                                            m_collapsed[key], showHeader)});
            }
            return blocks;
        }

        // A smart card: one block per list the matches come from, named after
        // it when it holds a single section, so the page still reads in parts.
        std::map<std::string, std::vector<SectionBlock::RowRef>> grouped;
        std::map<std::string, std::string> titles;
        std::map<std::string, const List*> owners;
        for (const Store::Entry& entry : m_owner.store().entries(m_owner.smart())) {
            if (hideDone && entry.item->done)
                continue;
            if (!matches(needle, entry.item->title))
                continue;
            const Section* base = entry.section;
            const List* list = entry.list;
            const size_t sectionIndex = size_t(base - list->sections.data());
            const size_t itemIndex = size_t(entry.item - base->items.data());
            const std::string key = list->id + "/" + std::to_string(sectionIndex);
            grouped[key].push_back({int(sectionIndex), int(itemIndex)});
            owners[key] = list;
            titles[key] = list->sections.size() > 1 ? list->name + " · " + base->name : list->name;
        }
        for (auto& [key, rows] : grouped) {
            const List* list = owners[key];
            sortRows(*list, rows);
            blocks.push_back({key, std::make_unique<SectionBlock>(
                                        m_owner, list->id, titles[key], std::move(rows),
                                        m_collapsed[key])});
        }
        return blocks;
    }

    RemindersWindow& m_owner;
    Label* m_title = nullptr;
    Label* m_count = nullptr;
    Label* m_completed = nullptr;
    LinkLabel* m_clear = nullptr;
    LinkLabel* m_hide = nullptr;
    std::vector<SectionBlock*> m_sections;
    EmptyState* m_empty = nullptr;
    std::map<std::string, bool> m_collapsed;
    std::unique_ptr<ui::Menu> m_menu;
    std::unique_ptr<ui::ConfirmDialog> m_confirm;
    std::vector<std::unique_ptr<ui::View>> m_retired;
    // The page on show, and the lift and fade it arrives with.
    std::string m_pageKey;
    double m_offset = 0;
    std::unique_ptr<ui::Animation> m_pageFade;
    std::unique_ptr<ui::Animation> m_pageSlide;
};

// A date typed rather than picked from the four a reminder's menu offers.
class DueDatePage : public ui::View
{
public:
    explicit DueDatePage(std::string initial)
    {
        setName("due-date-page");
        m_hint = addChild<Label>(tr("Due date"));
        m_hint->setFontSize(12);
        m_hint->setColor(ui::ColorRecipe{ui::Theme::current().text.withAlpha(0.6)});
        m_field = addChild<ui::TextField>(std::move(initial));
        m_field->setPlaceholder(tr("YYYY-MM-DD"));
        m_field->setFontSize(13);
        m_field->onAccepted = [this] { save(); };
        m_error = addChild<Label>();
        m_error->setFontSize(12);
        m_error->setColor(ui::ColorRecipe{ui::Theme::current().highlight});
        m_cancel = addChild<ui::DialogButton>(tr("Cancel"));
        m_cancel->onClicked = [this] {
            if (onCancel)
                onCancel();
        };
        m_save = addChild<ui::DialogButton>(tr("Save"), true);
        m_save->onClicked = [this] { save(); };
    }

    std::function<void(const std::string&)> onAccepted;
    std::function<void()> onCancel;

    SizeF sizeHint() const override { return {0, 160}; }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        const double width = std::max(0.0, rect.width - 40);
        m_hint->setGeometry({20, 14, width, 18});
        m_field->setGeometry({20, 36, width, 36});
        m_error->setGeometry({20, 76, width, 18});
        m_cancel->setGeometry({rect.width - 20 - 96 - 10 - 96, rect.height - 48, 96, 34});
        m_save->setGeometry({rect.width - 20 - 96, rect.height - 48, 96, 34});
    }

private:
    void save()
    {
        const std::string text = m_field->text();
        // Empty takes the reminder off the schedule, as "No Due Date" does.
        if (!text.empty() && !Store::isDate(text)) {
            m_error->setText(tr("Use a date like 2026-12-31"));
            return;
        }
        if (onAccepted)
            onAccepted(text);
    }

    Label* m_hint = nullptr;
    Label* m_error = nullptr;
    ui::TextField* m_field = nullptr;
    ui::DialogButton* m_cancel = nullptr;
    ui::DialogButton* m_save = nullptr;
};

class HeaderBar : public ui::View
{
public:
    explicit HeaderBar(RemindersWindow& owner)
        : m_owner(owner)
    {
        setName("reminders-header");
        m_title = addChild<Label>(tr("Reminders"));
        m_title->setFontSize(13.5);
        m_title->setWeight(600);
        m_title->setVerticallyCentered(true);
        m_title->setColor(ui::ColorRecipe{ui::Theme::current().text.withAlpha(0.72)});

        const char* kGlyphs[] = {"gear", "share", "sort", "plus"};
        const char* kTips[] = {tr("Settings"), tr("Copy List"), tr("Sort"), tr("New Reminder")};
        for (size_t i = 0; i < 4; ++i) {
            auto* button = addChild<GlyphButton>(kGlyphs[i], 16);
            button->setToolTip(kTips[i]);
            m_buttons.push_back(button);
        }
        m_search = addChild<ui::TextField>();
        m_search->setFrameVisible(false);
        m_search->setPlaceholder(tr("Search"));
        m_search->setFontSize(13);
        m_search->setTextMargins(24, 0);
        m_search->onTextChanged = [this] { m_owner.setSearch(m_search->text()); };
        m_buttons[0]->onClicked = [this] { showSettingsMenu(); };
        m_buttons[1]->onClicked = [this] { ui::Clipboard::setText(m_owner.pageAsText()); };
        m_buttons[2]->onClicked = [this] { showSortMenu(); };
        m_buttons[3]->onClicked = [this] { m_owner.addItemToCurrent(); };

        // The title bar's own entry to the application menu, while no bar of
        // the session has claimed the menu the app exports.
        m_appMenu = addChild<ui::Button>("⋯");
        m_appMenu->setName("local-menu");
        m_appMenu->setToolTip(tr("Menu"));
        m_appMenu->onClicked = [this] { m_owner.openFallbackMenu(m_appMenu); };
    }

    // The same commands the status bar's menu offers, hidden once the bar has
    // taken the app's menu.
    void setAppMenuAvailable(bool available)
    {
        m_appMenu->setVisible(!available);
        requestLayout();
    }

    void setSearchText(const std::string& text)
    {
        if (m_search->text() == text)
            return;
        m_search->setText(text);
    }

    void focusSearch()
    {
        m_search->setFocus();
        m_search->selectAll();
    }

    SizeF sizeHint() const override { return {0, kHeaderHeight}; }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        m_title->setGeometry({18, 0, 140, rect.height});
        const double pillWidth = 196;
        const double pillHeight = 30;
        m_pill = {rect.width - 16 - pillWidth, (rect.height - pillHeight) / 2, pillWidth, pillHeight};
        double x = m_pill.x - 5;
        for (auto it = m_buttons.rbegin(); it != m_buttons.rend(); ++it) {
            x -= 28;
            (*it)->setGeometry({x, (rect.height - 28) / 2, 28, 28});
            x -= 2;
        }
        if (m_appMenu->isVisible())
            m_appMenu->setGeometry({x - 28, (rect.height - 28) / 2, 28, 28});
        m_search->setGeometry({m_pill.x + 8, m_pill.y, m_pill.width - 16, m_pill.height});
    }
    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        painter.fillRoundedRect(m_pill, m_pill.height / 2, theme.text.withAlpha(0.055));
        glyphs::draw(painter, "search", {m_pill.x + 7, m_pill.y + 8, 14, 14},
                     theme.text.withAlpha(0.42), 1.6);
    }

private:
    void showSettingsMenu()
    {
        m_menu = std::make_unique<ui::Menu>();
        ui::Menu& menu = *m_menu;
        menu.addItem(tr("New List"), [this] { m_owner.createList(); });
        const bool onList = m_owner.mode() == RemindersWindow::Mode::List;
        if (onList)
            menu.addItem(tr("New Section"), [this] { m_owner.addSection(m_owner.listId()); });
        menu.addSeparator();
        const size_t hide = menu.addItem(tr("Hide Completed"), [this] { m_owner.toggleHideCompleted(); });
        menu.setItemChecked(hide, m_owner.hideCompleted());
        if (onList) {
            menu.addItem(tr("Clear Completed"), [this] {
                m_owner.clearCompleted();
                m_owner.refresh();
            });
            menu.addSeparator();
            menu.addItem(tr("Delete List"), [this] { confirmDeleteCurrent(); });
        }
        menu.popupFor(m_buttons[0], 4);
    }
    void confirmDeleteCurrent()
    {
        const Reminders::List* list = m_owner.store().list(m_owner.listId());
        if (!list)
            return;
        m_confirm = std::make_unique<ui::ConfirmDialog>(
            &m_owner.window(), tr("Delete List"),
            format(tr("“{name}” and its reminders will be deleted."),
                   {{"name", list->name}}));
        m_confirm->setConfirmText(tr("Delete"));
        m_confirm->setDestructive(true);
        m_confirm->onAccepted = [this] { m_owner.deleteList(m_owner.listId()); };
        m_confirm->show();
    }

    void showSortMenu()
    {
        m_menu = std::make_unique<ui::Menu>();
        ui::Menu& menu = *m_menu;
        const std::pair<const char*, RemindersWindow::Sort> kOrders[] = {
            {tr("Manual Order"), RemindersWindow::Sort::Manual},
            {tr("By Name"), RemindersWindow::Sort::Title},
            {tr("By Due Date"), RemindersWindow::Sort::Due},
        };
        for (const auto& [label, order] : kOrders) {
            const size_t row = menu.addItem(label, [this, order] { m_owner.setSort(order); });
            menu.setItemChecked(row, m_owner.sort() == order);
        }
        menu.popupFor(m_buttons[2], 4);
    }

    RemindersWindow& m_owner;
    Label* m_title = nullptr;
    std::vector<GlyphButton*> m_buttons;
    ui::Button* m_appMenu = nullptr;
    ui::TextField* m_search = nullptr;
    RectF m_pill;
    std::unique_ptr<ui::Menu> m_menu;
    std::unique_ptr<ui::ConfirmDialog> m_confirm;
};

// The hairline between the sidebar and the page. It drags: the sidebar is as
// wide as the pointer leaves it, down to one card across.
class Splitter : public ui::View
{
public:
    Splitter()
    {
        setName("sidebar-splitter");
        setTracksHover(true);
        setCursorShape(ui::CursorShape::ResizeHorizontal);
    }

    // The width the sidebar has now, and the width the pointer asks for.
    std::function<double()> width;
    std::function<void(double)> resize;
    std::function<void()> committed;

    bool acceptsPointer() const override { return true; }
    SizeF sizeHint() const override { return {kSplitterWidth, 0}; }

protected:
    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        const RectF rect = localRect();
        // The strip lies in the page, not over the sidebar: its scrollbar is
        // at the sidebar's own right edge and has to stay grabbable.
        const double x = 0.5;
        painter.fillRect({0, 0, 1, rect.height}, theme.text.withAlpha(0.08));
        // A grip while the pointer is on the line, so it reads as draggable.
        if (m_hover > 0.001) {
            const double height = std::max(24.0, rect.height * 0.22);
            painter.fillRoundedRect({x - 1.5, (rect.height - height) / 2, 3, height}, 1.5,
                                    theme.highlight.withAlpha(0.75 * m_hover));
        }
    }
    // The grip answers to the pointer and to the drag together, and both end
    // here: a drag let go outside the line must still put the grip away.
    void hoverChanged() override
    {
        springTo(this, m_glow, m_hover, isHovered() || m_dragging ? 1.0 : 0.0, ui::Motion::state(),
                 [this](double value) {
                     m_hover = value;
                     requestPaint();
                 });
    }
    void pointerPress(const ui::PointerEvent& event) override
    {
        if (event.button != ui::MouseButton::Left || !width)
            return;
        m_dragging = true;
        m_startX = mapToWindow(event.position).x;
        m_startWidth = width();
        hoverChanged();
    }
    void pointerMove(const ui::PointerEvent& event) override
    {
        if (!m_dragging || !resize)
            return;
        resize(m_startWidth + (mapToWindow(event.position).x - m_startX));
    }
    void pointerRelease(const ui::PointerEvent& event) override
    {
        if (!m_dragging)
            return;
        m_dragging = false;
        hoverChanged();
        if (committed && event.button == ui::MouseButton::Left)
            committed();
    }

private:
    bool m_dragging = false;
    double m_startX = 0;
    double m_startWidth = 0;
    double m_hover = 0;
    std::unique_ptr<ui::Animation> m_glow;
};

class Root : public ui::View
{
public:
    explicit Root(RemindersWindow& owner)
        : m_owner(owner)
    {
        setName("reminders-root");
    }

    void build()
    {
        auto header = std::make_unique<ui::WindowHeader>(kHeaderHeight);
        header->setMinimizeVisible(true);
        header->setMaximizeVisible(true);
        header->setCloseVisible(true);
        header->setButtonMargin(4);
        header->setButtonsCentered(true);
        auto bar = std::make_unique<HeaderBar>(m_owner);
        m_headerBar = bar.get();
        header->setContentView(std::move(bar));
        m_header = header.get();
        addChild(std::move(header));

        m_sidebarScroll = addChild<ScrollView>();
        m_sidebarScroll->setName("sidebar-scroll");
        m_sidebarScroll->setScrollDirections(false, true);
        m_sidebarScroll->setContentView(std::make_unique<SidebarView>(m_owner));
        m_sidebar = static_cast<SidebarView*>(m_sidebarScroll->contentView());

        m_detailScroll = addChild<ScrollView>();
        m_detailScroll->setName("detail-scroll");
        m_detailScroll->setScrollDirections(false, true);
        m_detailScroll->setContentView(std::make_unique<DetailView>(m_owner));
        m_detail = static_cast<DetailView*>(m_detailScroll->contentView());

        auto splitter = std::make_unique<Splitter>();
        m_splitter = splitter.get();
        m_splitter->width = [this] { return sideWidth(); };
        m_splitter->resize = [this](double value) {
            m_owner.setSidebarWidth(value);
            requestLayout();
            if (ui::View* host = parent())
                host->requestLayout();
        };
        m_splitter->committed = [this] { m_owner.saveSidebarWidth(); };
        addChild(std::move(splitter));

        m_owner.m_sidebar = m_sidebar;
        m_owner.m_detail = m_detail;
        m_sidebar->refresh();
        m_detail->refresh();
    }

    // The sidebar's width, kept within what the window has room for: one card
    // across at the narrow end, a little over half the width at the wide one.
    double sideWidth() const
    {
        const double room = localRect().width;
        const double widest = std::max(RemindersWindow::kSidebarMinWidth, room * 0.55);
        return std::clamp(m_owner.sidebarWidth(), RemindersWindow::kSidebarMinWidth, widest);
    }

    void refreshPanes()
    {
        if (m_sidebar)
            m_sidebar->refresh();
        if (m_detail)
            m_detail->refresh();
    }

    void setAppMenuAvailable(bool available)
    {
        if (m_headerBar)
            m_headerBar->setAppMenuAvailable(available);
    }

    void setSearchText(const std::string& text)
    {
        if (m_headerBar)
            m_headerBar->setSearchText(text);
    }

    void focusSearch()
    {
        if (m_headerBar)
            m_headerBar->focusSearch();
    }

    SidebarView* sidebar() const { return m_sidebar; }
    DetailView* detail() const { return m_detail; }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        if (m_header)
            m_header->setGeometry({0, 0, rect.width, kHeaderHeight});
        const double body = std::max(0.0, rect.height - kHeaderHeight);
        const double side = std::min(sideWidth(), rect.width);
        if (m_sidebarScroll)
            m_sidebarScroll->setGeometry({0, kHeaderHeight, side, body});
        if (m_detailScroll)
            m_detailScroll->setGeometry({side, kHeaderHeight, std::max(0.0, rect.width - side), body});
        if (m_splitter)
            m_splitter->setGeometry({side, kHeaderHeight, kSplitterWidth, body});
        // The sidebar's blur goes to the window so the compositor blurs the
        // desktop under it; the platform asks for the region in window
        // coordinates, which is what the root's own rect is here.
        if (ui::Window* surface = window()) {
            // Asking for a blur repaints, so ask only when it moved: a layout
            // pass that changed nothing must not start a frame of its own.
            const RectF blur = surface->backgroundGlassAvailable()
                ? RectF{0, 0, side, rect.height}
                : RectF{};
            const bool glass = surface->backgroundGlassAvailable();
            const double radius = glass ? ui::Theme::current().windowRadius : 0;
            if (blur != m_blurRect || radius != m_blurRadius) {
                m_blurRect = blur;
                m_blurRadius = radius;
                surface->setBackgroundBlur(blur, radius);
            }
        }
    }
    void paint(Painter& painter) override
    {
        const auto& theme = ui::Theme::current();
        const RectF rect = localRect();
        const double side = std::min(sideWidth(), rect.width);
        const bool glass = window() && window()->backgroundGlassAvailable();
        // As the other Lingmo apps draw it: the content plane is opaque, the
        // sidebar is a high-transparency tint over the window's glass, and a
        // single hairline parts them — that one the splitter draws. Both run
        // the full height, so the translucent header overlays them instead of
        // becoming a band of its own, which is what made the top-left corner
        // look cut off.
        painter.fillRect({side, 0, rect.width - side, rect.height}, theme.background);
        painter.fillRect({0, 0, side, rect.height}, theme.secondBackground.withAlpha(glass ? 0.80 : 1.0));
    }

private:
    RemindersWindow& m_owner;
    ui::WindowHeader* m_header = nullptr;
    HeaderBar* m_headerBar = nullptr;
    ScrollView* m_sidebarScroll = nullptr;
    ScrollView* m_detailScroll = nullptr;
    SidebarView* m_sidebar = nullptr;
    DetailView* m_detail = nullptr;
    Splitter* m_splitter = nullptr;
    RectF m_blurRect;
    double m_blurRadius = 0;
};

// ---- the window -------------------------------------------------------

RemindersWindow::RemindersWindow(base::dbus::Connection* bus)
    : m_store(std::make_unique<Store>(Store::load()))
    , m_window(std::make_unique<ui::Window>())
{
    const auto& theme = ui::Theme::current();
    m_window->setTitle(tr("Reminders"));
    m_window->setMinimumSize({880, 560});
    m_window->resize({1060, 840});

    // A glass window with a blurred sidebar, as the other Lingmo apps do: the
    // sidebar tints the desktop behind it instead of sitting on an opaque
    // plate. Without a compositor that can draw glass, fall back to the plain
    // background.
    if (m_window->backgroundGlassAvailable()) {
        m_window->setBackgroundColor(ui::Color{0, 0, 0, 0});
        ui::GlassMaterial material;
        material.blurSigma = 20;
        if (theme.darkMode) {
            material.tintRed = 0.18;
            material.tintGreen = 0.18;
            material.tintBlue = 0.20;
        }
        m_window->setBackgroundGlass(material);
        m_window->setTranslucentSubpixelText(false);
    } else {
        m_window->setBackgroundGlass(std::nullopt);
        m_window->setBackgroundColor(theme.background);
    }

    if (const List* first = m_store->lists().empty() ? nullptr : &m_store->lists().front())
        m_listId = first->id;
    // How the page was left, kept beside the reminders themselves.
    m_sort = Sort(m_store->sortOrder() == 1 ? 1 : m_store->sortOrder() == 2 ? 2 : 0);
    m_hideCompleted = m_store->hideCompleted();
    if (m_store->sidebarWidth() > 0)
        m_sidebarWidth = double(m_store->sidebarWidth());

    auto root = std::make_unique<Root>(*this);
    m_root = root.get();
    m_headerBar = nullptr;
    m_window->setContentView(std::move(root));
    m_root->build();

    m_window->addShortcut(ui::ControlModifier, ui::key::letter('f'), [this] { m_root->focusSearch(); });
    m_window->addShortcut(ui::ControlModifier, ui::key::letter('n'), [this] { addItemToCurrent(); });
    m_window->addShortcut(ui::ControlModifier | ui::ShiftModifier, ui::key::letter('n'), [this] { createList(); });
    m_window->addShortcut(ui::ControlModifier | ui::ShiftModifier, ui::key::letter('c'), [this] {
        ui::Clipboard::setText(pageAsText());
    });
    m_window->addShortcut(ui::NoModifier, ui::key::Escape, [this] { clearSearch(); });
    m_window->addShortcut(ui::ControlModifier, ui::key::letter('q'), [] { ui::Application::instance()->quit(); });
    m_window->addShortcut(ui::ControlModifier, ui::key::letter('e'), [this] { exportReminders(); });
    m_window->addShortcut(ui::ControlModifier, ui::key::letter('i'), [this] { importReminders(); });
    m_window->addShortcut(ui::ControlModifier, ui::key::letter('z'), [this] { undo(); });

    m_window->onCloseRequested = [this] { ui::Application::instance()->quit(); };

    m_toast = std::make_unique<ui::Toast>(m_window.get());

    // The status bar's menu, as every Lingmo application exports one. Until a
    // bar claims it, the title bar keeps a menu of the same commands.
    if (!bus && ui::Application::instance())
        bus = ui::Application::instance()->sessionBus();
    if (bus) {
        m_globalMenu = std::make_unique<GlobalMenu>(
            bus, [this] { return menuEntries(); }, std::function<void()>{});
        if (m_globalMenu)
            m_menuAvailability = m_globalMenu->availabilityChanged.connect([this](bool) { refresh(); });
    }

    startNotices();
    refresh();
}

// The background copy of the app owns the announcements whenever it is
// running, so a window opened beside it must not send a second copy of every
// message. Without it — a session that started the app by hand — the window
// speaks for itself.
void RemindersWindow::startNotices()
{
    auto* app = ui::Application::instance();
    if (!app || app->platform() != ui::Application::Platform::Wayland)
        return;
    base::dbus::Connection* bus = app->sessionBus();
    if (!bus)
        return;

    base::dbus::Proxy names(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus");
    if (!names.call("GetNameOwner", std::string("org.lingmo.RemindersWatcher")).isError())
        return;

    m_notices = std::make_unique<NoticeService>(*m_store, app->loop(), [this](const Notice& notice) {
        // Ticking it off from the notification is the same edit the page makes.
        m_store->tick(notice.listId, notice.section, notice.item);
        m_store->save();
        scheduleRefresh();
    });
    m_notices->setOpen([this](const Notice& notice) {
        clearSearch();
        selectList(notice.listId);
        m_window->show();
        m_window->activate();
    });
    m_notices->start();
}

RemindersWindow::~RemindersWindow() = default;

void RemindersWindow::show() { m_window->show(); }

ui::Window& RemindersWindow::window() { return *m_window; }

std::string RemindersWindow::heading() const
{
    if (!m_search.empty())
        return tr("Search");
    if (m_mode == Mode::Smart)
        return tr(smartInfo(m_smart).label);
    const List* list = m_store->list(m_listId);
    return list ? list->name : std::string();
}

ui::Color RemindersWindow::accent() const
{
    if (!m_search.empty())
        return ui::Theme::current().text;
    if (m_mode == Mode::Smart)
        return Color::rgb(smartInfo(m_smart).color);
    const List* list = m_store->list(m_listId);
    return list ? listColor(*list) : kSelection;
}

const Item* RemindersWindow::itemAt(const std::string& listId, int section, int item) const
{
    const List* list = m_store->list(listId);
    if (!list || section < 0 || size_t(section) >= list->sections.size())
        return nullptr;
    const auto& items = list->sections[size_t(section)].items;
    if (item < 0 || size_t(item) >= items.size())
        return nullptr;
    return &items[size_t(item)];
}

void RemindersWindow::selectList(const std::string& id)
{
    if (m_mode == Mode::List && m_listId == id)
        return;
    m_mode = Mode::List;
    m_listId = id;
    m_search.clear();
    m_root->setSearchText({});
    // The rows are already there and only the highlight moves, so the plate
    // travels to its new row instead of the sidebar being rebuilt under it.
    if (m_sidebar)
        m_sidebar->syncSelection();
    if (m_detail)
        m_detail->refresh();
}

void RemindersWindow::selectSmart(Smart smart)
{
    m_mode = Mode::Smart;
    m_smart = smart;
    m_search.clear();
    m_root->setSearchText({});
    if (m_sidebar)
        m_sidebar->syncSelection();
    if (m_detail)
        m_detail->refresh();
}

void RemindersWindow::setSearch(const std::string& text)
{
    if (m_search == text)
        return;
    m_search = text;
    if (m_detail)
        m_detail->refresh();
}

void RemindersWindow::clearSearch()
{
    if (m_search.empty())
        return;
    m_search.clear();
    if (m_root)
        m_root->setSearchText({});
    if (m_detail)
        m_detail->refresh();
}

void RemindersWindow::toggleHideCompleted()
{
    m_hideCompleted = !m_hideCompleted;
    m_store->setHideCompleted(m_hideCompleted);
    m_store->save();
    if (m_detail)
        m_detail->refresh();
}

void RemindersWindow::toggleItem(const std::string& listId, int section, int item)
{
    const Item* data = itemAt(listId, section, item);
    if (!data)
        return;
    // A repeating reminder moves on rather than finishing, so it is still in
    // the list afterwards with its next date.
    m_store->tick(listId, section, item);
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::toggleFlag(const std::string& listId, int section, int item)
{
    const Item* data = itemAt(listId, section, item);
    if (!data)
        return;
    m_store->setFlagged(listId, section, item, !data->flagged);
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::setDue(const std::string& listId, int section, int item, const std::string& due)
{
    m_store->setDue(listId, section, item, due);
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::setRepeat(const std::string& listId, int section, int item, Repeat repeat)
{
    m_store->setRepeat(listId, section, item, repeat);
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::addItem(const std::string& listId, const std::string& section)
{
    m_store->addItem(listId, section, std::string());
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::addItemToCurrent()
{
    if (m_mode == Mode::List) {
        const List* list = m_store->list(m_listId);
        if (!list) {
            // Every list is gone: there is nowhere to put a reminder, so make
            // the list first.
            createList();
            return;
        }
        addItem(list->id, list->sections.empty() ? list->name : list->sections.front().name);
        return;
    }

    // A smart view has no list of its own, and it can be empty: the new
    // reminder goes into the first list of the matches, or the first list,
    // and that list's page is shown so the row and its editor are in sight
    // instead of the new reminder falling outside the smart view's rule.
    const std::vector<Store::Entry> entries = m_store->entries(m_smart);
    const List* target = nullptr;
    std::string section;
    if (!entries.empty()) {
        target = entries.front().list;
        section = entries.front().section->name;
    } else if (!m_store->lists().empty()) {
        target = &m_store->lists().front();
        section = target->sections.empty() ? target->name : target->sections.front().name;
    } else {
        createList();
        return;
    }
    const std::string listId = target->id;
    selectList(listId);
    addItem(listId, section);
}

void RemindersWindow::renameItem(const std::string& listId, int section, int item,
                                 const std::string& title)
{
    List* list = m_store->list(listId);
    if (!list || section < 0 || size_t(section) >= list->sections.size())
        return;
    auto& items = list->sections[size_t(section)].items;
    if (item < 0 || size_t(item) >= items.size())
        return;
    items[size_t(item)].title = title;
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::removeItem(const std::string& listId, int section, int item)
{
    if (!itemAt(listId, section, item))
        return;
    pushUndo(tr("Reminder deleted"));
    m_store->removeItem(listId, section, item);
    m_store->save();
    scheduleRefresh();
    showToast(m_undoMessage);
}

void RemindersWindow::moveItem(const std::string& listId, int section, int item,
                               const std::string& toListId)
{
    m_store->moveItem(listId, section, item, toListId);
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::renameSection(const std::string& listId, const std::string& from,
                                    const std::string& to)
{
    List* list = m_store->list(listId);
    if (!list || to.empty())
        return;
    for (Section& section : list->sections) {
        if (section.name == from) {
            section.name = to;
            m_store->save();
            scheduleRefresh();
            return;
        }
    }
}

void RemindersWindow::assignItem(const std::string& listId, int section, int item,
                                 const std::string& name)
{
    m_store->setAssignee(listId, section, item, name);
    m_store->save();
    scheduleRefresh();
}

void RemindersWindow::deleteSection(const std::string& listId, const std::string& name)
{
    pushUndo(tr("Section deleted"));
    m_store->removeSection(listId, name);
    m_store->save();
    scheduleRefresh();
    showToast(m_undoMessage);
}

void RemindersWindow::moveList(const std::string& id, int delta)
{
    if (!m_store->moveList(id, delta))
        return;
    m_store->save();
    refresh();
}

void RemindersWindow::clearCompleted()
{
    if (m_mode != Mode::List)
        return;
    const List* list = m_store->list(m_listId);
    if (!list || m_store->completed(*list) == 0)
        return;
    pushUndo(tr("Finished reminders cleared"));
    m_store->clearCompleted(m_listId);
    m_store->save();
    refresh();
    showToast(m_undoMessage);
}

void RemindersWindow::createList()
{
    const std::string id = m_store->addList(tr("New List"));
    m_store->save();
    m_mode = Mode::List;
    m_listId = id;
    m_search.clear();
    if (m_root)
        m_root->setSearchText({});
    refresh();
    // The name is only a placeholder until it is typed over.
    if (m_root && m_root->sidebar())
        m_root->sidebar()->beginRename(id);
}

void RemindersWindow::renameList(const std::string& id, const std::string& name)
{
    m_store->renameList(id, name);
    m_store->save();
    refresh();
}

void RemindersWindow::deleteList(const std::string& id)
{
    if (!m_store->list(id))
        return;
    pushUndo(tr("List deleted"));
    const bool wasCurrent = m_mode == Mode::List && m_listId == id;
    if (!m_store->removeList(id)) {
        m_undoJson.clear();
        m_undoMessage.clear();
        return;
    }
    m_store->save();
    if (wasCurrent) {
        m_mode = Mode::List;
        m_listId = m_store->lists().empty() ? std::string() : m_store->lists().front().id;
    }
    refresh();
    showToast(m_undoMessage);
}

void RemindersWindow::addSection(const std::string& listId)
{
    List* list = m_store->list(listId);
    if (!list)
        return;
    // A new section needs a name before it can hold anything; the first
    // reminder in it is added empty so the editor opens on the name. The name
    // is the menu item's, so a page in English says "New Section" and a page
    // in Chinese says what Chinese says.
    std::string name = tr("New Section");
    for (int suffix = 2; std::any_of(list->sections.begin(), list->sections.end(),
                                     [&](const Section& section) { return section.name == name; });
         ++suffix)
        name = std::string(tr("New Section")) + " " + std::to_string(suffix);
    m_store->addSection(listId, name);
    m_store->save();
    refresh();
}

void RemindersWindow::setSort(Sort sort)
{
    if (m_sort == sort)
        return;
    m_sort = sort;
    m_store->setSortOrder(int(sort));
    m_store->save();
    if (m_detail)
        m_detail->refresh();
}

double RemindersWindow::sidebarWidth() const { return m_sidebarWidth; }

// A drag asks for a width on every pointer move, so the page follows at once;
// the value is written when the pointer is let go.
void RemindersWindow::setSidebarWidth(double width)
{
    const double clamped = std::clamp(width, kSidebarMinWidth, 640.0);
    if (std::abs(clamped - m_sidebarWidth) < 0.5)
        return;
    m_sidebarWidth = clamped;
    if (m_root)
        m_root->requestLayout();
}

void RemindersWindow::saveSidebarWidth()
{
    m_store->setSidebarWidth(int(std::lround(m_sidebarWidth)));
    m_store->save();
}

std::string RemindersWindow::pageAsText() const
{
    std::string text = heading();
    text += "\n";
    int openCount = 0;
    if (m_mode == Mode::List) {
        const List* list = m_store->list(m_listId);
        if (!list)
            return text;
        for (const Section& section : list->sections) {
            bool named = false;
            for (const Item& item : section.items) {
                if (m_hideCompleted && item.done)
                    continue;
                if (!named && !section.name.empty()) {
                    text += "\n" + section.name + "\n";
                    named = true;
                }
                text += item.done ? "[x] " : "[ ] ";
                text += item.title;
                if (!item.due.empty())
                    text += " (" + dueText(item.due, Store::today()) + ")";
                if (item.repeat != Repeat::Never)
                    text += " " + repeatText(item.repeat);
                text += "\n";
                if (!item.done)
                    ++openCount;
            }
        }
    } else {
        for (const Store::Entry& entry : m_store->entries(m_smart)) {
            if (m_hideCompleted && entry.item->done)
                continue;
            text += entry.item->done ? "[x] " : "[ ] ";
            text += entry.item->title;
            if (!entry.item->due.empty())
                text += " (" + dueText(entry.item->due, Store::today()) + ")";
            if (entry.item->repeat != Repeat::Never)
                text += " " + repeatText(entry.item->repeat);
            text += "\n";
            if (!entry.item->done)
                ++openCount;
        }
    }
    text += "\n" + format(tr("{n} open"), {{"n", std::to_string(openCount)}});
    return text;
}

// The application menu, in the compact title bar while no bar of the session
// has taken it. It is the same list menuEntries() gives the bar, so a command
// means the same thing whichever shows it.
namespace {

std::string shortcutText(const std::vector<std::string>& shortcut)
{
    std::string text;
    for (const std::string& part : shortcut)
        text += (text.empty() ? "" : "+") + part;
    return text;
}

void fillLocalMenu(ui::Menu& menu, const std::vector<GlobalMenu::Entry>& entries)
{
    for (const GlobalMenu::Entry& entry : entries) {
        if (entry.separator) {
            menu.addSeparator();
            continue;
        }
        if (!entry.children.empty()) {
            ui::Menu* submenu = menu.addSubmenu(entry.label);
            fillLocalMenu(*submenu, entry.children);
            continue;
        }
        const size_t row = menu.addItem(entry.label, entry.action, shortcutText(entry.shortcut));
        menu.setItemEnabled(row, entry.enabled);
        menu.setItemVisible(row, entry.visible);
        if (entry.checkable)
            menu.setItemChecked(row, entry.checked);
    }
}

} // namespace

std::vector<GlobalMenu::Entry> RemindersWindow::menuEntries()
{
    using E = GlobalMenu::Entry;
    const auto item = [](std::string label, std::function<void()> action,
                         std::vector<std::string> shortcut = {}) {
        E entry;
        entry.label = std::move(label);
        entry.action = std::move(action);
        entry.shortcut = std::move(shortcut);
        return entry;
    };

    const bool onList = m_mode == Mode::List;
    const List* list = onList ? m_store->list(m_listId) : nullptr;
    const bool hasCompleted = list && m_store->completed(*list) > 0;

    E file;
    file.label = tr("File");
    file.children = {
        item(tr("New Reminder"), [this] { addItemToCurrent(); }, {"Control", "n"}),
        item(tr("New List"), [this] { createList(); }, {"Control", "Shift", "n"}),
        item(tr("New Section"), [this] { addSection(m_listId); }),
        E{.separator = true},
        item(tr("Export…"), [this] { exportReminders(); }, {"Control", "e"}),
        item(tr("Import…"), [this] { importReminders(); }, {"Control", "i"}),
        E{.separator = true},
        item(tr("Quit"), [] { ui::Application::instance()->quit(); }, {"Control", "q"}),
    };
    file.children[2].visible = onList;

    E edit;
    edit.label = tr("Edit");
    edit.children = {
        item(tr("Search"), [this] { if (m_root) m_root->focusSearch(); }, {"Control", "f"}),
        item(tr("Copy Page"), [this] { ui::Clipboard::setText(pageAsText()); },
             {"Control", "Shift", "c"}),
        item(tr("Undo Delete"), [this] { undo(); }, {"Control", "z"}),
        E{.separator = true},
    };
    edit.children[2].enabled = canUndo();

    E sort;
    sort.label = tr("Sort");
    const std::pair<const char*, Sort> kOrders[] = {
        {tr("Manual Order"), Sort::Manual},
        {tr("By Name"), Sort::Title},
        {tr("By Due Date"), Sort::Due},
    };
    for (const auto& [label, order] : kOrders) {
        E entry = item(label, [this, order] { setSort(order); });
        entry.checkable = true;
        entry.checked = m_sort == order;
        sort.children.push_back(std::move(entry));
    }
    edit.children.push_back(std::move(sort));

    E hide = item(tr("Hide Completed"), [this] { toggleHideCompleted(); });
    hide.checkable = true;
    hide.checked = m_hideCompleted;
    edit.children.push_back(std::move(hide));

    E clear = item(tr("Clear Completed"), [this] { clearCompleted(); });
    clear.enabled = hasCompleted;
    edit.children.push_back(std::move(clear));

    edit.children.push_back(E{.separator = true});
    E remove = item(tr("Delete List"), [this] { confirmDeleteList(m_listId); });
    remove.enabled = onList && list;
    edit.children.push_back(std::move(remove));

    E help;
    help.label = tr("Help");
    help.children = {item(tr("About Reminders"), [this] { showAbout(); })};

    return {std::move(file), std::move(edit), std::move(help)};
}

bool RemindersWindow::menuAvailable() const
{
    return m_globalMenu && m_globalMenu->isAvailable();
}

void RemindersWindow::refreshMenus()
{
    if (m_globalMenu)
        m_globalMenu->update();
}

void RemindersWindow::openFallbackMenu(ui::View* anchor)
{
    m_localMenu = std::make_unique<ui::Menu>();
    fillLocalMenu(*m_localMenu, menuEntries());
    m_localMenu->popupFor(anchor, 4);
}

void RemindersWindow::showAbout()
{
    if (!m_about)
        m_about = std::make_unique<ui::AboutDialog>(m_window.get());
    m_about->setName(tr("Reminders"));
    m_about->setIconSource("planner");
    m_about->setDescription(tr("Lists, due dates, repeats and due notices."));
    m_about->show();
}

void RemindersWindow::pushUndo(const std::string& message)
{
    m_undoJson = m_store->toJson();
    m_undoListId = m_listId;
    m_undoMessage = message;
    refreshMenus();
}

void RemindersWindow::showToast(const std::string& message)
{
    if (!m_toast || message.empty())
        return;
    std::string actionText;
    std::function<void()> action;
    if (canUndo()) {
        actionText = tr("Undo");
        action = [this] { undo(); };
    }
    m_toast->show(message, ui::Toast::Long, actionText, action);
}

void RemindersWindow::undo()
{
    if (m_undoJson.empty())
        return;
    const std::string text = m_undoJson;
    m_undoJson.clear();
    if (!m_store->replace(text)) {
        refreshMenus();
        return;
    }
    m_store->save();
    if (m_store->list(m_undoListId)) {
        m_mode = Mode::List;
        m_listId = m_undoListId;
    }
    refresh();
    if (m_toast)
        m_toast->show(tr("Restored"), ui::Toast::Short);
}

void RemindersWindow::exportReminders()
{
    m_fileChooser = std::make_unique<ui::FileChooser>(m_window.get());
    m_fileChooser->setMode(ui::FileChooser::Mode::SaveFile);
    m_fileChooser->setTitle(tr("Export Reminders"));
    m_fileChooser->setAcceptLabel(tr("Export"));
    m_fileChooser->setFilters({ui::FileChooser::Filter{tr("Reminders file"), {"*.json"}}});
    m_fileChooser->setCurrentFile("lingmo-reminders.json");
    m_fileChooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
        if (paths.empty())
            return;
        std::ofstream out(paths.front(), std::ios::binary | std::ios::trunc);
        const bool written = out && bool(out << m_store->toJson(true) << '\n');
        if (m_toast)
            m_toast->show(written ? tr("Reminders exported") : tr("Could not write the file"),
                          ui::Toast::Normal);
    };
    m_fileChooser->open();
}

void RemindersWindow::importReminders()
{
    m_fileChooser = std::make_unique<ui::FileChooser>(m_window.get());
    m_fileChooser->setMode(ui::FileChooser::Mode::OpenFile);
    m_fileChooser->setTitle(tr("Import Reminders"));
    m_fileChooser->setAcceptLabel(tr("Import"));
    m_fileChooser->setFilters({ui::FileChooser::Filter{tr("Reminders file"), {"*.json"}}});
    m_fileChooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
        if (paths.empty())
            return;
        std::ifstream in(paths.front(), std::ios::binary);
        std::ostringstream text;
        if (in)
            text << in.rdbuf();
        const std::string json = text.str();
        if (Store::fromJson(json).lists().empty()) {
            if (m_toast)
                m_toast->show(tr("That file holds no reminder lists"), ui::Toast::Normal);
            return;
        }
        m_confirm = std::make_unique<ui::ConfirmDialog>(
            m_window.get(), tr("Import Reminders"),
            tr("The lists on this page will be replaced by the file's."));
        m_confirm->setConfirmText(tr("Import"));
        m_confirm->onAccepted = [this, json] {
            pushUndo(tr("Reminders imported"));
            if (!m_store->replace(json)) {
                m_undoJson.clear();
                m_undoMessage.clear();
                refreshMenus();
                if (m_toast)
                    m_toast->show(tr("That file holds no reminder lists"), ui::Toast::Normal);
                return;
            }
            m_store->save();
            m_mode = Mode::List;
            m_listId = m_store->lists().empty() ? std::string() : m_store->lists().front().id;
            m_search.clear();
            if (m_root)
                m_root->setSearchText({});
            refresh();
            showToast(m_undoMessage);
        };
        m_confirm->show();
    };
    m_fileChooser->open();
}

void RemindersWindow::showDueDateDialog(const std::string& listId, int section, int item)
{
    const Item* data = itemAt(listId, section, item);
    if (!data)
        return;
    m_dueDialog = std::make_unique<ui::DialogWindow>(m_window.get(), tr("Due Date"), 360);
    DueDatePage* page = m_dueDialog->setContent<DueDatePage>(
        data->due.empty() ? Store::today() : data->due);
    page->onAccepted = [this, listId, section, item](const std::string& date) {
        setDue(listId, section, item, date);
        if (m_dueDialog)
            m_dueDialog->close();
    };
    page->onCancel = [this] {
        if (m_dueDialog)
            m_dueDialog->close();
    };
    m_dueDialog->show();
}

void RemindersWindow::confirmDeleteList(const std::string& id)
{
    const List* list = m_store->list(id);
    if (!list)
        return;
    m_confirm = std::make_unique<ui::ConfirmDialog>(
        m_window.get(), tr("Delete List"),
        format(tr("“{name}” and its reminders will be deleted."), {{"name", list->name}}));
    m_confirm->setConfirmText(tr("Delete"));
    m_confirm->setDestructive(true);
    m_confirm->onAccepted = [this, id] { deleteList(id); };
    m_confirm->show();
}

void RemindersWindow::refresh()
{
    if (m_root) {
        m_root->setAppMenuAvailable(menuAvailable());
        m_root->refreshPanes();
    }
    refreshMenus();
}

void RemindersWindow::scheduleRefresh()
{
    base::EventLoop* loop = base::EventLoop::current();
    if (!loop) {
        refresh();
        return;
    }
    loop->post([this] { refresh(); });
}

} // namespace Reminders
