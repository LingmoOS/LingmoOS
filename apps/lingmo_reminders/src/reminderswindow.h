// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <string>

#include "globalmenu.h"
#include "reminderstore.h"
#include "ui/geometry.h"

namespace Lingmo::ui {
class AboutDialog;
class ConfirmDialog;
class DialogWindow;
class FileChooser;
class Menu;
class Toast;
class View;
class Window;
}

namespace Reminders {

class Root;
class SidebarView;
class DetailView;
class HeaderBar;
class NoticeService;

// The reminder lists and their items, in one window: the smart cards and the
// lists down the side, the chosen list's sections on the right.
class RemindersWindow
{
public:
    // `bus` carries the application menu; the session's own unless given, as
    // a test gives one over a private registrar.
    explicit RemindersWindow(Lingmo::base::dbus::Connection* bus = nullptr);
    ~RemindersWindow();

    void show();
    Lingmo::ui::Window& window();
    Store& store() { return *m_store; }

    // The menu the session's bar shows, and the commands it offers. The
    // compact title bar draws the same entries when no bar has claimed it.
    std::vector<GlobalMenu::Entry> menuEntries();
    bool menuAvailable() const;
    void openFallbackMenu(Lingmo::ui::View* anchor);
    void showAbout();

    // A destructive edit can be taken back from the toast it leaves, or from
    // the menu while the page is still as it was.
    bool canUndo() const { return !m_undoJson.empty(); }
    void undo();

    void exportReminders();
    void importReminders();
    // Asks for a date of its own instead of the toolbar's four.
    void showDueDateDialog(const std::string& listId, int section, int item);
    void confirmDeleteList(const std::string& id);

    // What the right pane shows.
    enum class Mode {
        List,
        Smart,
    };
    Mode mode() const { return m_mode; }
    const std::string& listId() const { return m_listId; }
    Smart smart() const { return m_smart; }
    const std::string& search() const { return m_search; }
    bool hideCompleted() const { return m_hideCompleted; }

    void selectList(const std::string& id);
    void selectSmart(Smart smart);
    void setSearch(const std::string& text);
    void clearSearch();
    void toggleHideCompleted();

    // How the page orders its sections. The order is a view setting, so it is
    // not written to the store.
    enum class Sort {
        Manual,
        Title,
        Due,
    };
    Sort sort() const { return m_sort; }
    void setSort(Sort sort);

    // The sidebar's width, in logical pixels, as the splitter left it. The
    // narrowest it goes is one card across, which is where the cards stop
    // being a grid.
    double sidebarWidth() const;
    // Clamped to what the window has room for; the store keeps the choice.
    void setSidebarWidth(double width);
    void saveSidebarWidth();
    static constexpr double kSidebarMinWidth = 180;
    static constexpr double kSidebarDefaultWidth = 392;

    // Edits the store, then refreshes both panes.
    void toggleItem(const std::string& listId, int section, int item);
    void toggleFlag(const std::string& listId, int section, int item);
    void setDue(const std::string& listId, int section, int item, const std::string& due);
    void setRepeat(const std::string& listId, int section, int item, Repeat repeat);
    void assignItem(const std::string& listId, int section, int item, const std::string& name);
    void addItem(const std::string& listId, const std::string& section);
    // The plus in the toolbar: a new reminder in what the page shows.
    void addItemToCurrent();
    void renameItem(const std::string& listId, int section, int item, const std::string& title);
    void removeItem(const std::string& listId, int section, int item);
    void moveItem(const std::string& listId, int section, int item, const std::string& toListId);
    void renameSection(const std::string& listId, const std::string& from, const std::string& to);
    // Drops a section, after a confirmation, with everything inside it.
    void deleteSection(const std::string& listId, const std::string& name);
    void clearCompleted();

    // Lists: a new one, a rename, or removing one with everything in it.
    void createList();
    void renameList(const std::string& id, const std::string& name);
    void deleteList(const std::string& id);
    // Appends an empty section and opens it for a name.
    void addSection(const std::string& listId);
    // Swaps the list with its neighbour in the sidebar.
    void moveList(const std::string& id, int delta);

    // The page as plain text, for the share button.
    std::string pageAsText() const;
    // Rebuilds both panes from the store.
    void refresh();
    // The same, once the current event has been delivered: a row may be in the
    // middle of its own input handling when it asks for it.
    void scheduleRefresh();

    const Item* itemAt(const std::string& listId, int section, int item) const;

    // The title and accent of whatever the right pane is showing.
    std::string heading() const;
    Lingmo::ui::Color accent() const;

private:
    friend class Root;
    friend class SidebarView;
    friend class DetailView;

    // Announcing what comes due, unless the background copy of the app is
    // already doing it.
    void startNotices();

    // Keeps the page as it is now, to be put back by undo().
    void pushUndo(const std::string& message);
    // A message at the foot of the window, with Undo while an edit can be
    // taken back.
    void showToast(const std::string& message);
    void refreshMenus();

    std::unique_ptr<Lingmo::ui::Window> m_window;
    std::unique_ptr<Store> m_store;
    std::unique_ptr<NoticeService> m_notices;
    std::unique_ptr<GlobalMenu> m_globalMenu;
    Lingmo::base::Subscription m_menuAvailability;
    std::unique_ptr<Lingmo::ui::AboutDialog> m_about;
    std::unique_ptr<Lingmo::ui::Toast> m_toast;
    std::unique_ptr<Lingmo::ui::FileChooser> m_fileChooser;
    std::unique_ptr<Lingmo::ui::DialogWindow> m_dueDialog;
    std::unique_ptr<Lingmo::ui::ConfirmDialog> m_confirm;
    std::unique_ptr<Lingmo::ui::Menu> m_localMenu;
    // The page as it was before the last destructive edit, the list that was
    // open, and what to say when it is taken back.
    std::string m_undoJson;
    std::string m_undoListId;
    std::string m_undoMessage;
    Root* m_root = nullptr;
    SidebarView* m_sidebar = nullptr;
    DetailView* m_detail = nullptr;
    HeaderBar* m_headerBar = nullptr;

    Mode m_mode = Mode::List;
    std::string m_listId;
    Smart m_smart = Smart::Today;
    std::string m_search;
    bool m_hideCompleted = false;
    Sort m_sort = Sort::Manual;
    double m_sidebarWidth = kSidebarDefaultWidth;
};

} // namespace Reminders
