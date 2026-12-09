// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Publishes a window's views on the AT-SPI accessibility bus, so a screen
// reader such as Orca can read and drive them. The tree, roles and names come
// from ui/accessibility.h; this file only speaks the D-Bus protocol.

#pragma once

#include <memory>
#include <string>

namespace Lingmo::base {
class EventLoop;
}

namespace Lingmo::base::dbus {
class Connection;
}

namespace Lingmo::ui {

class View;
class Window;

// The process's accessibility bridge. A GUI application gets one the first
// time a toplevel window is shown; it finds the accessibility bus through
// org.a11y.Bus on the session bus, registers with the AT-SPI registry and
// exports the windows' views as org.a11y.atspi.Accessible objects. When there
// is no accessibility bus, it does nothing.
class AccessibilityBridge
{
public:
    // Starts publishing `window`, creating the process's bridge on first use.
    static void addWindow(Window* window);
    static void removeWindow(Window* window);
    // The bridge of the calling thread's loop, or null.
    static AccessibilityBridge* instance();

    // A bridge that publishes on `connection`, which must be on the
    // accessibility bus; the bridge keeps it. For a client that finds the bus
    // itself, and for tests.
    AccessibilityBridge(std::unique_ptr<base::dbus::Connection> connection, base::EventLoop& loop);
    ~AccessibilityBridge();

    AccessibilityBridge(const AccessibilityBridge&) = delete;
    AccessibilityBridge& operator=(const AccessibilityBridge&) = delete;

    void add(Window* window);
    void remove(Window* window);
    // Brings the exported tree up to date after views were added or removed.
    // A client asking for children does this too.
    void refresh();
    // The bus name that object references carry.
    std::string busName() const;
    // Whether the accessibility registry took the application in.
    bool isRegistered() const;

private:
    struct Private;
    std::shared_ptr<Private> d;
};

} // namespace Lingmo::ui
