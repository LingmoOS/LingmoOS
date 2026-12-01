// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once


#include <cstdint>
#include <functional>

#include "ui/frame_client.h"
#include "ui/motion.h"

namespace Lingmo::Shell {

// One value animated on its window's frames, by a spring from ui/motion.h —
// the same springs the toolkit's controls use. A new target bends the move
// from where the value is, with the speed it has, instead of restarting it;
// without animation the value is there at once.
class Tween : public ui::FrameClient
{
public:
    explicit Tween(ui::Window *window, ui::Motion::Spring spring = ui::Motion::sheet());

    double value() const { return m_solver.position(); }
    double target() const { return m_to; }
    void setSpring(ui::Motion::Spring spring) { m_solver.setSpring(spring); }

    void setTarget(double target, bool animate);
    // Stops where it is going.
    void snap(double value);

    // The value changed, on a frame or at once.
    std::function<void()> onChanged;
    std::function<void()> onFinished;

protected:
    void tick(uint64_t frameTimeNs) override;

private:
    ui::Motion::Solver m_solver;
    double m_to = 0;
    uint64_t m_lastNs = 0;
};

} // namespace Lingmo::Shell
