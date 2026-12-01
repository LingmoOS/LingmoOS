// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>

namespace Lingmo::ui {

// The toolkit's motion language, one place.
//
// Follows Material 3 Expressive's motion physics: a change is described by a
// spring, not by a duration and a curve. Stiffness is how hard the spring
// pulls, damping how fast it stops ringing — damping 1 is a tween that cannot
// bounce. A spring is interruptible: retarget one mid-flight and it carries on
// from where it is, with the speed it has, instead of restarting.
//
// Two axes, and a control must know which one it is on:
//
//   Spatial — where something is, how large it is, how round it is. It may
//   overshoot; an object with mass passes its target and comes back.
//   Effects — how strong a colour is, how opaque something is. It must never
//   overshoot, because an opacity past 1 is a flash and a colour past its end
//   is a glitch. Effects springs are the same in both schemes: expression
//   belongs to movement, not to colour.
//
// Curves stay for what a spring cannot do. A loop has no end to settle at, so
// the indeterminate bar and the busy glyph still use Animation::Easing.
//
// Two schemes. Standard is the desktop's: 0.2% overshoot, felt as weight
// rather than as play. Expressive is Material's own default — the same
// springs, softer, with a bounce one can see. A control never names a scheme;
// the product does, once, through setScheme.
namespace Motion {

struct Spring
{
    // 1 is no bounce at all; below 1 the spring rings.
    double damping;
    // How hard it pulls. The higher, the sooner it settles.
    double stiffness;
};

enum class Scheme {
    Standard,
    Expressive,
};

// The product's choice, not a control's. Standard unless an application says
// otherwise.
void setScheme(Scheme scheme);
Scheme scheme();

// The six primitives, as Material names them: three speeds by two axes. Fast
// is what a pointer touches, default what covers part of a window, slow what
// covers all of it.
Spring spatialFast();
Spring spatialDefault();
Spring spatialSlow();
Spring effectsFast();
Spring effectsDefault();
Spring effectsSlow();

// What a control is doing — the only names a widget may use. Each maps onto a
// primitive above; none is a number a widget may change.
Spring state();        // a hover or press layer arriving
Spring hover();        // a hover that moves something: a scale, a lift
Spring ripple();       // a touch spreading out
Spring rippleFade();   // and thinning away
Spring selection();    // a selected plate travelling to its new item
Spring toggle();       // a switch's bead crossing its track
Spring toggleColour(); // and the track taking the accent colour
Spring mark();         // a check or a dot appearing
Spring fade();         // a scroll bar going quiet
Spring sheet();        // a bubble or panel arriving and leaving

// A loop is not a transition: it has no end to settle at, so a spring cannot
// drive it and it keeps a duration and a curve. These two are the only loops
// the toolkit has, and the only durations that are not springs.
std::chrono::milliseconds indeterminate();
std::chrono::milliseconds spin();

// The physics on its own: no window, no frames, so it can be reasoned about
// and tested. `advance` takes seconds and returns the new position.
class Solver
{
public:
    // At `from`, heading for `to`, at rest.
    void reset(double from, double to);
    // The same, already moving: a gesture hands its speed to the spring.
    void reset(double from, double to, double velocity);
    // Keeps position and velocity, changes where it is going.
    void retarget(double to);
    void setSpring(Spring spring) { m_spring = spring; }
    Spring spring() const { return m_spring; }

    // Seconds since the last call; a long frame is split into steps, so a
    // stalled compositor cannot throw the spring past where it belongs.
    double advance(double seconds);

    double position() const { return m_position; }
    double velocity() const { return m_velocity; }
    double target() const { return m_target; }
    // Close enough to the target, and slow enough, to be called arrived.
    bool settled() const;

private:
    Spring m_spring{1.0, 1000.0};
    double m_position = 0;
    double m_velocity = 0;
    double m_target = 1;
};

} // namespace Motion
} // namespace Lingmo::ui
