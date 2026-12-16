// Copyright 2026 Jordi Gomez <gnugomez@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef LINGMO_SHELL_GLASS_PRESENCE_H_
#define LINGMO_SHELL_GLASS_PRESENCE_H_

#include <cstdint>
#include <functional>
#include <memory>

#include "core/look.h"
#include "render/glass.h"
#include "ui/geometry.h"

namespace Lingmo::ui {
class Animation;
class Window;
}

namespace Lingmo::Shell {

// Glass coming and going, from none (0) to whole (1), as a look's presence
// has it: the blur behind switches at once, and the rest follows a spring.
struct GlassPresence {
    // How far a critically damped spring has gone, 0 to 1, `seconds` in.
    static double spring(double seconds, double stiffness);
    // The same `share` of the way through the spring's time, scaled so that it
    // ends arrived.
    static double progress(const PresenceSpring &spring, double share);

    double value = 1;
    bool opening = true;

    bool isWhole() const { return value >= 1; }

    // At once: coming, the glass rises on a blurred backdrop; going, it leaves
    // over a sharp one.
    double blur() const;
    // The lip: its width, and its bend.
    double lens(const PresenceStyle &style) const;
    // The fill: tint and saturation.
    double tint(const PresenceStyle &style) const;
    // The edge lines.
    double rim(const PresenceStyle &style) const;
    // The whole glass, which drops only as the last of it goes.
    double glassOpacity() const;
    double contentOpacity() const;
    // The shadow the window casts, which comes and goes with the content.
    double shadowOpacity() const;
    // The content's swell and rise, about its centre.
    ui::Transform contentTransform(const PresenceStyle &style) const;
};

// A surface's glass at `presence`; `radius` is its corner's, which a lip
// with no width of its own follows.
render::GlassParams presentSurface(render::GlassParams surface, double radius, const PresenceStyle &style,
                                   const GlassPresence &presence);

// Drives a GlassPresence on a window's frames. It never owns the window.
class GlassPresenceAnimator
{
public:
    explicit GlassPresenceAnimator(std::function<void()> changed);
    ~GlassPresenceAnimator();

    GlassPresenceAnimator(const GlassPresenceAnimator &) = delete;
    GlassPresenceAnimator &operator=(const GlassPresenceAnimator &) = delete;

    // In from wherever it is.
    void show(ui::Window *window, const PresenceSpring &spring);
    // Out from wherever it is; `gone` is then called from the main loop.
    void hide(ui::Window *window, const PresenceSpring &spring, std::function<void()> gone);
    // Still, at none or whole.
    void setNone();
    void setWhole();

    const GlassPresence &state() const { return m_state; }
    bool isHiding() const { return m_hiding; }

private:
    void run(ui::Window *window, const PresenceSpring &spring, std::function<double(double)> valueAt);
    void stop(const GlassPresence &state);
    void set(double value, bool opening);

    std::function<void()> m_changed;
    std::unique_ptr<ui::Animation> m_animation;
    GlassPresence m_state;
    bool m_showing = false;
    bool m_hiding = false;
    // Bumped by each show, hide and stop, so a stale `gone` does nothing.
    uint64_t m_generation = 0;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace Lingmo::Shell

#endif // LINGMO_SHELL_GLASS_PRESENCE_H_
