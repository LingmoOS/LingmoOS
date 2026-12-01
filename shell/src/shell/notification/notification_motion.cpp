// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/notification/notification_motion.h"

namespace Lingmo::Shell {

Tween::Tween(ui::Window *window, ui::Motion::Spring spring)
    : FrameClient(window)
{
    m_solver.setSpring(spring);
    m_solver.reset(0, 0);
}

void Tween::setTarget(double target, bool animate)
{
    if (!animate || !window()) {
        snap(target);
        return;
    }
    if (target == m_to && (isTicking() || m_solver.position() == target))
        return;
    m_to = target;
    // From where it is, with the speed it has, so a move that changes course
    // bends instead of jerking.
    m_solver.retarget(target);
    if (m_solver.settled()) {
        snap(target);
        return;
    }
    m_lastNs = 0;
    if (!isTicking())
        startTicking();
}

void Tween::snap(double value)
{
    stopTicking();
    const bool changed = value != m_solver.position();
    m_solver.reset(value, value);
    m_to = value;
    if (changed && onChanged)
        onChanged();
}

void Tween::tick(uint64_t frameTimeNs)
{
    // The first frame after a change shows where it starts from, at rest.
    if (!m_lastNs) {
        m_lastNs = frameTimeNs;
        if (onChanged)
            onChanged();
        return;
    }

    const uint64_t elapsed = frameTimeNs > m_lastNs ? frameTimeNs - m_lastNs : 0;
    m_lastNs = frameTimeNs;
    m_solver.advance(double(elapsed) / 1e9);

    if (!m_solver.settled()) {
        if (onChanged)
            onChanged();
        return;
    }

    const double target = m_solver.target();
    m_solver.reset(target, target);
    m_to = target;
    stopTicking();
    if (onChanged)
        onChanged();
    if (onFinished)
        onFinished();
}

} // namespace Lingmo::Shell
