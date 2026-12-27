// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The disk manager window: a sidebar of drives on the left, and a card-based
// overview on the right — a hero card for the selected disk (capacity and
// usage), a list of disk rows, and a health status card, backed by UDisks2
// through Lingmo::Files::VolumeManager.

#pragma once

#include "diskmodel.h"

#include "base/signal.h"
#include "ui/geometry.h"

#include <memory>
#include <string>

namespace Lingmo::ui {
class Window;
class View;
class Label;
class Button;
class HeaderButton;
class Menu;
class ScrollView;
class WindowHeader;
class AboutDialog;
}

namespace Lingmo::Files {
class VolumeManager;
}

namespace disk {

class DiskSidebar;

class DiskManagerWindow
{
public:
    DiskManagerWindow();
    ~DiskManagerWindow();

    DiskManagerWindow(const DiskManagerWindow&) = delete;
    DiskManagerWindow& operator=(const DiskManagerWindow&) = delete;

    void show();
    void showAbout();

    Lingmo::ui::Window& window() const { return *m_window; }

    // Injects a disk list for the headless preview, where UDisks2 is absent.
    void setDisksForTesting(std::vector<Disk> disks) { m_model->setDisksForTesting(std::move(disks)); }

    // Lays the content area out (called by the root view).
    void layoutContent(const Lingmo::ui::RectF& area);

private:
    void selectDisk(const std::string& id);
    void rebuildSidebar();
    void refreshDetail();
    void showMenu();

    std::unique_ptr<Lingmo::Files::VolumeManager> m_volumes;
    std::unique_ptr<DiskModel> m_model;
    std::string m_current;

    std::unique_ptr<Lingmo::ui::Window> m_window;
    Lingmo::ui::View* m_root = nullptr;
    DiskSidebar* m_sidebar = nullptr;
    Lingmo::ui::Label* m_appTitle = nullptr;
    Lingmo::ui::Label* m_pageTitle = nullptr;
    Lingmo::ui::WindowHeader* m_header = nullptr;
    Lingmo::ui::HeaderButton* m_menuButton = nullptr;

    // The scrollable content area holding the cards.
    Lingmo::ui::ScrollView* m_detail = nullptr;

    std::unique_ptr<Lingmo::ui::Menu> m_localMenu;
    std::unique_ptr<Lingmo::ui::AboutDialog> m_about;
    std::unique_ptr<class GlobalMenu> m_menu;
    Lingmo::base::Subscription m_menuSubscription;
    Lingmo::base::Subscription m_modelSubscription;
};

} // namespace disk
