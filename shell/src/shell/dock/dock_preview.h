// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once


#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/geometry.h"
#include "shell/dock/dock_model.h"
#include "ui/bitmap.h"
#include "ui/geometry.h"

namespace Lingmo::ui {
class Window;
} // namespace Lingmo::UI

namespace Lingmo::Shell {

class DockWindow;
class Shell;
class ScreenGrabber;

// The windows behind a dock icon, one row each: a picture, its title, and a
// click that brings that window forward. It replaces the tooltip when an
// application has more than one window, so a group is told apart and reached
// without opening its menu.
class DockPreview
{
public:
    DockPreview(DockWindow *dock, Shell *shell);
    ~DockPreview();

    void setGrabber(ScreenGrabber *grabber) { m_grabber = grabber; }

    // `target` is the icon's centre in the dock window's coordinates.
    void show(const std::string &key, std::vector<DockModel::WindowInfo> windows,
              const base::PointF &target);
    void hide();
    bool isShown() const;

    // The pointer is on the popup, so the dock must keep it up while it moves
    // from the icon to the rows.
    bool containsPointer() const { return m_pointerInside; }
    std::function<void()> pointerEntered;
    std::function<void()> pointerLeft;
    std::function<void()> activated;

private:
    class Root;
    class Row;

    void rowClicked(Row *row);
    Row *rowAt(const ui::PointF &position) const;
    void requestPicture(Row *row);

    DockWindow *m_dock;
    Shell *m_shell;
    ScreenGrabber *m_grabber = nullptr;
    std::unique_ptr<ui::Window> m_window;
    Root *m_root = nullptr;
    std::vector<Row *> m_rows;
    std::string m_key;
    uint64_t m_generation = 0;
    bool m_pointerInside = false;
    // The last picture taken of a window, kept for a second so moving between
    // icons does not ask the compositor twice.
    struct Picture
    {
        ui::Bitmap image;
        std::chrono::steady_clock::time_point taken;
    };
    std::map<uint64_t, Picture> m_pictures;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace Lingmo::Shell
