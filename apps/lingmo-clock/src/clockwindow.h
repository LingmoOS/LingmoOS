// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "base/signal.h"
#include "clockstore.h"
#include "ui/window.h"
#include <memory>
namespace Lingmo::base::dbus {
class Connection;
}
namespace Lingmo::ui {
class View;
class AboutDialog;
}
namespace Clock {
class ClockWindow {
  public:
    explicit ClockWindow(std::string storePath = {}, Lingmo::base::dbus::Connection* menuBus = nullptr);
    ~ClockWindow();
    void show();
    void showAbout();
    void openPage(const std::string& id);
    void setAnalogStopwatch(bool analog);
    Lingmo::ui::Window& window() {
        return m_window;
    }

  private:
    Clock::Store m_store;
    std::unique_ptr<class GlobalMenu> m_menu;
    std::unique_ptr<Lingmo::ui::AboutDialog> m_about;
    Lingmo::ui::Window m_window;
    Lingmo::ui::View* m_root = nullptr;
};
} // namespace Clock
