// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/signal.h"
#include "globalmenu.h"
#include "ui/about_dialog.h"
#include "ui/menu.h"
#include "ui/window.h"

#include <memory>
#include <vector>

namespace Registry {

class RegistryView;

class RegistryWindow
{
public:
    RegistryWindow();
    ~RegistryWindow();

    void show();
    Lingmo::ui::Window& window() { return m_window; }

    std::vector<GlobalMenu::Entry> menuEntries();
    void showMenu(Lingmo::ui::View* anchor);
    void showAbout();
    void updateMenus();

private:
    Lingmo::ui::Window m_window;
    RegistryView* m_view = nullptr;
    std::unique_ptr<Lingmo::ui::AboutDialog> m_about;
    std::unique_ptr<Lingmo::ui::Menu> m_localMenu;
    std::unique_ptr<GlobalMenu> m_globalMenu;
    Lingmo::Base::Subscription m_menuAvailability;
    Lingmo::Base::Subscription m_language;
};

} // namespace Registry
