// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>

namespace Lingmo::ui {

class Painter;
class Window;
struct RectF;

// Draws a switch with lingmo-graphics' CSS reference control. The renderer
// is only created when the theme can be loaded and parsed; otherwise create()
// returns null and the caller keeps its native painting.
class SwitchCssRenderer
{
public:
    static std::unique_ptr<SwitchCssRenderer> create();

    SwitchCssRenderer();
    ~SwitchCssRenderer();

    SwitchCssRenderer(const SwitchCssRenderer&) = delete;
    SwitchCssRenderer& operator=(const SwitchCssRenderer&) = delete;

    // Names understood by lingmo-graphics' iconFromName(). Empty clears it.
    void setIcon(const char* icon, const char* checked);

    // Returns false when there is nothing to draw, so the caller can fall
    // back to its own painting.
    bool paint(Painter& painter, const RectF& rect, bool checked, bool hovered, bool pressed,
               bool enabled, Window* window, const std::function<void()>& invalidate);

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace Lingmo::ui
