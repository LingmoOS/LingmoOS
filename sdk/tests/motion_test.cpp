// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <cmath>

#include "ui/motion.h"

using namespace Lingmo::ui;

namespace {

// Runs a spring to rest at 60 Hz and records how it got there.
struct Settling
{
    double settledMs = -1;
    double peak = 0;
    double last = 0;

    explicit Settling(Motion::Spring spring, double seconds = 2.0)
    {
        Motion::Solver solver;
        solver.setSpring(spring);
        solver.reset(0, 1);
        constexpr double frame = 1.0 / 60.0;
        const int frames = int(seconds / frame);
        for (int i = 1; i <= frames; ++i) {
            last = solver.advance(frame);
            peak = std::max(peak, last);
            if (settledMs < 0 && solver.settled())
                settledMs = i * frame * 1000;
        }
    }
};

} // namespace

TEST(MotionTest, StandardIsWhatTheDesktopGets)
{
    Motion::setScheme(Motion::Scheme::Standard);
    EXPECT_EQ(Motion::scheme(), Motion::Scheme::Standard);
    // Standard keeps a hint of overshoot, not a bounce.
    const double damping = Motion::spatialFast().damping;
    EXPECT_DOUBLE_EQ(damping, 0.9);
}

TEST(MotionTest, ASchemeChangesTheSpatialSpringsOnly)
{
    Motion::setScheme(Motion::Scheme::Standard);
    const Motion::Spring standard = Motion::spatialFast();
    const Motion::Spring effects = Motion::effectsFast();

    Motion::setScheme(Motion::Scheme::Expressive);
    EXPECT_NE(Motion::spatialFast().damping, standard.damping);
    // Expression belongs to movement, not to colour.
    EXPECT_DOUBLE_EQ(Motion::effectsFast().damping, effects.damping);
    EXPECT_DOUBLE_EQ(Motion::effectsFast().stiffness, effects.stiffness);

    Motion::setScheme(Motion::Scheme::Standard);
}

TEST(MotionTest, StandardSpatialBarelyOvershoots)
{
    Motion::setScheme(Motion::Scheme::Standard);
    const Settling run(Motion::spatialFast());
    EXPECT_LT(run.peak - 1, 0.005);
    EXPECT_GT(run.settledMs, 100);
    EXPECT_LT(run.settledMs, 320);
    EXPECT_DOUBLE_EQ(run.last, 1);
}

TEST(MotionTest, ExpressiveSpatialOvershootsAndSettles)
{
    Motion::setScheme(Motion::Scheme::Expressive);
    const Settling run(Motion::spatialFast());
    // Material's expressive fast spatial peaks at 9.5%; the frames below see
    // it come within a point of that.
    EXPECT_GT(run.peak - 1, 0.05);
    EXPECT_LT(run.peak - 1, 0.13);
    EXPECT_GT(run.settledMs, 300);
    EXPECT_LT(run.settledMs, 520);
    EXPECT_DOUBLE_EQ(run.last, 1);
    Motion::setScheme(Motion::Scheme::Standard);
}

TEST(MotionTest, EffectsNeverPassTheirTarget)
{
    for (const Motion::Spring spring : {Motion::effectsFast(), Motion::effectsDefault(), Motion::effectsSlow()}) {
        const Settling run(spring);
        EXPECT_LE(run.peak, 1.0);
        EXPECT_DOUBLE_EQ(run.last, 1);
    }
}

TEST(MotionTest, FasterPrimitivesSettleSooner)
{
    Motion::setScheme(Motion::Scheme::Standard);
    const Settling fast(Motion::spatialFast());
    const Settling normal(Motion::spatialDefault());
    const Settling slow(Motion::spatialSlow());
    EXPECT_LT(fast.settledMs, normal.settledMs);
    EXPECT_LT(normal.settledMs, slow.settledMs);
}

TEST(MotionTest, ALongFrameDoesNotThrowItPast)
{
    Motion::setScheme(Motion::Scheme::Standard);
    Motion::Solver stepped;
    stepped.setSpring(Motion::spatialFast());
    stepped.reset(0, 1);
    for (int i = 0; i < 240; ++i)
        stepped.advance(1.0 / 240.0);

    Motion::Solver jumped;
    jumped.setSpring(Motion::spatialFast());
    jumped.reset(0, 1);
    jumped.advance(0.25); // One frame, a quarter of a second.

    // A stall must not settle it somewhere else.
    EXPECT_NEAR(jumped.position(), stepped.position(), 1e-3);
}

TEST(MotionTest, RetargetingKeepsTheSpeed)
{
    Motion::setScheme(Motion::Scheme::Standard);
    Motion::Solver solver;
    solver.setSpring(Motion::spatialFast());
    solver.reset(0, 1);
    for (int i = 0; i < 6; ++i)
        solver.advance(1.0 / 60.0);

    const double before = solver.position();
    const double speed = solver.velocity();
    ASSERT_GT(speed, 0);

    // The pointer left mid-flight: the same place, the opposite way, without
    // coming to rest first.
    solver.retarget(0);
    EXPECT_DOUBLE_EQ(solver.position(), before);
    EXPECT_DOUBLE_EQ(solver.velocity(), speed);

    solver.advance(1.0 / 60.0);
    EXPECT_LT(solver.position(), before);
    EXPECT_LT(solver.velocity(), speed);
}

TEST(MotionTest, ControlIntentsFollowTheirAxis)
{
    Motion::setScheme(Motion::Scheme::Standard);
    // Colour and opacity: critically damped.
    EXPECT_DOUBLE_EQ(Motion::state().damping, 1.0);
    EXPECT_DOUBLE_EQ(Motion::rippleFade().damping, 1.0);
    EXPECT_DOUBLE_EQ(Motion::toggleColour().damping, 1.0);
    EXPECT_DOUBLE_EQ(Motion::mark().damping, 1.0);
    // Position and size: they may overshoot.
    EXPECT_LT(Motion::hover().damping, 1.0);
    EXPECT_LT(Motion::ripple().damping, 1.0);
    EXPECT_LT(Motion::selection().damping, 1.0);
    EXPECT_LT(Motion::toggle().damping, 1.0);
    EXPECT_LT(Motion::sheet().damping, 1.0);
}
