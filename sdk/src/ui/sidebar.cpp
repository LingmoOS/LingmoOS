// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/sidebar.h"

#include <algorithm>
#include <utility>

#include "ui/color_provider.h"
#include "ui/glass_surface.h"
#include "ui/icon.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace Lingmo::ui {

static constexpr double kSidebarInset = 8;
static constexpr double kSidebarRowHeight = 40;
static constexpr double kSidebarRowSpacing = 2;
static constexpr double kIconTile = 24;
static constexpr double kSectionSpacing = 8;
static constexpr double kSectionHeight = 24;

// A group heading above a run of entries. Non-interactive; shows a short,
// dimmed, uppercase caption. In collapsed mode it becomes a hairline only.
class SectionHeading : public View {
public:
  explicit SectionHeading(std::string title)
      : m_title(addChild<Label>(std::move(title))) {
    m_title->setFontSize(Theme::current().smallFontSize());
    m_title->setWeight(600);
    m_title->setColor(ColorId::DisabledText);
    m_title->setLetterSpacing(0.5);
    m_title->setElide(Label::Elide::Right);
    m_title->setVerticallyCentered(true);
    setTracksHover(false);
  }

  void setCollapsed(bool collapsed) {
    m_title->setVisible(!collapsed);
    requestLayout();
  }

  SizeF sizeHint() const override { return {0, kSectionHeight}; }

protected:
  void layout() override {
    m_title->setGeometry({kSidebarInset + 4, 0,
                          std::max(0.0, geometry().width - kSidebarInset - 4),
                          geometry().height});
  }

  void paint(Painter &painter) override {
    if (!m_title->isVisible()) {
      // Collapsed: a hairline separator across the row's middle.
      const Theme &theme = Theme::current();
      painter.fillRect({kSidebarInset + kIconTile / 2 + 2,
                        geometry().height / 2 - 0.5,
                        std::max(0.0, geometry().width - kSidebarInset - kIconTile / 2 - 4),
                        1},
                       theme.text.withAlpha(theme.darkMode ? 0.12 : 0.10));
    }
  }

private:
  Label *m_title;
};

SidebarItem::SidebarItem(std::string id, std::string title, std::string icon)
    : m_id(std::move(id)), m_icon(addChild<ThemeIcon>(std::move(icon), 16)),
      m_title(addChild<Label>(std::move(title))) {
  m_icon->setColor(ColorId::HighlightedText);
  m_title->setFontSize(Theme::current().fontSize());
  m_title->setVerticallyCentered(true);
  setName("sidebar:" + m_id);
  setTracksHover(true);
  setCursorShape(CursorShape::Pointer);
  setToolTip(m_title->text());
}

void SidebarItem::setCollapsed(bool collapsed) {
  if (collapsed == m_collapsed)
    return;
  m_collapsed = collapsed;
  m_title->setVisible(!collapsed);
  // The tooltip stands in for the hidden label; clear it when the title is
  // back in view (matches how apps use this control).
  setToolTip(collapsed ? m_title->text() : std::string{});
  requestLayout();
}

void SidebarItem::setCurrent(bool current) {
  if (current == m_current)
    return;
  m_current = current;
  m_title->setColor(m_current ? ColorId::HighlightedText : ColorId::Text);
  if (!m_iconBackgroundVisible)
    m_icon->setColor(m_current ? ColorId::HighlightedText : ColorId::Text);
  requestPaint();
}

void SidebarItem::setIconBackgroundVisible(bool visible) {
  if (visible == m_iconBackgroundVisible)
    return;
  m_iconBackgroundVisible = visible;
  m_icon->setColor(visible || m_current ? ColorId::HighlightedText : ColorId::Text);
  requestPaint();
}

void SidebarItem::layout() {
  const double iconX = (kSidebarRowHeight - kIconTile) / 2;
  m_icon->setGeometry(
      {iconX + (kIconTile - 16) / 2, (geometry().height - 16) / 2, 16, 16});
  m_title->setColor(m_current ? ColorId::HighlightedText : ColorId::Text);
  if (m_collapsed) {
    // Icon centred in the row; the title is hidden and surfaced as a tooltip.
    m_title->setGeometry({});
  } else {
    m_title->setGeometry({kSidebarRowHeight, 0,
                          std::max(0.0, geometry().width - kSidebarRowHeight - 8),
                          geometry().height});
  }
}

void SidebarItem::paint(Painter &painter) {
  const Theme &theme = Theme::current();
  if (m_current || isHovered() || m_pressed) {
    const Color fill =
        m_pressed   ? color(ColorId::ItemPressed)
        : m_current ? theme.highlight
                    : theme.text.withAlpha(theme.darkMode ? 0.065 : 0.05);
    if (theme.controlStyle == 1 && (m_current || m_pressed)) {
        // Liquid Glass: lift the selected/active row with a shadow and a
        // normal-driven rim, the same light as every other raised surface.
        painter.drawOuterShadow(localRect(), theme.mediumRadius, 5,
                                theme.darkMode ? Color{0, 0, 0, 55} : Color{0, 0, 0, 20},
                                {0, 1.0}, Corners::Circular);
        paintLitPlate(painter, localRect(), theme.mediumRadius, Corners::Circular, fill, 0.5);
    } else {
        painter.drawSmoothRectangle(localRect(), theme.mediumRadius, fill);
    }
  }
  if (m_iconBackgroundVisible) {
    painter.fillRoundedRect({(kSidebarRowHeight - kIconTile) / 2,
                             (geometry().height - kIconTile) / 2, kIconTile,
                             kIconTile},
                            6, theme.highlight);
  }
  if (hasVisibleFocus())
    painter.strokeRoundedRect(localRect().shrunk({1, 1, 1, 1}),
                              theme.mediumRadius, theme.highlight, 2);
}

void SidebarItem::hoverChanged() { requestPaint(); }

void SidebarItem::pointerPress(const PointerEvent &event) {
  if (event.button != MouseButton::Left)
    return;
  m_pressed = true;
  requestPaint();
}

void SidebarItem::pointerRelease(const PointerEvent &event) {
  if (event.button == MouseButton::Right && localRect().contains(event.position)) {
    if (onContextMenu)
      onContextMenu(event.position);
    return;
  }
  if (!m_pressed)
    return;
  m_pressed = false;
  requestPaint();
  if (event.button == MouseButton::Left &&
      localRect().contains(event.position) && onActivated)
    onActivated();
}

bool SidebarItem::keyPress(const KeyEvent &event) {
  if (event.key == key::Return || event.key == key::KeypadEnter ||
      event.key == key::Space) {
    if (onActivated)
      onActivated();
    return true;
  }
  if ((event.key == key::Up || event.key == key::Down) && onMoveRequested) {
    onMoveRequested(event.key == key::Up ? -1 : 1);
    return true;
  }
  return false;
}

SidebarList::SidebarList(std::vector<Entry> entries)
    : m_entries(std::move(entries)) {
  rebuild();
}

void SidebarList::setEntries(std::vector<Entry> entries) {
  m_entries = std::move(entries);
  rebuild();
}

void SidebarList::rebuild() {
  while (!children().empty())
    takeChild(children().front().get());
  m_items.clear();
  m_rows.clear();

  // Group entries by their section heading. A non-empty `section` starts a new
  // group; an empty one continues the group above it (or none, at the top).
  // Entries are copied, not moved, so a later collapse toggle can rebuild again
  // from the same data.
  std::string currentSection;
  bool sectionOpen = false; // A heading was emitted for the current group.
  for (const auto &entry : m_entries) {
    if (!entry.section.empty()) {
      currentSection = entry.section;
      sectionOpen = false;
    }
    if (!currentSection.empty() && !sectionOpen) {
      auto *heading = addChild<SectionHeading>(currentSection);
      heading->setCollapsed(m_collapsed);
      m_rows.push_back(Row{true, heading, nullptr});
      sectionOpen = true;
    }
    auto *item = addChild<SidebarItem>(entry.id, entry.title, entry.icon);
    item->setCollapsed(m_collapsed);
    item->onActivated = [this, id = item->id()] {
      setCurrent(id);
      if (onActivated)
        onActivated(id);
    };
    item->onMoveRequested = [this, index = int(m_items.size())](int delta) {
      moveFocus(index, delta);
    };
    m_items.push_back(item);
    m_rows.push_back(Row{false, item, item});
  }
  setCurrent(m_current);
  requestLayout();
}

void SidebarList::setCollapsed(bool collapsed) {
  if (collapsed == m_collapsed)
    return;
  m_collapsed = collapsed;
  // Rebuild carries the flag into every heading and item uniformly. Entries are
  // still intact, so this is a cheap, correct way to toggle every row's state.
  rebuild();
}

void SidebarList::setCurrent(const std::string &id) {
  m_current = id;
  for (auto *item : m_items)
    item->setCurrent(item->id() == id);
}

RectF SidebarList::itemRect(int index) const {
  return index >= 0 && index < int(m_items.size())
             ? m_items[size_t(index)]->geometry()
             : RectF{};
}

SizeF SidebarList::sizeHint() const {
  return {0, heightForWidth(geometry().width)};
}

double SidebarList::heightForWidth(double) const {
  double height = 2 * kSidebarInset;
  for (const auto &row : m_rows)
    height += row.heading ? kSectionSpacing + kSectionHeight
                          : kSidebarRowHeight + kSidebarRowSpacing;
  return height;
}

void SidebarList::layout() {
  double y = kSidebarInset;
  for (const auto &row : m_rows) {
    if (row.heading) {
      y += kSectionSpacing;
      row.view->setGeometry(
          {kSidebarInset, y,
           std::max(0.0, geometry().width - 2 * kSidebarInset), kSectionHeight});
      y += kSectionHeight;
      continue;
    }
    row.item->setGeometry({kSidebarInset, y,
                           std::max(0.0, geometry().width - 2 * kSidebarInset),
                           kSidebarRowHeight});
    y += kSidebarRowHeight + kSidebarRowSpacing;
  }
}

void SidebarList::moveFocus(int index, int delta) {
  if (m_items.empty())
    return;
  const int next = std::clamp(index + delta, 0, int(m_items.size()) - 1);
  m_items[size_t(next)]->setFocus(FocusReason::Keyboard);
}

} // namespace Lingmo::ui
