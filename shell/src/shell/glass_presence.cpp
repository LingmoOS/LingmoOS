// Copyright 2026 Jordi Gomez <gnugomez@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/glass_presence.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "base/event_loop.h"
#include "core/main_loop.h"
#include "scene/motion.h"
#include "ui/animation.h"

namespace Lingmo::Shell {

// The share of the way under which the going glass fades, so the last of it
// does not cut out.
static constexpr double kLastOfGoing = 0.04;

double GlassPresence::spring(double seconds, double stiffness)
{
    const double x = std::max(0.0, seconds) * stiffness;
    return 1 - (1 + x) * std::exp(-x);
}

double GlassPresence::progress(const PresenceSpring &spring, double share)
{
    const double seconds = spring.duration / 1000;
    const double end = GlassPresence::spring(seconds, spring.stiffness);
    if (share >= 1 || end <= 0)
        return 1;
    return std::min(1.0, GlassPresence::spring(share * seconds, spring.stiffness) / end);
}

double GlassPresence::blur() const
{
    return opening ? (value > 0 ? 1 : 0) : (value >= 1 ? 1 : 0);
}

double GlassPresence::lens(const PresenceStyle &style) const
{
    return std::pow(value, style.lens);
}

double GlassPresence::tint(const PresenceStyle &style) const
{
    return std::pow(value, style.tint);
}

double GlassPresence::rim(const PresenceStyle &style) const
{
    return std::pow(value, opening ? style.rimOpen : style.rimClose);
}

double GlassPresence::glassOpacity() const
{
    return opening ? (value > 0 ? 1 : 0) : std::clamp(value / kLastOfGoing, 0.0, 1.0);
}

double GlassPresence::contentOpacity() const
{
    return value;
}

double GlassPresence::shadowOpacity() const
{
    return value;
}

ui::Transform GlassPresence::contentTransform(const PresenceStyle &style) const
{
    return {{0, -style.rise * (1 - value)}, 1 + style.swell * (1 - value)};
}

// The lip, the fill and the rim of `glass` at `presence`.
static void presentMaterial(render::GlassParams &glass, double radius, const PresenceStyle &style,
                            const GlassPresence &presence)
{
    // The lip narrows faster than its bend weakens, so it thins to a line
    // rather than flattening. No width would mean the corner's again, so it
    // stops at a pixel.
    const float lens = float(presence.lens(style));
    const float bevel = glass.bevel > 0 ? glass.bevel : float(radius);
    glass.bevel = std::max(1.0f, bevel * lens);
    glass.depth *= lens;
    glass.displacement *= std::sqrt(lens);
    const float tint = float(presence.tint(style));
    glass.saturation = 1 + (glass.saturation - 1) * tint;
    glass.tintAlpha *= tint;
    glass.rim *= float(presence.rim(style));
}

render::GlassParams presentSurface(render::GlassParams surface, double radius, const PresenceStyle &style,
                                   const GlassPresence &presence)
{
    if (presence.isWhole())
        return surface;
    surface.blurSigma *= float(presence.blur());
    presentMaterial(surface, radius, style, presence);
    surface.opacity *= float(presence.glassOpacity());
    return surface;
}

GlassPresenceAnimator::GlassPresenceAnimator(std::function<void()> changed)
    : m_changed(std::move(changed))
{
}

GlassPresenceAnimator::~GlassPresenceAnimator()
{
    *m_alive = false;
}

// The spring runs on its own clock; the animation only paces the frames.
void GlassPresenceAnimator::run(ui::Window *window, const PresenceSpring &spring,
                                std::function<double(double)> valueAt)
{
    const bool opening = m_showing;
    m_animation = std::make_unique<ui::Animation>(window);
    m_animation->setDuration(std::chrono::milliseconds(
            std::max<int64_t>(1, std::llround(spring.duration * scene::motion::durationScale()))));
    m_animation->setEasing(ui::Animation::Easing::Linear);
    m_animation->onUpdate = [this, spring, opening, valueAt = std::move(valueAt)](double share) {
        set(valueAt(GlassPresence::progress(spring, share)), opening);
    };
}

void GlassPresenceAnimator::show(ui::Window *window, const PresenceSpring &spring)
{
    if (m_showing || (!m_hiding && m_state.isWhole()))
        return;
    const double from = m_state.value;
    ++m_generation;
    m_hiding = false;
    m_showing = true;
    set(from, true);
    run(window, spring, [from](double gone) { return from + (1 - from) * gone; });
    m_animation->onFinished = [this] { m_showing = false; };
    m_animation->start();
}

void GlassPresenceAnimator::hide(ui::Window *window, const PresenceSpring &spring, std::function<void()> gone)
{
    if (m_hiding)
        return;
    m_showing = false;
    m_hiding = true;
    const uint64_t generation = ++m_generation;
    const double from = m_state.value;
    run(window, spring, [from](double gone) { return from * (1 - gone); });
    // Not from inside the frame that finished it, which `gone` may destroy.
    m_animation->onFinished = [this, generation, gone = std::move(gone)] {
        core::mainLoop()->post([this, alive = std::weak_ptr<bool>(m_alive), generation, gone] {
            if (!alive.lock() || !m_hiding || generation != m_generation)
                return;
            m_hiding = false;
            if (gone)
                gone();
        });
    };
    m_animation->start();
}

void GlassPresenceAnimator::setNone()
{
    stop({0, true});
}

void GlassPresenceAnimator::setWhole()
{
    stop({});
}

void GlassPresenceAnimator::stop(const GlassPresence &state)
{
    m_animation.reset();
    ++m_generation;
    m_showing = false;
    m_hiding = false;
    set(state.value, state.opening);
}

void GlassPresenceAnimator::set(double value, bool opening)
{
    m_state = {std::clamp(value, 0.0, 1.0), opening};
    if (m_changed)
        m_changed();
}

} // namespace Lingmo::Shell
