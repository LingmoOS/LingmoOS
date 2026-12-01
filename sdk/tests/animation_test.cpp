// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <chrono>

#include "ui/animation.h"
#include "ui/motion.h"
#include "ui/view.h"
#include "ui/window.h"

using namespace Lingmo::ui;
using namespace std::chrono_literals;

static constexpr uint64_t kStart = 1000000000;

static uint64_t at(std::chrono::milliseconds offset)
{
    return kStart + uint64_t(std::chrono::nanoseconds(offset).count());
}

TEST(AnimationTest, FollowsFrameTimes)
{
    Window window;
    window.resize({10, 10});
    window.setContentView(std::make_unique<View>());
    window.show();

    Animation animation(&window);
    animation.setDuration(1200ms);
    animation.setEasing(Animation::Easing::InOutCubic);
    animation.setLoops(Animation::Infinite);
    animation.setAlternating(true);
    double value = -1;
    animation.onUpdate = [&value](double v) { value = v; };
    animation.start();

    // The first frame anchors the start.
    window.grab(at(0ms));
    EXPECT_DOUBLE_EQ(value, 0);
    window.grab(at(600ms));
    EXPECT_DOUBLE_EQ(value, 0.5);
    window.grab(at(1500ms));
    EXPECT_DOUBLE_EQ(value, 0.9375);
}

TEST(AnimationTest, PauseKeepsProgress)
{
    Window window;
    window.resize({10, 10});
    window.setContentView(std::make_unique<View>());
    window.show();

    Animation animation(&window);
    animation.setDuration(1000ms);
    animation.setEasing(Animation::Easing::Linear);
    double value = -1;
    animation.onUpdate = [&value](double v) { value = v; };
    animation.start();

    window.grab(at(0ms));
    window.grab(at(250ms));
    animation.pause();
    window.grab(at(5000ms));
    EXPECT_DOUBLE_EQ(value, 0.25);
    animation.resume();
    window.grab(at(6000ms));
    window.grab(at(6500ms));
    EXPECT_DOUBLE_EQ(value, 0.75);
}

TEST(AnimationTest, FinishesAtItsEnd)
{
    Window window;
    window.resize({10, 10});
    window.setContentView(std::make_unique<View>());
    window.show();

    Animation animation(&window);
    animation.setDuration(100ms);
    bool finished = false;
    double value = -1;
    animation.onUpdate = [&value](double v) { value = v; };
    animation.onFinished = [&finished] { finished = true; };
    animation.start();

    window.grab(at(0ms));
    window.grab(at(150ms));
    EXPECT_TRUE(finished);
    EXPECT_FALSE(animation.isRunning());
    EXPECT_DOUBLE_EQ(value, 1);
}

TEST(AnimationTest, ASpringSettlesOnOne)
{
    Window window;
    window.resize({10, 10});
    window.setContentView(std::make_unique<View>());
    window.show();

    Animation animation(&window);
    animation.setSpring(Motion::state());
    double value = -1;
    bool finished = false;
    animation.onUpdate = [&value](double v) { value = v; };
    animation.onFinished = [&finished] { finished = true; };
    animation.start();

    // The first frame places it at rest; the next moves it.
    window.grab(at(0ms));
    EXPECT_DOUBLE_EQ(value, 0);
    window.grab(at(16ms));
    EXPECT_GT(value, 0);
    // A colour and an opacity never pass their end.
    EXPECT_LE(value, 1);

    window.grab(at(1000ms));
    EXPECT_TRUE(finished);
    EXPECT_FALSE(animation.isRunning());
    // Exactly the end, so a settled control paints its resting pixels.
    EXPECT_DOUBLE_EQ(value, 1);
}

TEST(AnimationTest, AStoppedSpringStaysWhereItIs)
{
    Window window;
    window.resize({10, 10});
    window.setContentView(std::make_unique<View>());
    window.show();

    Animation animation(&window);
    animation.setSpring(Motion::spatialDefault());
    double value = -1;
    animation.onUpdate = [&value](double v) { value = v; };
    animation.start();

    window.grab(at(0ms));
    window.grab(at(60ms));
    const double stopped = value;
    ASSERT_GT(stopped, 0);
    ASSERT_LT(stopped, 1);
    animation.stop();
    window.grab(at(400ms));
    EXPECT_DOUBLE_EQ(value, stopped);
}
