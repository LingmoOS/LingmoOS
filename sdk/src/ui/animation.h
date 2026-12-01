// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

#include "ui/frame_client.h"
#include "ui/motion.h"

namespace Lingmo::ui {

// Runs on its window's frames: every rendered frame ticks it once.
//
// A time-run animation, with a duration, a curve and a loop count, or a spring
// from ui/motion.h — one or the other. A spring is what a control uses: it
// settles by itself, it can be retargeted mid-flight, and its value may pass
// the end and come back, which is what a spatial move is supposed to do. A
// duration is for what has no end to settle at, such as an indeterminate bar.
class Animation : public FrameClient
{
public:
    enum class Easing {
        Linear,
        InOutCubic,
        OutCubic,
        OutSine,
        InOutQuad,
        OutQuad,
        InQuad,
    };

    static constexpr int Infinite = -1;

    explicit Animation(Window* window);

    void setDuration(std::chrono::milliseconds duration) { m_duration = duration; }
    void setEasing(Easing easing) { m_easing = easing; }
    void setLoops(int loops) { m_loops = loops; }
    // Every other loop runs backwards.
    void setAlternating(bool alternating) { m_alternating = alternating; }

    // Springs the value from 0 to 1 instead of running it for a duration. The
    // duration, the curve and the loops are then ignored.
    void setSpring(Motion::Spring spring);
    bool isSpring() const { return m_spring; }

    void start();
    void stop();
    void pause();
    void resume();
    bool isRunning() const { return m_running; }

    // The eased progress, from 0 to 1. On a spring, the position: it may pass
    // 1 on the way in and end at exactly 1.
    std::function<void(double value)> onUpdate;
    std::function<void()> onFinished;

protected:
    void tick(uint64_t frameTimeNs) override;

private:
    double ease(double t) const;
    void tickSpring(uint64_t frameTimeNs);

    std::chrono::milliseconds m_duration{250};
    Easing m_easing = Easing::InOutCubic;
    int m_loops = 1;
    bool m_alternating = false;
    bool m_running = false;
    bool m_paused = false;
    uint64_t m_startNs = 0;
    uint64_t m_elapsedNs = 0;

    bool m_spring = false;
    Motion::Solver m_solver;
    uint64_t m_lastTickNs = 0;
};

} // namespace Lingmo::ui
