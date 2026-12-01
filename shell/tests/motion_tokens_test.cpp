// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The two halves of the shell's motion — the toolkit's ui/motion.h and the
// render layer's scene/motion.h — are separate headers because they are
// separate libraries, but they must be the same numbers. This holds them
// together: change one table without the other and this fails.

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "scene/motion.h"
#include "ui/motion.h"

namespace SceneMotion = Lingmo::Scene::Motion;
using namespace Lingmo::ui;

namespace {

// The render layer works in response and damping ratio; the toolkit publishes
// damping ratio and stiffness. They describe the same spring:
// response = 2 * pi / sqrt(stiffness).
void expectTheSameSpring(SceneMotion::SpringParameters scene, Motion::Spring toolkit, const char *name)
{
    const double response = 2 * std::numbers::pi_v<double> / std::sqrt(toolkit.stiffness);
    EXPECT_NEAR(scene.response, response, 1e-9) << name;
    EXPECT_DOUBLE_EQ(scene.dampingRatio, toolkit.damping) << name;
}

} // namespace

TEST(MotionTokensTest, TheSixPrimitivesAgree)
{
    // The shell table is the desktop's scheme, Standard.
    const Motion::Scheme previous = Motion::scheme();
    Motion::setScheme(Motion::Scheme::Standard);

    expectTheSameSpring(SceneMotion::kSpatialFast, Motion::spatialFast(), "spatialFast");
    expectTheSameSpring(SceneMotion::kSpatialDefault, Motion::spatialDefault(), "spatialDefault");
    expectTheSameSpring(SceneMotion::kSpatialSlow, Motion::spatialSlow(), "spatialSlow");
    expectTheSameSpring(SceneMotion::kEffectsFast, Motion::effectsFast(), "effectsFast");
    expectTheSameSpring(SceneMotion::kEffectsDefault, Motion::effectsDefault(), "effectsDefault");
    expectTheSameSpring(SceneMotion::kEffectsSlow, Motion::effectsSlow(), "effectsSlow");

    Motion::setScheme(previous);
}

TEST(MotionTokensTest, TheIntentsPointAtTheSamePrimitives)
{
    EXPECT_DOUBLE_EQ(SceneMotion::kState.response, SceneMotion::kEffectsFast.response);
    EXPECT_DOUBLE_EQ(SceneMotion::kFade.response, SceneMotion::kEffectsDefault.response);
    EXPECT_DOUBLE_EQ(SceneMotion::kHover.response, SceneMotion::kSpatialFast.response);
    EXPECT_DOUBLE_EQ(SceneMotion::kSelection.response, SceneMotion::kSpatialFast.response);
    EXPECT_DOUBLE_EQ(SceneMotion::kSheet.response, SceneMotion::kSpatialDefault.response);
}

TEST(MotionTokensTest, TheEffectsSpringsNeverOvershoot)
{
    EXPECT_DOUBLE_EQ(SceneMotion::kEffectsFast.dampingRatio, 1);
    EXPECT_DOUBLE_EQ(SceneMotion::kEffectsDefault.dampingRatio, 1);
    EXPECT_DOUBLE_EQ(SceneMotion::kEffectsSlow.dampingRatio, 1);
    // And the moves may.
    EXPECT_LT(SceneMotion::kSpatialFast.dampingRatio, 1);
}

TEST(MotionTokensTest, AFasterPrimitiveIsShorterInResponse)
{
    EXPECT_LT(SceneMotion::kSpatialFast.response, SceneMotion::kSpatialDefault.response);
    EXPECT_LT(SceneMotion::kSpatialDefault.response, SceneMotion::kSpatialSlow.response);
    EXPECT_LT(SceneMotion::kEffectsFast.response, SceneMotion::kEffectsDefault.response);
    EXPECT_LT(SceneMotion::kEffectsDefault.response, SceneMotion::kEffectsSlow.response);
}
