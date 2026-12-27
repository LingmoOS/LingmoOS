// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/view.h"

namespace Lingmo::ui {

class Label;
class ThemeIcon;

// A selectable destination in a navigation sidebar.
class SidebarItem : public View {
public:
  SidebarItem(std::string id, std::string title, std::string icon);

  const std::string &id() const { return m_id; }
  bool isCurrent() const { return m_current; }
  void setCurrent(bool current);
  // Show or hide the coloured tile behind the icon.
  void setIconBackgroundVisible(bool visible);
  // Narrow-window mode: hide the title (surfaced as a tooltip) and centre the
  // icon in the row.
  void setCollapsed(bool collapsed);

  SizeF sizeHint() const override { return {0, 40}; }
  bool acceptsPointer() const override { return true; }
  bool acceptsFocus() const override { return true; }

  std::function<void()> onActivated;
  std::function<void(PointF)> onContextMenu;
  std::function<void(int)> onMoveRequested;

protected:
  void layout() override;
  void paint(Painter &painter) override;
  void hoverChanged() override;
  void pointerPress(const PointerEvent &event) override;
  void pointerRelease(const PointerEvent &event) override;
  bool keyPress(const KeyEvent &event) override;

private:
  std::string m_id;
  ThemeIcon *m_icon;
  Label *m_title;
  bool m_current = false;
  bool m_pressed = false;
  bool m_iconBackgroundVisible = true;
  bool m_collapsed = false;
};

// A simple navigation list. Applications own page routing and provide stable
// IDs; the SDK owns row layout, selection, input and visual states.
class SidebarList : public View {
public:
  struct Entry {
    std::string id;
    std::string title;
    std::string icon;
    // When non-empty, a group heading is rendered above this entry. Entries
    // sharing the same heading are grouped together; only the first entry of a
    // group carries the heading. An empty heading means "same group as above".
    std::string section;
  };

  explicit SidebarList(std::vector<Entry> entries = {});
  void setEntries(std::vector<Entry> entries);
  void setCurrent(const std::string &id);
  const std::string &current() const { return m_current; }
  // The number of selectable rows (group headings excluded).
  int count() const { return int(m_items.size()); }
  RectF itemRect(int index) const;

  // Narrow-window mode: only the icons are shown, their titles hidden, and a
  // group heading collapses to a hairline separator. Tooltips keep the labels
  // discoverable.
  void setCollapsed(bool collapsed);
  bool isCollapsed() const { return m_collapsed; }

  SizeF sizeHint() const override;
  double heightForWidth(double width) const override;
  std::function<void(const std::string &)> onActivated;

protected:
  void layout() override;

private:
  struct Row {
    bool heading = false;
    View *view = nullptr; // SectionHeading when heading, else the SidebarItem.
    SidebarItem *item = nullptr;
  };

  void rebuild();
  void moveFocus(int index, int delta);

  std::vector<Entry> m_entries;
  std::vector<SidebarItem *> m_items;
  std::vector<Row> m_rows;
  std::string m_current;
  bool m_collapsed = false;
};

} // namespace Lingmo::ui
