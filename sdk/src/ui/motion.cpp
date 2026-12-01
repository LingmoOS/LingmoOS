// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/motion.h"

#include <algorithm>
#include <cmath>

namespace Lingmo::ui {
namespace Motion {

namespace {

Scheme g_scheme = Scheme::Standard;

// Material's calibrated pairs, damping then stiffness. The standard spatial
// springs are the ones the desktop uses: barely any overshoot, so the weight
// of a move is felt and not watched.
constexpr Spring kStandardSpatialFast{0.9, 1400};
constexpr Spring kStandardSpatialDefault{0.9, 700};
constexpr Spring kStandardSpatialSlow{0.9, 300};

// Expressive keeps the same shape and drops the damping, which is where the
// bounce comes from — 9.5% on the fastest, not the 30% a hand-tuned curve
// would give.
constexpr Spring kExpressiveSpatialFast{0.6, 800};
constexpr Spring kExpressiveSpatialDefault{0.8, 380};
constexpr Spring kExpressiveSpatialSlow{0.8, 200};

// The effects springs: critically damped, and identical in both schemes.
constexpr Spring kEffectsFast{1.0, 3800};
constexpr Spring kEffectsDefault{1.0, 1600};
constexpr Spring kEffectsSlow{1.0, 800};

Spring spatial(Spring standard, Spring expressive)
{
    return g_scheme == Scheme::Expressive ? expressive : standard;
}

// Settled: within a twentieth of a percent of the travel, and moving slower
// than two percent of it a second. Below that a frame cannot show a difference.
constexpr double kPositionTolerance = 0.0005;
constexpr double kVelocityTolerance = 0.02;
// Longer than this and the frame was a stall, not a frame; integrating it
// whole would only overshoot further than the spring already is.
constexpr double kLongestStep = 0.5;
// The integration step. A 60 Hz frame becomes four of these, a missed one
// eight, and the spring stays stable across a hitch.
constexpr double kStep = 0.004;

} // namespace

void setScheme(Scheme value)
{
    g_scheme = value;
}

Scheme scheme()
{
    return g_scheme;
}

Spring spatialFast()
{
    return spatial(kStandardSpatialFast, kExpressiveSpatialFast);
}

Spring spatialDefault()
{
    return spatial(kStandardSpatialDefault, kExpressiveSpatialDefault);
}

Spring spatialSlow()
{
    return spatial(kStandardSpatialSlow, kExpressiveSpatialSlow);
}

Spring effectsFast()
{
    return kEffectsFast;
}

Spring effectsDefault()
{
    return kEffectsDefault;
}

Spring effectsSlow()
{
    return kEffectsSlow;
}

// A hover is a colour under the pointer: effects, and the fastest of them, so
// the pointer never outruns the paint.
Spring state()
{
    return effectsFast();
}

// Where the pointer's arrival makes something grow or lift, it is a size or a
// position, and so a spatial move: `state` is the colour, this is the shape.
Spring hover()
{
    return spatialFast();
}

// A ripple is a radius growing, which is spatial; it thins as it goes, so an
// overshoot would show as a ring widening again.
Spring ripple()
{
    return spatialFast();
}

Spring rippleFade()
{
    return effectsFast();
}

// A selected plate is a position: spatial, and fast, because it is small and
// the pointer is still on it.
Spring selection()
{
    return spatialFast();
}

Spring toggle()
{
    return spatialFast();
}

Spring toggleColour()
{
    return effectsFast();
}

Spring mark()
{
    return effectsFast();
}

Spring fade()
{
    return effectsDefault();
}

// A bubble arrives over part of the window rather than all of it.
Spring sheet()
{
    return spatialDefault();
}

// One cycle of each loop. A second is long enough to read as motion and short
// enough that it does not read as a stall.
std::chrono::milliseconds indeterminate()
{
    return std::chrono::milliseconds(1000);
}

std::chrono::milliseconds spin()
{
    return std::chrono::milliseconds(1000);
}

void Solver::reset(double from, double to)
{
    reset(from, to, 0);
}

void Solver::reset(double from, double to, double velocity)
{
    m_position = from;
    m_target = to;
    m_velocity = velocity;
}

void Solver::retarget(double to)
{
    m_target = to;
}

double Solver::advance(double seconds)
{
    if (seconds <= 0)
        return m_position;

    // A damped harmonic oscillator: x'' = -k (x - target) - c x', with the
    // damping ratio and stiffness Material publishes. Mass is 1.
    const double omega = std::sqrt(m_spring.stiffness);
    const double drag = 2 * m_spring.damping * omega;
    double left = std::min(seconds, kLongestStep);
    while (left > 0) {
        const double step = std::min(left, kStep);
        // Semi-implicit Euler: velocity first, then position on the new
        // velocity. It is stable at these stiffnesses where plain Euler is not.
        m_velocity += (-m_spring.stiffness * (m_position - m_target) - drag * m_velocity) * step;
        m_position += m_velocity * step;
        left -= step;
    }

    if (settled()) {
        m_position = m_target;
        m_velocity = 0;
    }
    return m_position;
}

bool Solver::settled() const
{
    return std::abs(m_position - m_target) < kPositionTolerance
            && std::abs(m_velocity) < kVelocityTolerance;
}

} // namespace Motion
} // namespace Lingmo::ui
