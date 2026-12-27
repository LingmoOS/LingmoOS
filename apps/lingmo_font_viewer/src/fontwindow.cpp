// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fontwindow.h"

#include "font_install.h"
#include "globalmenu.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/settings.h"
#include "base/thread_pool.h"
#include "base/timer.h"
#include "ui/about_dialog.h"
#include "ui/animation.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/dialog_window.h"
#include "ui/file_chooser.h"
#include "ui/glass_surface.h"
#include "ui/header_button.h"
#include "ui/icon.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/motion.h"
#include "ui/painter.h"
#include "ui/scroll_view.h"
#include "ui/search_field.h"
#include "ui/theme.h"
#include "ui/toast.h"
#include "ui/view.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>

#include <fontconfig/fontconfig.h>

using Lingmo::I18n::tr;
using Lingmo::I18n::trNoop;

namespace font {

namespace {

constexpr double kHeaderHeight = 40;
constexpr double kCategoryRowHeight = 44;
constexpr double kFamilyRowHeight = 38;
constexpr double kStyleRowHeight = 34;
constexpr double kListHeaderHeight = 76;
constexpr double kToolbarHeight = 46;
constexpr int kTitlePixelSize = 40;
constexpr int kSamplePixelSize = 26;

double sidebarWidthFor(double width)
{
    return std::clamp(width * 0.27, 240.0, 320.0);
}

double listWidthFor(double width)
{
    return std::clamp(width * 0.30, 250.0, 340.0);
}

std::string configPath()
{
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::string base = xdg && *xdg ? xdg : std::string(std::getenv("HOME") ? std::getenv("HOME") : "") + "/.config";
    return base + "/lingmo-font-viewer/settings.conf";
}

// The category labels, in the sidebar's order.
struct CategoryEntry
{
    Category category;
    const char* id;
    const char* title;
    const char* icon;
};

const CategoryEntry kCategories[] = {
    {Category::All, "all", trNoop("All Fonts"), "font-x-generic-symbolic"},
    {Category::Computer, "computer", trNoop("Computer"), "computer-symbolic"},
    {Category::User, "user", trNoop("User"), "user-home-symbolic"},
    {Category::Favorites, "favorites", trNoop("Favorites"), "starred-symbolic"},
    {Category::Chinese, "chinese", trNoop("Chinese"), "accessories-character-map-symbolic"},
    {Category::Monospaced, "monospaced", trNoop("Monospaced"), "utilities-terminal-symbolic"},
    {Category::Variable, "variable", trNoop("Variable"), "font-x-generic-symbolic"},
};

std::string categoryTitle(Category category)
{
    for (const CategoryEntry& entry : kCategories) {
        if (entry.category == category)
            return tr(entry.title);
    }
    return tr("All Fonts");
}

int32_t menuIdForCategory(Category category)
{
    switch (category) {
    case Category::All:
        return 10;
    case Category::Computer:
        return 11;
    case Category::User:
        return 12;
    case Category::Favorites:
        return 13;
    case Category::Chinese:
        return 14;
    case Category::Monospaced:
        return 15;
    case Category::Variable:
        return 16;
    }
    return 10;
}

std::optional<Category> categoryForMenuId(int32_t id)
{
    if (id < 10 || id > 16)
        return std::nullopt;
    return static_cast<Category>(id - 10);
}

// A value eased towards a target over a short duration, used for hover and
// selection layers. Animation objects are created on first use, so the
// hundreds of rows that never animate cost nothing.
class AnimatedValue
{
public:
    void setImmediate(double value)
    {
        m_value = value;
        if (m_animation)
            m_animation->stop();
    }

    double value() const { return m_value; }

    void animateTo(double target, Lingmo::ui::Window* window, int durationMs = 150)
    {
        if (!window) {
            setImmediate(target);
            notify();
            return;
        }
        if (!m_animation) {
            m_animation = std::make_unique<Lingmo::ui::Animation>(window);
            m_animation->setEasing(Lingmo::ui::Animation::Easing::OutCubic);
            m_animation->onUpdate = [this](double progress) {
                m_value = m_from + (m_to - m_from) * progress;
                notify();
            };
        }
        m_animation->stop();
        m_from = m_value;
        m_to = target;
        m_animation->setDuration(std::chrono::milliseconds(durationMs));
        m_animation->start();
    }

    std::function<void()> onChanged;

private:
    void notify()
    {
        if (onChanged)
            onChanged();
    }

    std::unique_ptr<Lingmo::ui::Animation> m_animation;
    double m_value = 0;
    double m_from = 0;
    double m_to = 0;
};

Lingmo::ui::Color mix(const Lingmo::ui::Color& a, const Lingmo::ui::Color& b, double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return Lingmo::ui::Color{
        uint8_t(a.r + (b.r - a.r) * t),
        uint8_t(a.g + (b.g - a.g) * t),
        uint8_t(a.b + (b.b - a.b) * t),
        uint8_t(a.a + (b.a - a.a) * t),
    };
}

} // namespace

// A count in a rounded plate at the row's end.
class CountBadge : public Lingmo::ui::View
{
public:
    explicit CountBadge(int count = 0)
    {
        m_label = addChild<Lingmo::ui::Label>(std::to_string(count));
        m_label->setFontSize(12);
        m_label->setVerticallyCentered(true);
        m_label->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
        m_selected.onChanged = [this] {
            const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
            m_label->setColor(mix(theme.disabledText, theme.highlight, m_selected.value()));
            requestPaint();
        };
        m_selected.setImmediate(0);
        m_selected.onChanged();
    }

    void setCount(int count)
    {
        m_label->setText(std::to_string(count));
        requestLayout();
        requestPaint();
    }

    void setSelected(bool selected)
    {
        m_selected.animateTo(selected ? 1 : 0, window(), 180);
    }

    Lingmo::ui::SizeF sizeHint() const override
    {
        const double text = m_label->sizeHint().width;
        return {std::max(26.0, text + 16), 20};
    }

protected:
    void layout() override
    {
        const Lingmo::ui::SizeF hint = sizeHint();
        m_label->setGeometry({0, 0, hint.width, hint.height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const Lingmo::ui::Color idle = theme.text.withAlpha(theme.darkMode ? 0.12 : 0.07);
        const Lingmo::ui::Color active = theme.highlight.withAlpha(theme.darkMode ? 0.24 : 0.16);
        painter.fillRoundedRect(localRect(), localRect().height / 2, mix(idle, active, m_selected.value()));
    }

private:
    Lingmo::ui::Label* m_label;
    AnimatedValue m_selected;
};

// One sidebar destination: glyph, title and an optional count.
class CategoryRow : public Lingmo::ui::View
{
public:
    CategoryRow(Category category, std::string title, std::string icon)
        : m_category(category)
        , m_icon(addChild<Lingmo::ui::ThemeIcon>(std::move(icon), 18))
        , m_title(addChild<Lingmo::ui::Label>(std::move(title)))
        , m_badge(addChild<CountBadge>(0))
    {
        setName("category:" + std::to_string(int(category)));
        setTracksHover(true);
        setCursorShape(Lingmo::ui::CursorShape::Pointer);
        setToolTip(m_title->text());
        m_title->setFontSize(15);
        m_title->setVerticallyCentered(true);
        m_title->setElide(Lingmo::ui::Label::Elide::Right);
        m_icon->setColor(Lingmo::ui::ColorId::Text);
        m_badge->setVisible(false);
        m_hover.onChanged = [this] { requestPaint(); };
        m_selected.onChanged = [this] {
            refreshColors();
            requestPaint();
        };
        m_hover.setImmediate(0);
        m_selected.setImmediate(0);
        refreshColors();
    }

    Category category() const { return m_category; }

    void setCurrent(bool current)
    {
        if (m_current == current)
            return;
        m_current = current;
        m_selected.animateTo(current ? 1 : 0, window(), 200);
        m_badge->setSelected(current);
    }

    void setCount(std::optional<int> count)
    {
        if (!count) {
            m_badge->setVisible(false);
            return;
        }
        m_badge->setCount(*count);
        m_badge->setVisible(true);
        requestLayout();
    }

    std::function<void()> onActivated;
    std::function<void(int)> onMoveRequested;

    Lingmo::ui::SizeF sizeHint() const override { return {0, kCategoryRowHeight}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_icon->setGeometry({14, (rect.height - 18) / 2, 18, 18});
        const Lingmo::ui::SizeF badge = m_badge->sizeHint();
        const double badgeW = m_badge->isVisible() ? badge.width : 0;
        const double badgeX = rect.width - 14 - badgeW;
        m_badge->setGeometry({badgeX, (rect.height - badge.height) / 2, badge.width, badge.height});
        m_title->setGeometry({40, 0, std::max(0.0, badgeX - 40 - 8), rect.height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const double selected = m_selected.value();
        const double hover = m_hover.value();
        if (selected > 0.01) {
            painter.fillRoundedRect(localRect(), 9,
                                    theme.highlight.withAlpha((theme.darkMode ? 0.22 : 0.14) * selected));
        }
        if (hover > 0.01 && selected < 0.99) {
            painter.fillRoundedRect(
                localRect(), 9,
                theme.text.withAlpha((theme.darkMode ? 0.06 : 0.045) * hover * (1 - selected)));
        }
        if (hasVisibleFocus())
            painter.strokeRoundedRect(localRect().shrunk({1, 1, 1, 1}), 9, theme.highlight, 2);
    }

    void hoverChanged() override { m_hover.animateTo(isHovered() ? 1 : 0, window(), 130); }

    void pointerRelease(const Lingmo::ui::PointerEvent& event) override
    {
        if (localRect().contains(event.position) && event.button == Lingmo::ui::MouseButton::Left && onActivated)
            onActivated();
    }

    bool keyPress(const Lingmo::ui::KeyEvent& event) override
    {
        if (event.key == Lingmo::ui::key::Return || event.key == Lingmo::ui::key::KeypadEnter ||
            event.key == Lingmo::ui::key::Space) {
            if (onActivated)
                onActivated();
            return true;
        }
        if ((event.key == Lingmo::ui::key::Up || event.key == Lingmo::ui::key::Down) && onMoveRequested) {
            onMoveRequested(event.key == Lingmo::ui::key::Up ? -1 : 1);
            return true;
        }
        return false;
    }

private:
    void refreshColors()
    {
        const double progress = m_selected.value();
        if (progress <= 0.001) {
            m_title->setColor(Lingmo::ui::ColorId::Text);
            m_icon->setColor(Lingmo::ui::ColorId::Text);
        } else if (progress >= 0.999) {
            m_title->setColor(Lingmo::ui::ColorId::Highlight);
            m_icon->setColor(Lingmo::ui::ColorId::Highlight);
        } else {
            const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
            m_title->setColor(mix(theme.text, theme.highlight, progress));
            m_icon->setColor(mix(theme.text, theme.highlight, progress));
        }
    }

    Category m_category;
    Lingmo::ui::ThemeIcon* m_icon;
    Lingmo::ui::Label* m_title;
    CountBadge* m_badge;
    AnimatedValue m_hover;
    AnimatedValue m_selected;
    bool m_current = false;
};

// The sidebar's bottom bar: add, remove and the app menu.
class ToolButton : public Lingmo::ui::View
{
public:
    enum class Kind {
        Add,
        Remove,
        Menu,
    };

    explicit ToolButton(Kind kind)
        : m_kind(kind)
    {
        setCursorShape(Lingmo::ui::CursorShape::Pointer);
        setToolTip(kind == Kind::Add ? tr("Add Fonts")
                                      : kind == Kind::Remove ? tr("Remove Font") : tr("Menu"));
        setTracksHover(true);
        if (kind == Kind::Menu) {
            m_gear = addChild<Lingmo::ui::ThemeIcon>("emblem-system-symbolic", 18);
            m_gear->setColor(Lingmo::ui::ColorId::Text);
        }
        m_hover.onChanged = [this] { requestPaint(); };
        m_hover.setImmediate(0);
    }

    std::function<void()> onClicked;
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }
    Lingmo::ui::SizeF sizeHint() const override { return {28, 28}; }

protected:
    void layout() override
    {
        if (m_gear)
            m_gear->setGeometry({(geometry().width - 18) / 2, (geometry().height - 18) / 2, 18, 18});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        if (m_hover.value() > 0.01)
            painter.fillRoundedRect(localRect(), 7, theme.text.withAlpha(0.06 * m_hover.value()));
        if (hasVisibleFocus())
            painter.strokeRoundedRect(localRect().shrunk({1, 1, 1, 1}), 7, theme.highlight, 2);
        const Lingmo::ui::Color ink = isEnabled() ? theme.text : theme.disabledText.withAlpha(0.5);
        if (m_kind == Kind::Add || m_kind == Kind::Remove) {
            const double x = 7;
            const double y = geometry().height / 2;
            painter.drawHorizontalLine(x, y, geometry().width - 14, ink, 2);
            if (m_kind == Kind::Add)
                painter.drawVerticalLine(geometry().width / 2, 7, geometry().height - 14, ink, 2);
        }
    }

    void hoverChanged() override { m_hover.animateTo(isHovered() ? 1 : 0, window(), 120); }

    void pointerRelease(const Lingmo::ui::PointerEvent& event) override
    {
        if (isEnabled() && localRect().contains(event.position) && event.button == Lingmo::ui::MouseButton::Left &&
            onClicked)
            onClicked();
    }

    bool keyPress(const Lingmo::ui::KeyEvent& event) override
    {
        if (event.key == Lingmo::ui::key::Return || event.key == Lingmo::ui::key::KeypadEnter ||
            event.key == Lingmo::ui::key::Space) {
            if (isEnabled() && onClicked)
                onClicked();
            return true;
        }
        return false;
    }

private:
    Kind m_kind;
    Lingmo::ui::ThemeIcon* m_gear = nullptr;
    AnimatedValue m_hover;
};

// The category sidebar: two groups of destinations split by a hairline, with
// the add, remove and menu tools along its bottom.
class CategorySidebar : public Lingmo::ui::View
{
public:
    CategorySidebar()
    {
        setName("category-sidebar");
        for (const CategoryEntry& entry : kCategories) {
            auto* row = addChild<CategoryRow>(entry.category, tr(entry.title), entry.icon);
            row->onActivated = [this, category = entry.category] {
                setCurrentCategory(category);
                if (onCategory)
                    onCategory(category);
            };
            row->onMoveRequested = [this, index = int(m_rows.size())](int delta) {
                const int next = std::clamp(index + delta, 0, int(m_rows.size()) - 1);
                m_rows[size_t(next)]->setFocus(Lingmo::ui::FocusReason::Keyboard);
            };
            m_rows.push_back(row);
        }
        m_add = addChild<ToolButton>(ToolButton::Kind::Add);
        m_remove = addChild<ToolButton>(ToolButton::Kind::Remove);
        m_menu = addChild<ToolButton>(ToolButton::Kind::Menu);
        m_add->onClicked = [this] {
            if (onAdd)
                onAdd();
        };
        m_remove->onClicked = [this] {
            if (onRemove)
                onRemove();
        };
        m_menu->onClicked = [this] {
            if (onMenu)
                onMenu(m_menu);
        };
        setCurrentCategory(Category::All);
    }

    std::function<void(Category)> onCategory;
    std::function<void()> onAdd;
    std::function<void()> onRemove;
    std::function<void(Lingmo::ui::View*)> onMenu;

    void setCurrentCategory(Category category)
    {
        for (CategoryRow* row : m_rows)
            row->setCurrent(row->category() == category);
    }

    void setCounts(int all, int computer, int user)
    {
        m_rows[0]->setCount(all);
        m_rows[1]->setCount(computer);
        m_rows[2]->setCount(user);
    }

    void setRemoveEnabled(bool enabled) { m_remove->setEnabled(enabled); }
    Lingmo::ui::View* removeAnchor() const { return m_remove; }

protected:
    void layout() override
    {
        const double width = geometry().width;
        double y = 10;
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (i == 3) {
                m_separatorY = y + 6;
                y += 16;
            }
            m_rows[i]->setGeometry({10, y, std::max(0.0, width - 20), kCategoryRowHeight});
            y += kCategoryRowHeight + 2;
        }
        const double toolbarY = geometry().height - kToolbarHeight;
        m_toolbarY = toolbarY;
        m_add->setGeometry({12, toolbarY + 9, 28, 28});
        m_remove->setGeometry({12 + 28 + 4, toolbarY + 9, 28, 28});
        m_menu->setGeometry({width - 12 - 28, toolbarY + 9, 28, 28});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        if (m_separatorY > 0) {
            painter.drawHorizontalLine(16, m_separatorY, std::max(0.0, geometry().width - 32),
                                       theme.text.withAlpha(theme.darkMode ? 0.12 : 0.10));
        }
        if (m_toolbarY > 0) {
            painter.drawHorizontalLine(0, m_toolbarY, geometry().width,
                                       theme.text.withAlpha(theme.darkMode ? 0.12 : 0.08));
        }
    }

private:
    std::vector<CategoryRow*> m_rows;
    ToolButton* m_add;
    ToolButton* m_remove;
    ToolButton* m_menu;
    double m_separatorY = 0;
    double m_toolbarY = 0;
};

// A family header in the middle column; clicking it folds its faces away.
class FamilyRow : public Lingmo::ui::View
{
public:
    FamilyRow(std::string family, bool expanded)
        : m_family(std::move(family))
        , m_chevron(addChild<Lingmo::ui::Icon>(expanded ? "chevron-down" : "chevron-right", 12))
        , m_label(addChild<Lingmo::ui::Label>(m_family))
    {
        setName("family:" + m_family);
        setTracksHover(true);
        setCursorShape(Lingmo::ui::CursorShape::Pointer);
        setToolTip(m_family);
        m_label->setFontSize(15);
        m_label->setWeight(600);
        m_label->setVerticallyCentered(true);
        m_label->setElide(Lingmo::ui::Label::Elide::Right);
        m_chevron->setColor(Lingmo::ui::ColorId::DisabledText);
        m_hover.onChanged = [this] { requestPaint(); };
        m_hover.setImmediate(0);
    }

    std::function<void()> onToggled;
    std::function<void(Lingmo::ui::PointF)> onContextMenu;
    std::function<void(int)> onMoveRequested;

    Lingmo::ui::SizeF sizeHint() const override { return {0, kFamilyRowHeight}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_chevron->setGeometry({10, (rect.height - 12) / 2, 12, 12});
        m_label->setGeometry({30, 0, std::max(0.0, rect.width - 40), rect.height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        if (m_hover.value() > 0.01) {
            painter.fillRoundedRect(localRect(), 8,
                                    theme.text.withAlpha((theme.darkMode ? 0.06 : 0.045) * m_hover.value()));
        }
        if (hasVisibleFocus())
            painter.strokeRoundedRect(localRect().shrunk({1, 1, 1, 1}), 8, theme.highlight, 2);
    }

    void hoverChanged() override { m_hover.animateTo(isHovered() ? 1 : 0, window(), 130); }

    void pointerRelease(const Lingmo::ui::PointerEvent& event) override
    {
        if (!localRect().contains(event.position))
            return;
        if (event.button == Lingmo::ui::MouseButton::Right) {
            if (onContextMenu)
                onContextMenu(mapToWindow(event.position));
            return;
        }
        if (event.button == Lingmo::ui::MouseButton::Left && onToggled)
            onToggled();
    }

    bool keyPress(const Lingmo::ui::KeyEvent& event) override
    {
        if (event.key == Lingmo::ui::key::Up || event.key == Lingmo::ui::key::Down) {
            if (onMoveRequested)
                onMoveRequested(event.key == Lingmo::ui::key::Up ? -1 : 1);
            return true;
        }
        if (event.key == Lingmo::ui::key::Return || event.key == Lingmo::ui::key::KeypadEnter ||
            event.key == Lingmo::ui::key::Space) {
            if (onToggled)
                onToggled();
            return true;
        }
        return false;
    }

private:
    std::string m_family;
    Lingmo::ui::Icon* m_chevron;
    Lingmo::ui::Label* m_label;
    AnimatedValue m_hover;
};

// One style of a family in the middle column.
class StyleRow : public Lingmo::ui::View
{
public:
    StyleRow(std::string style, bool selected, size_t faceIndex)
        : m_faceIndex(faceIndex)
        , m_selected(selected)
        , m_label(addChild<Lingmo::ui::Label>(std::move(style)))
    {
        setName("style:" + m_label->text());
        setTracksHover(true);
        setCursorShape(Lingmo::ui::CursorShape::Pointer);
        m_label->setFontSize(15);
        m_label->setVerticallyCentered(true);
        m_label->setElide(Lingmo::ui::Label::Elide::Right);
        m_label->setColor(Lingmo::ui::ColorId::Text);
        m_hover.onChanged = [this] { requestPaint(); };
        m_selectedAnim.onChanged = [this] { requestPaint(); };
        m_hover.setImmediate(0);
        m_selectedAnim.setImmediate(selected ? 1 : 0);
        updateColor();
    }

    std::function<void()> onActivated;
    std::function<void(int)> onMoveRequested;
    size_t faceIndex() const { return m_faceIndex; }

    void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        updateColor();
        m_selectedAnim.animateTo(selected ? 1 : 0, window(), 200);
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, kStyleRowHeight}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

protected:
    void layout() override
    {
        m_label->setGeometry({52, 0, std::max(0.0, geometry().width - 62), geometry().height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const double selected = m_selectedAnim.value();
        if (selected > 0.01) {
            painter.fillRoundedRect(localRect(), 8,
                                    theme.highlight.withAlpha((theme.darkMode ? 0.18 : 0.10) * selected));
        }
        if (m_hover.value() > 0.01 && selected < 0.99) {
            painter.fillRoundedRect(
                localRect(), 8,
                theme.text.withAlpha((theme.darkMode ? 0.06 : 0.045) * m_hover.value() * (1 - selected)));
        }
        if (hasVisibleFocus())
            painter.strokeRoundedRect(localRect().shrunk({1, 1, 1, 1}), 8, theme.highlight, 2);
    }

    void hoverChanged() override { m_hover.animateTo(isHovered() ? 1 : 0, window(), 130); }

    void pointerRelease(const Lingmo::ui::PointerEvent& event) override
    {
        if (localRect().contains(event.position) && event.button == Lingmo::ui::MouseButton::Left && onActivated)
            onActivated();
    }

    bool keyPress(const Lingmo::ui::KeyEvent& event) override
    {
        if (event.key == Lingmo::ui::key::Up || event.key == Lingmo::ui::key::Down) {
            if (onMoveRequested)
                onMoveRequested(event.key == Lingmo::ui::key::Up ? -1 : 1);
            return true;
        }
        if (event.key == Lingmo::ui::key::Return || event.key == Lingmo::ui::key::KeypadEnter ||
            event.key == Lingmo::ui::key::Space) {
            if (onActivated)
                onActivated();
            return true;
        }
        return false;
    }

private:
    void updateColor()
    {
        m_label->setWeight(m_selected ? 650 : 400);
    }

    bool m_selected;
    size_t m_faceIndex;
    Lingmo::ui::Label* m_label;
    AnimatedValue m_hover;
    AnimatedValue m_selectedAnim;
};

// The middle column's scrolled list: family headers with their styles.
class FontListContent : public Lingmo::ui::View
{
public:
    FontListContent()
    {
        setName("font-list-content");
        m_empty = addChild<Lingmo::ui::Label>();
        m_empty->setFontSize(13);
        m_empty->setColor(Lingmo::ui::ColorId::DisabledText);
        m_empty->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
        m_empty->setVisible(false);
    }

    void setEmptyMessage(std::string message)
    {
        if (message.empty()) {
            m_empty->setVisible(false);
            return;
        }
        m_empty->setText(std::move(message));
        m_empty->setVisible(true);
    }

    double heightForWidth(double) const override
    {
        double y = 8;
        for (const auto& child : children()) {
            if (!child->isVisible())
                continue;
            y += child->sizeHint().height;
        }
        return y + 8;
    }

    std::optional<Lingmo::ui::RectF> rectForFace(size_t faceIndex) const
    {
        double y = 8;
        for (const auto& child : children()) {
            if (child.get() == m_empty || !child->isVisible())
                continue;
            const Lingmo::ui::SizeF hint = child->sizeHint();
            if (auto* row = dynamic_cast<const StyleRow*>(child.get()); row && row->faceIndex() == faceIndex)
                return Lingmo::ui::RectF{8, y, std::max(0.0, geometry().width - 16), hint.height};
            y += hint.height;
        }
        return std::nullopt;
    }

    void setSelectedFace(size_t faceIndex)
    {
        for (const auto& child : children()) {
            if (auto* row = dynamic_cast<StyleRow*>(child.get()))
                row->setSelected(row->faceIndex() == faceIndex);
        }
    }

    std::function<void(size_t)> onFaceActivated;

    // Moves the keyboard focus (and the selection, when it lands on a style)
    // `delta` rows from `from` through the visible family and style rows.
    void moveFrom(Lingmo::ui::View* from, int delta)
    {
        std::vector<Lingmo::ui::View*> rows;
        for (const auto& child : children()) {
            if (child.get() == m_empty || !child->isVisible())
                continue;
            rows.push_back(child.get());
        }
        if (rows.empty())
            return;
        const auto it = std::find(rows.begin(), rows.end(), from);
        if (it == rows.end())
            return;
        const long index =
            std::clamp<long>(std::distance(rows.begin(), it) + delta, 0, long(rows.size()) - 1);
        Lingmo::ui::View* target = rows[size_t(index)];
        target->setFocus(Lingmo::ui::FocusReason::Keyboard);
        if (auto* style = dynamic_cast<StyleRow*>(target); style && onFaceActivated)
            onFaceActivated(style->faceIndex());
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        double y = 8;
        for (const auto& child : children()) {
            if (child.get() == m_empty)
                continue;
            const Lingmo::ui::SizeF hint = child->sizeHint();
            child->setGeometry({8, y, std::max(0.0, width - 16), hint.height});
            y += hint.height;
        }
        if (m_empty->isVisible()) {
            const Lingmo::ui::SizeF hint = m_empty->sizeHint();
            m_empty->setGeometry({24, 40, std::max(0.0, width - 48), hint.height});
        }
    }

private:
    Lingmo::ui::Label* m_empty;
};

// The middle column: its title, count and search field above the list.
class FontListPane : public Lingmo::ui::View
{
public:
    FontListPane()
    {
        setName("font-list-pane");
        m_title = addChild<Lingmo::ui::Label>();
        m_title->setFontSize(17);
        m_title->setWeight(700);
        m_title->setElide(Lingmo::ui::Label::Elide::Right);
        m_count = addChild<Lingmo::ui::Label>();
        m_count->setFontSize(12);
        m_count->setColor(Lingmo::ui::ColorId::DisabledText);
        m_count->setElide(Lingmo::ui::Label::Elide::Right);
        m_search = addChild<Lingmo::ui::SearchField>(tr("Search fonts…"));
        m_search->setFontSize(13);
        m_search->setFill(Lingmo::ui::Theme::current().text.withAlpha(0.055));
        m_search->setPlaceholderColor(Lingmo::ui::ColorId::DisabledText);
        m_search->setGlyphColor(Lingmo::ui::ColorId::DisabledText);
        m_list = addChild<Lingmo::ui::ScrollView>();
        m_list->setName("font-list");
        m_list->setScrollDirections(false, true);
        m_list->setVerticalBarPadding(kListHeaderHeight, 0);
    }

    Lingmo::ui::Label* title() const { return m_title; }
    Lingmo::ui::Label* count() const { return m_count; }
    Lingmo::ui::SearchField* search() const { return m_search; }
    Lingmo::ui::ScrollView* list() const { return m_list; }

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        painter.fillRect(localRect(), theme.background);
        painter.drawVerticalLine(0, 0, geometry().height, theme.text.withAlpha(theme.darkMode ? 0.16 : 0.09));
    }

    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double searchW = std::clamp(rect.width * 0.42, 120.0, 210.0);
        const double titleW = std::max(0.0, rect.width - 34 - (searchW + 16));
        m_title->setGeometry({18, 14, titleW, 22});
        m_count->setGeometry({18, 40, titleW, 16});
        m_search->setGeometry({rect.width - 16 - searchW, 14, searchW, 34});
        m_list->setGeometry({0, kListHeaderHeight, rect.width, std::max(0.0, rect.height - kListHeaderHeight)});
    }

    bool keyPress(const Lingmo::ui::KeyEvent& event) override
    {
        if (event.key == Lingmo::ui::key::Escape && m_search && !m_search->text().empty()) {
            m_search->setText({});
            return true;
        }
        return false;
    }

private:
    Lingmo::ui::Label* m_title;
    Lingmo::ui::Label* m_count;
    Lingmo::ui::SearchField* m_search;
    Lingmo::ui::ScrollView* m_list;
};

// The right column: the selected face set large, a sample and its caption.
class FontPreviewPane : public Lingmo::ui::View
{
public:
    FontPreviewPane()
    {
        setName("font-preview");
        m_titleCjk = addChild<Lingmo::ui::Label>("灵墨操作系统");
        m_titleLatin = addChild<Lingmo::ui::Label>("Lingmo OS");
        m_sampleLatin = addChild<Lingmo::ui::Label>("Aa Bb Cc Dd Ee Ff Gg");
        m_sampleDigits = addChild<Lingmo::ui::Label>("0123456789");
        m_footer = addChild<Lingmo::ui::Label>();
        m_message = addChild<Lingmo::ui::Label>();
        m_infoVersion = addChild<Lingmo::ui::Label>();
        m_infoVendor = addChild<Lingmo::ui::Label>();
        m_infoCopyright = addChild<Lingmo::ui::Label>();
        m_install = addChild<Lingmo::ui::Button>(tr("Install"));
        m_install->setVisible(false);
        m_install->onClicked = [this] {
            if (onInstall)
                onInstall();
        };
        for (Lingmo::ui::Label* title : {m_titleCjk, m_titleLatin}) {
            title->setFontSize(kTitlePixelSize);
            title->setWeight(700);
            title->setElide(Lingmo::ui::Label::Elide::Right);
        }
        for (Lingmo::ui::Label* sample : {m_sampleLatin, m_sampleDigits}) {
            sample->setFontSize(kSamplePixelSize);
            sample->setElide(Lingmo::ui::Label::Elide::Right);
        }
        m_footer->setFontSize(13);
        m_footer->setColor(Lingmo::ui::ColorId::DisabledText);
        m_message->setFontSize(13);
        m_message->setColor(Lingmo::ui::ColorId::DisabledText);
        m_message->setText(tr("Select a font to preview it."));
        m_message->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
        for (Lingmo::ui::Label* info : {m_infoVersion, m_infoVendor, m_infoCopyright}) {
            info->setFontSize(12);
            info->setColor(Lingmo::ui::ColorId::DisabledText);
            info->setElide(Lingmo::ui::Label::Elide::Right);
            info->setVisible(false);
        }
        m_fade.onChanged = [this] {
            for (Lingmo::ui::Label* label : {m_titleCjk, m_titleLatin, m_sampleLatin, m_sampleDigits, m_footer,
                                             m_message, m_infoVersion, m_infoVendor, m_infoCopyright})
                label->setOpacity(m_fade.value());
        };
        m_fade.setImmediate(1);
        setFace(nullptr);
    }

    void setFace(const LibraryFace* face)
    {
        m_face = face;
        const bool has = face != nullptr;
        const bool hasCjk = has && face->hasCjk;
        for (Lingmo::ui::Label* label : {m_titleCjk, m_titleLatin, m_sampleLatin, m_sampleDigits, m_footer})
            label->setVisible(has);
        // A face without the CJK glyphs would draw the headline in a fallback
        // font, which misrepresents it; that line goes away.
        m_titleCjk->setVisible(hasCjk);
        m_message->setVisible(!has);
        m_install->setVisible(has);
        if (has) {
            m_install->setText(face->external ? tr("Install") : tr("Installed"));
            m_install->setEnabled(face->external);
        }
        if (!has) {
            setInfo(nullptr);
            m_fade.setImmediate(1);
            requestLayout();
            requestPaint();
            return;
        }

        const std::string family = face->family;
        for (Lingmo::ui::Label* label : {m_titleCjk, m_titleLatin, m_sampleLatin, m_sampleDigits})
            label->setFontFamily(family);
        m_sampleLatin->setWeight(face->weight);
        m_sampleDigits->setWeight(face->weight);
        m_footer->setText(std::to_string(kTitlePixelSize) + " px  ·  " + family + "  ·  "
                          + displayStyle(face->style));
        m_fade.setImmediate(0.25);
        m_fade.animateTo(1, window(), 200);
        requestLayout();
        requestPaint();
    }

    // The metadata of the loaded file, shown under the sample lines.
    void setInfo(const FaceInfo* info)
    {
        const bool has = info != nullptr;
        m_infoVersion->setText(has ? info->version : std::string());
        m_infoVendor->setText(has ? info->vendor : std::string());
        m_infoCopyright->setText(has ? info->copyright : std::string());
        for (Lingmo::ui::Label* label : {m_infoVersion, m_infoVendor, m_infoCopyright})
            label->setVisible(has && !label->text().empty());
        requestLayout();
        requestPaint();
    }

    std::function<void()> onInstall;

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        painter.fillRect(localRect(), theme.background);
        painter.drawVerticalLine(0, 0, geometry().height, theme.text.withAlpha(theme.darkMode ? 0.16 : 0.09));

        const Lingmo::ui::Color shadow{0, 0, 0, uint8_t(theme.darkMode ? 70 : 22)};
        painter.drawOuterShadow(m_cardRect, 16, 16, shadow, {0, 5});
        painter.fillRoundedRect(m_cardRect, 16, theme.secondBackground);
        painter.strokeRoundedRect(m_cardRect.shrunk({0.5, 0.5, 0.5, 0.5}), 16,
                                  theme.text.withAlpha(theme.darkMode ? 0.10 : 0.06), 1);

        if (!m_face)
            return;
        painter.drawHorizontalLine(m_cardRect.x + 34, m_separatorY,
                                   std::max(0.0, m_cardRect.width - 68),
                                   theme.text.withAlpha(theme.darkMode ? 0.16 : 0.12));
    }

    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_cardRect = {18, 14, std::max(0.0, rect.width - 36), std::max(0.0, rect.height - 32)};
        const double left = m_cardRect.x + 34;
        const double width = std::max(0.0, m_cardRect.width - 68);
        double y = m_cardRect.y + 22;

        for (Lingmo::ui::Label* title : {m_titleCjk, m_titleLatin}) {
            if (!title->isVisible())
                continue;
            const Lingmo::ui::SizeF hint = title->sizeHint();
            title->setGeometry({left, y, width, hint.height});
            y += hint.height + 2;
        }
        m_separatorY = y + 18;
        y = m_separatorY + 30;
        for (Lingmo::ui::Label* sample : {m_sampleLatin, m_sampleDigits}) {
            const Lingmo::ui::SizeF hint = sample->sizeHint();
            sample->setGeometry({left, y, width, hint.height});
            y += hint.height + 2;
        }

        const double footerHeight = std::max(28.0, m_footer->sizeHint().height);
        const double footerY = std::max(0.0, m_cardRect.bottom() - 22 - footerHeight);
        y += 24;
        for (Lingmo::ui::Label* info : {m_infoVersion, m_infoVendor, m_infoCopyright}) {
            if (!info->isVisible())
                continue;
            if (y + 18 > footerY - 12)
                break;
            info->setGeometry({left, y, width, 18});
            y += 22;
        }

        const double installWidth = std::max(78.0, m_install->sizeHint().width);
        m_install->setGeometry(
            {m_cardRect.right() - 24 - installWidth, footerY, installWidth, footerHeight});
        m_footer->setGeometry({left, footerY + (footerHeight - m_footer->sizeHint().height) / 2,
                               std::max(0.0, m_cardRect.right() - 24 - installWidth - 16 - left),
                               m_footer->sizeHint().height});
        const Lingmo::ui::SizeF messageHint = m_message->sizeHint();
        m_message->setGeometry({m_cardRect.x + 24,
                                m_cardRect.y + (m_cardRect.height - messageHint.height) / 2,
                                std::max(0.0, m_cardRect.width - 48), messageHint.height});
    }

private:
    const LibraryFace* m_face = nullptr;
    Lingmo::ui::Label* m_titleCjk;
    Lingmo::ui::Label* m_titleLatin;
    Lingmo::ui::Label* m_sampleLatin;
    Lingmo::ui::Label* m_sampleDigits;
    Lingmo::ui::Label* m_footer;
    Lingmo::ui::Label* m_message;
    Lingmo::ui::Label* m_infoVersion;
    Lingmo::ui::Label* m_infoVendor;
    Lingmo::ui::Label* m_infoCopyright;
    Lingmo::ui::Button* m_install;
    Lingmo::ui::RectF m_cardRect;
    AnimatedValue m_fade;
    double m_separatorY = 0;
};

// The window header's content: the application name at the start, and the
// menu button at the end while the shell does not own the application menu.
class HeaderTools : public Lingmo::ui::View
{
public:
    HeaderTools()
    {
        m_title = addChild<Lingmo::ui::Label>(tr("Font Manager"));
        m_title->setVerticallyCentered(true);
        m_title->setFontSize(15);
        m_title->setWeight(600);
        m_title->setColor(Lingmo::ui::ColorId::Text);
        m_title->setElide(Lingmo::ui::Label::Elide::Right);
        m_menu = addChild<Lingmo::ui::HeaderButton>("menu", 32);
        m_menu->setVisible(false);
        m_menu->onClicked = [this] {
            if (onMenu)
                onMenu();
        };
    }

    std::function<void()> onMenu;
    Lingmo::ui::HeaderButton* menuButton() const { return m_menu; }

    void setMenuVisible(bool visible)
    {
        m_menu->setVisible(visible);
        requestLayout();
    }

protected:
    void layout() override
    {
        const double height = geometry().height;
        double right = geometry().width - 8;
        if (m_menu->isVisible()) {
            m_menu->setGeometry({right - 32, (height - 32) / 2, 32, 32});
            right -= 32 + 6;
        }
        m_title->setGeometry({18, 0, std::max(0.0, right - 18), height});
    }

private:
    Lingmo::ui::Label* m_title;
    Lingmo::ui::HeaderButton* m_menu;
};

// The root: the system header across the top, then the three columns.
class FontRoot : public Lingmo::ui::View
{
public:
    FontRoot(FontWindow& owner, Lingmo::ui::WindowHeader* header)
        : m_owner(owner)
        , m_header(header)
    {
        setName("font-root");
    }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_header->setGeometry({0, 0, rect.width, kHeaderHeight});
        if (Lingmo::ui::Window* surface = window()) {
            const double side = sidebarWidthFor(rect.width);
            surface->setBackgroundBlur({0, 0, side, rect.height}, Lingmo::ui::Theme::current().windowRadius);
        }
        m_owner.layoutContent({0, kHeaderHeight, rect.width, std::max(0.0, rect.height - kHeaderHeight)});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::RectF rect = localRect();
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const double side = sidebarWidthFor(rect.width);
        const double listW = listWidthFor(rect.width);
        const Lingmo::ui::Window* surface = window();
        const bool glass = surface && surface->backgroundGlassAvailable();

        // The header band takes each column's colour so the title bar reads as
        // part of the content rather than a separate strip above it.
        painter.fillRect({side, 0, std::max(0.0, rect.width - side), rect.height}, theme.background);
        const Lingmo::ui::Color sidebar = glass ? theme.secondBackground.withAlpha(theme.darkMode ? 0.55 : 0.62)
                                                : theme.secondBackground;
        painter.fillRect({0, 0, side, rect.height}, sidebar);

        const double divider = theme.darkMode ? 0.16 : 0.09;
        painter.drawVerticalLine(side, 0, rect.height, theme.text.withAlpha(divider));
        painter.drawVerticalLine(side + listW, 0, rect.height, theme.text.withAlpha(divider));
    }

private:
    FontWindow& m_owner;
    Lingmo::ui::WindowHeader* m_header;
};

FontWindow::FontWindow(std::string path)
    : m_initialPath(std::move(path))
    , m_window(std::make_unique<Lingmo::ui::Window>())
{
    m_window->setTitle(tr("Font Manager"));
    m_window->setRestoresSize("fontManager");
    m_window->setMinimumSize({880, 560});
    m_window->resize({1100, 720});

    std::filesystem::create_directories(std::filesystem::path(configPath()).parent_path());
    m_settings = std::make_unique<Lingmo::base::Settings>(configPath());
    for (const std::string& family : m_settings->stringListValue("Favorites/families"))
        m_favorites.insert(family);
    const int64_t category = m_settings->intValue("View/category", int(Category::All));
    if (category >= int(Category::All) && category <= int(Category::Variable))
        m_category = Category(category);
    for (const std::string& family : m_settings->stringListValue("List/collapsed"))
        m_collapsed.insert(family);

    m_toast = std::make_unique<Lingmo::ui::Toast>(m_window.get());
    m_revealTimer = std::make_unique<Lingmo::base::Timer>();
    m_revealTimer->setSingleShot(true);
    m_revealTimer->onTimeout = [this] {
        if (!m_hasSelection || !m_listContent)
            return;
        const auto rect = m_listContent->rectForFace(m_selected);
        if (!rect)
            return;
        // The scroll view sizes its content on the next layout pass, after the
        // content is replaced; retry until that pass has happened.
        if (m_list->contentSize().height < rect->y + rect->height) {
            if (++m_revealAttempts < 30)
                m_revealTimer->start(std::chrono::milliseconds(16));
            return;
        }
        m_list->ensureVisible(*rect);
    };
    m_searchTimer = std::make_unique<Lingmo::base::Timer>();
    m_searchTimer->setSingleShot(true);
    m_searchTimer->onTimeout = [this] { applyFilters(); };
    m_about = std::make_unique<Lingmo::ui::AboutDialog>(m_window.get());
    m_about->setName(tr("Font Manager"));
    m_about->setIconSource("lingmo-font-viewer");
    m_about->setDescription(tr("Browse, preview and install fonts."));

    m_menu = std::make_unique<GlobalMenu>(Lingmo::ui::Application::instance()->sessionBus(), [this](int32_t id) {
        switch (id) {
        case 2:
            addFonts();
            break;
        case 3:
            removeSelected();
            break;
        case 4:
            refresh();
            break;
        case 5:
            Lingmo::ui::Application::instance()->quit();
            break;
        case 6:
            showAbout();
            break;
        case 8:
            installSelected();
            break;
        default:
            if (auto category = categoryForMenuId(id))
                chooseCategory(*category);
            break;
        }
    });

    auto header = std::make_unique<Lingmo::ui::WindowHeader>(kHeaderHeight);
    header->setMinimizeVisible(true);
    header->setMaximizeVisible(true);
    header->setCloseVisible(true);
    header->setButtonMargin(6);
    auto tools = std::make_unique<HeaderTools>();
    m_headerTools = tools.get();
    tools->onMenu = [this] { showMenu(); };
    header->setContentView(std::move(tools));
    m_header = header.get();

    auto root = std::make_unique<FontRoot>(*this, m_header);
    m_root = root.get();
    root->addChild(std::move(header));

    m_sidebar = root->addChild<CategorySidebar>();
    m_sidebar->onCategory = [this](Category category) {
        m_category = category;
        m_sidebar->setCurrentCategory(category);
        saveViewState();
        rebuildCategory();
    };
    m_sidebar->onAdd = [this] { addFonts(); };
    m_sidebar->onRemove = [this] { removeSelected(); };
    m_sidebar->onMenu = [this](Lingmo::ui::View* anchor) { showToolbarMenu(anchor); };

    auto listPane = root->addChild<FontListPane>();
    m_listPane = listPane;
    m_titleLabel = listPane->title();
    m_countLabel = listPane->count();
    m_search = listPane->search();
    m_search->onTextChanged = [this] {
        // Typing filters after a pause, so the list is not rebuilt on every key.
        if (m_searchTimer)
            m_searchTimer->start(std::chrono::milliseconds(140));
        else
            applyFilters();
    };
    m_list = listPane->list();
    m_list->setContentView(std::make_unique<FontListContent>());
    m_listContent = static_cast<FontListContent*>(m_list->contentView());
    m_listContent->setEmptyMessage(tr("Loading fonts…"));

    m_preview = root->addChild<FontPreviewPane>();
    m_preview->onInstall = [this] { installSelected(); };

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

    m_window->onCloseRequested = [this] {
        Lingmo::base::EventLoop::current()->post([this] { Lingmo::ui::Application::instance()->quit(); });
    };

    m_menuSubscription = m_menu->availabilityChanged.connect([this](bool available) {
        if (m_headerTools)
            m_headerTools->setMenuVisible(!available);
    });
    if (m_headerTools)
        m_headerTools->setMenuVisible(!m_menu->available());
    rebuildCategory();
    updateToolbar();
    loadLibrary();
}

FontWindow::~FontWindow() = default;

void FontWindow::openFont(const std::string& path)
{
    if (path.empty())
        return;
    // While the library loads, the file is picked up with it, after the
    // installed faces are in.
    if (m_loading) {
        m_initialPath = path;
        return;
    }

    auto found = std::find_if(m_faces.begin(), m_faces.end(),
                              [&path](const LibraryFace& face) { return face.path == path; });
    if (found == m_faces.end()) {
        auto extra = faceFromFile(path);
        if (!extra) {
            m_toast->show(tr("Could not open the font file."));
            return;
        }
        m_faces.push_back(std::move(*extra));
        m_selected = m_faces.size() - 1;
    } else {
        m_selected = size_t(std::distance(m_faces.begin(), found));
    }
    m_hasSelection = true;
    m_selectedFamily = m_faces[m_selected].family;

    // The opened file is listed under All Fonts; a search would hide it.
    if (m_search && !m_search->text().empty())
        m_search->setText({});
    m_category = Category::All;
    m_sidebar->setCurrentCategory(m_category);
    m_titleLabel->setText(categoryTitle(m_category));
    saveViewState();

    selectFace(m_selected);
    applyFilters();
}

void FontWindow::show()
{
    m_window->show();
}

void FontWindow::showAbout()
{
    m_about->show();
}

void FontWindow::loadLibrary()
{
    m_loading = true;
    m_listContent->setEmptyMessage(tr("Loading fonts…"));
    m_loadJob = Lingmo::base::ThreadPool::global().run(
        []() { return installedFaces(); },
        [this](std::vector<LibraryFace> faces) {
            m_loading = false;
            m_faces = std::move(faces);

            // Favorites of fonts that are gone would linger in the settings.
            if (!m_faces.empty()) {
                std::set<std::string> families;
                for (const LibraryFace& face : m_faces)
                    families.insert(face.family);
                bool changed = false;
                for (auto it = m_favorites.begin(); it != m_favorites.end();) {
                    if (families.contains(*it)) {
                        ++it;
                    } else {
                        it = m_favorites.erase(it);
                        changed = true;
                    }
                }
                if (changed)
                    saveFavorites();
            }

            if (!m_initialPath.empty()) {
                const std::string path = m_initialPath;
                m_initialPath.clear();
                auto found = std::find_if(m_faces.begin(), m_faces.end(),
                                          [&path](const LibraryFace& face) { return face.path == path; });
                if (found == m_faces.end()) {
                    if (auto extra = faceFromFile(path)) {
                        m_faces.push_back(std::move(*extra));
                        m_selected = m_faces.size() - 1;
                    } else {
                        m_toast->show(tr("Could not open the font file."));
                    }
                } else {
                    m_selected = size_t(std::distance(m_faces.begin(), found));
                }
                if (!m_faces.empty()) {
                    m_hasSelection = true;
                    m_selectedFamily = m_faces[m_selected].family;
                }
            }

            if (!m_pendingFamily.empty()) {
                auto found = std::find_if(m_faces.begin(), m_faces.end(), [this](const LibraryFace& face) {
                    return face.family == m_pendingFamily;
                });
                if (found != m_faces.end()) {
                    m_selected = size_t(std::distance(m_faces.begin(), found));
                    m_hasSelection = true;
                    m_selectedFamily = found->family;
                }
                m_pendingFamily.clear();
            }

            if (!m_hasSelection && !m_faces.empty()) {
                // Start on a family that carries both the CJK and Latin samples.
                static const char* const preferred[] = {
                    "PingFang SC",       "Source Han Sans SC", "Noto Sans SC", "Noto Sans CJK SC",
                    "Noto Sans",         "DejaVu Sans",        "Liberation Sans",
                };
                m_selected = 0;
                for (const char* family : preferred) {
                    auto found = std::find_if(m_faces.begin(), m_faces.end(),
                                              [family](const LibraryFace& face) { return face.family == family; });
                    if (found != m_faces.end()) {
                        m_selected = size_t(std::distance(m_faces.begin(), found));
                        break;
                    }
                }
                m_hasSelection = true;
                m_selectedFamily = m_faces[m_selected].family;
            }

            // Load the selected file so the preview shows its real face and
            // metadata, not only its family name.
            if (m_hasSelection && m_selected < m_faces.size())
                selectFace(m_selected);

            rebuildCounts();
            applyFilters();
        });
}

void FontWindow::applyFilters()
{
    m_groups = groupFamilies(m_faces, m_category, m_favorites, m_search ? m_search->text() : std::string());

    bool selectionVisible = false;
    if (m_hasSelection && m_selected < m_faces.size()) {
        for (const FamilyGroup& group : m_groups) {
            if (std::find(group.faces.begin(), group.faces.end(), m_selected) != group.faces.end()) {
                selectionVisible = true;
                break;
            }
        }
    }
    if (!selectionVisible) {
        if (!m_groups.empty() && !m_groups.front().faces.empty()) {
            // The filter hid the selected face; select the first one and load
            // its file so the preview and its metadata follow.
            selectFace(m_groups.front().faces.front());
        } else {
            m_hasSelection = false;
            m_file.reset();
        }
    }

    rebuildList();
    updatePreview();
    updateToolbar();
    rebuildCounts();
}

void FontWindow::rebuildCategory()
{
    m_titleLabel->setText(categoryTitle(m_category));
    m_sidebar->setCurrentCategory(m_category);
    if (m_menu)
        m_menu->setCheckedCategory(menuIdForCategory(m_category));
    applyFilters();
}

void FontWindow::chooseCategory(Category category)
{
    m_category = category;
    rebuildCategory();
}

void FontWindow::rebuildList()
{
    auto content = std::make_unique<FontListContent>();
    if (m_groups.empty()) {
        content->setEmptyMessage(emptyMessage());
    } else {
        for (const FamilyGroup& group : m_groups) {
            const bool expanded = !m_collapsed.contains(group.family);
            auto* family = content->addChild<FamilyRow>(group.family, expanded);
            family->onToggled = [this, name = group.family] {
                if (m_collapsed.contains(name))
                    m_collapsed.erase(name);
                else
                    m_collapsed.insert(name);
                saveViewState();
                Lingmo::base::EventLoop::current()->post([this] { rebuildList(); });
            };
            family->onMoveRequested = [list = content.get(), family](int delta) { list->moveFrom(family, delta); };
            family->onContextMenu = [this, name = group.family](Lingmo::ui::PointF point) {
                m_localMenu = std::make_unique<Lingmo::ui::Menu>();
                const bool favorite = m_favorites.contains(name);
                m_localMenu->addItem(favorite ? tr("Remove from Favorites") : tr("Add to Favorites"),
                                     [this, name] { toggleFavorite(name); });
                m_localMenu->addSeparator();
                m_localMenu->addItem(tr("Expand All"), [this] {
                    m_collapsed.clear();
                    saveViewState();
                    rebuildList();
                });
                m_localMenu->addItem(tr("Collapse All"), [this] {
                    for (const FamilyGroup& entry : m_groups)
                        m_collapsed.insert(entry.family);
                    saveViewState();
                    rebuildList();
                });
                m_localMenu->popup(m_window.get(), point);
            };

            if (!expanded)
                continue;
            for (size_t index : group.faces) {
                const LibraryFace& face = m_faces[index];
                const bool selected = m_hasSelection && index == m_selected;
                auto* style = content->addChild<StyleRow>(displayStyle(face.style), selected, index);
                style->onActivated = [this, index] { selectFace(index); };
                style->onMoveRequested = [list = content.get(), style](int delta) { list->moveFrom(style, delta); };
            }
        }
    }

    m_list->setContentView(std::move(content));
    m_listContent = static_cast<FontListContent*>(m_list->contentView());
    m_listContent->onFaceActivated = [this](size_t index) { selectFace(index); };
    m_list->requestLayout();
    if (!m_listAnimation) {
        m_listAnimation = std::make_unique<Lingmo::ui::Animation>(m_window.get());
        m_listAnimation->setDuration(std::chrono::milliseconds(180));
        m_listAnimation->setEasing(Lingmo::ui::Animation::Easing::OutCubic);
        m_listAnimation->onUpdate = [this](double progress) {
            if (m_list)
                m_list->setOpacity(0.45 + 0.55 * progress);
        };
    }
    m_list->setOpacity(0.45);
    m_listAnimation->stop();
    m_listAnimation->start();
    m_countLabel->setText(std::to_string(familyCount(m_faces, m_category, m_favorites)) + " " + tr("fonts"));
    revealSelection();
}

void FontWindow::revealSelection()
{
    if (!m_revealTimer || !m_hasSelection)
        return;
    m_revealAttempts = 0;
    m_revealTimer->start(std::chrono::milliseconds(1));
}

void FontWindow::rebuildCounts()
{
    m_sidebar->setCounts(familyCount(m_faces, Category::All, m_favorites),
                         familyCount(m_faces, Category::Computer, m_favorites),
                         familyCount(m_faces, Category::User, m_favorites));
}

void FontWindow::selectFace(size_t index)
{
    if (index >= m_faces.size())
        return;
    m_selected = index;
    m_selectedFamily = m_faces[index].family;
    m_hasSelection = true;

    const LibraryFace face = m_faces[index];
    m_file.reset();
    m_loadJob = Lingmo::base::ThreadPool::global().run(
        [face]() -> std::optional<FontFile> {
            std::string error;
            return FontFile::open(face.path, face.index, &error);
        },
        [this, index](std::optional<FontFile> file) {
            if (m_selected != index)
                return;
            m_file = std::move(file);
            m_preview->setInfo(m_file ? &m_file->info() : nullptr);
        });

    updatePreview();
    updateToolbar();
    if (m_listContent)
        m_listContent->setSelectedFace(index);
}

void FontWindow::updatePreview()
{
    const LibraryFace* face = m_hasSelection && m_selected < m_faces.size() ? &m_faces[m_selected] : nullptr;
    m_preview->setFace(face);
    m_preview->setInfo(face && m_file ? &m_file->info() : nullptr);
}

void FontWindow::updateToolbar()
{
    const LibraryFace* face = selectedFace();
    const bool userFace = face && face->user;
    const bool externalFace = face && face->external;
    m_sidebar->setRemoveEnabled(userFace);
    if (m_menu) {
        m_menu->setActionEnabled(GlobalMenu::RemoveAction, userFace);
        m_menu->setActionEnabled(GlobalMenu::InstallAction, externalFace);
    }
}

void FontWindow::toggleFavorite(const std::string& family)
{
    if (m_favorites.contains(family))
        m_favorites.erase(family);
    else
        m_favorites.insert(family);
    saveFavorites();
    rebuildCounts();
    applyFilters();
}

void FontWindow::saveFavorites()
{
    m_settings->setValue("Favorites/families", std::vector<std::string>(m_favorites.begin(), m_favorites.end()));
    m_settings->sync();
}

void FontWindow::saveViewState()
{
    if (!m_settings)
        return;
    m_settings->setValue("View/category", int64_t(m_category));
    m_settings->setValue("List/collapsed", std::vector<std::string>(m_collapsed.begin(), m_collapsed.end()));
    m_settings->sync();
}

void FontWindow::addFonts()
{
    m_chooser = std::make_unique<Lingmo::ui::FileChooser>(m_window.get());
    m_chooser->setMode(Lingmo::ui::FileChooser::Mode::OpenFiles);
    m_chooser->setTitle(tr("Add Fonts"));
    m_chooser->setFilters({Lingmo::ui::FileChooser::Filter{
        tr("Font files"), {"*.ttf", "*.otf", "*.ttc", "*.otc", "*.woff", "*.woff2"}, {}}});
    m_chooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
        int installed = 0;
        std::string lastError;
        for (const std::string& path : paths) {
            std::string error;
            if (installForUser(path, &error) != InstallResult::Failed)
                ++installed;
            else
                lastError = error;
        }
        if (installed > 0) {
            for (const std::string& path : paths) {
                if (auto opened = faceFromFile(path)) {
                    m_pendingFamily = opened->family;
                    break;
                }
            }
            m_category = Category::All;
            m_sidebar->setCurrentCategory(m_category);
            m_titleLabel->setText(categoryTitle(m_category));
            m_toast->show(tr("Fonts installed."));
            refresh();
        } else if (!lastError.empty()) {
            m_toast->show(tr("Could not install the font: ") + lastError);
        }
    };
    m_chooser->open();
}

void FontWindow::installSelected()
{
    const LibraryFace* face = selectedFace();
    if (!face || !face->external) {
        m_toast->show(tr("Open a font file to install it."));
        return;
    }

    const std::string path = face->path;
    const std::string family = face->family;
    std::string error;
    const InstallResult result = installForUser(path, &error);
    if (result == InstallResult::Failed) {
        m_toast->show(tr("Could not install the font: ") + (error.empty() ? tr("unknown error") : error));
        return;
    }

    // Reveal the copy that fontconfig now lists under the user's fonts.
    m_pendingFamily = family;
    m_category = Category::All;
    m_sidebar->setCurrentCategory(m_category);
    m_titleLabel->setText(categoryTitle(m_category));
    m_toast->show(result == InstallResult::AlreadyInstalled ? tr("The font is already installed.")
                                                            : tr("Font installed."));
    refresh();
}

void FontWindow::removeSelected()
{
    const LibraryFace* face = selectedFace();
    if (!face || !face->user)
        return;

    const std::string path = face->path;
    const std::string family = face->family;
    const bool collection = m_file && m_file->info().faceCount > 1;
    const std::string text = collection
        ? Lingmo::I18n::format(tr("Every style in the file for {family} is removed from your fonts. "
                                  "This cannot be undone."),
                               {{"family", family}})
        : Lingmo::I18n::format(tr("{family} is removed from your fonts. This cannot be undone."),
                               {{"family", family}});

    m_confirm = std::make_unique<Lingmo::ui::ConfirmDialog>(m_window.get(), tr("Remove font?"), text);
    m_confirm->setConfirmText(tr("Remove"));
    m_confirm->setDestructive(true);
    m_confirm->onAccepted = [this, path] {
        std::string error;
        if (!removeUserFont(path, &error)) {
            m_toast->show(error.empty() ? tr("Could not remove the font.") : error);
            return;
        }
        m_toast->show(tr("Font removed."));
        refresh();
    };
    m_confirm->show();
}

void FontWindow::refresh()
{
    loadLibrary();
}

void FontWindow::showToolbarMenu(Lingmo::ui::View* anchor)
{
    m_localMenu = std::make_unique<Lingmo::ui::Menu>();
    const LibraryFace* face = selectedFace();
    if (face && face->external)
        m_localMenu->addItem(std::string(tr("Install")) + " " + face->family, [this] { installSelected(); });
    m_localMenu->addItem(tr("Add Fonts…"), [this] { addFonts(); });
    m_localMenu->addItem(tr("Refresh"), [this] { refresh(); });
    m_localMenu->addSeparator();
    m_localMenu->addItem(tr("About Font Manager"), [this] { showAbout(); });
    m_localMenu->addItem(tr("Quit"), [] { Lingmo::ui::Application::instance()->quit(); });
    m_localMenu->popupFor(anchor, 4);
}

void FontWindow::showMenu()
{
    if (m_headerTools && m_headerTools->menuButton()->isVisible())
        showToolbarMenu(m_headerTools->menuButton());
    else
        showToolbarMenu(m_sidebar->removeAnchor());
}

const LibraryFace* FontWindow::selectedFace() const
{
    if (!m_hasSelection || m_selected >= m_faces.size())
        return nullptr;
    return &m_faces[m_selected];
}

std::string FontWindow::emptyMessage() const
{
    if (m_loading)
        return tr("Loading fonts…");
    if (m_search && !m_search->text().empty())
        return tr("No fonts match your search.");
    switch (m_category) {
    case Category::Favorites:
        return tr("No favorite fonts.");
    case Category::Chinese:
        return tr("No Chinese fonts.");
    case Category::Monospaced:
        return tr("No monospaced fonts.");
    case Category::Variable:
        return tr("No variable fonts.");
    case Category::User:
        return tr("No fonts installed for this user.");
    case Category::Computer:
        return tr("No fonts installed for all users.");
    case Category::All:
        break;
    }
    return tr("No fonts found.");
}

void FontWindow::layoutContent(const Lingmo::ui::RectF& area)
{
    const double side = sidebarWidthFor(area.width);
    const double listW = listWidthFor(area.width);
    m_sidebar->setGeometry({area.x, area.y, side, area.height});
    m_listPane->setGeometry({area.x + side, area.y, listW, area.height});
    m_preview->setGeometry(
        {area.x + side + listW, area.y, std::max(0.0, area.width - side - listW), area.height});
}

} // namespace font
