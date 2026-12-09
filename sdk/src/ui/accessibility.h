// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The accessibility view of a widget tree: what each control is, what it is
// called and its state, in a form a screen reader or a platform bridge can
// read. The tree mirrors the visible views; focus, enabled and checked state
// come from the controls themselves.

#pragma once

#include <cstdint>
#include <string>

namespace Lingmo::ui {

class View;

// The kind of control a view is, for a screen reader's announcement.
enum class AccessibleRole
{
    Unknown,
    Button,
    CheckBox,
    RadioButton,
    Switch,
    ComboBox,
    TextField,
    Label,
    List,
    ListItem,
    ScrollArea,
    Image,
    Slider,
    ProgressBar,
    Menu,
    Separator,
};

// The role's name, as a bridge publishes it (for example "push button").
const char* accessibleRoleName(AccessibleRole role);

// The role a view plays, from its type.
AccessibleRole accessibleRole(const View& view);

// The label a screen reader announces: the view's accessible name, else the
// control's own text or value, else the view's name.
std::string accessibleName(const View& view);

// A JSON description of `root` and its visible descendants, each with its
// role, name, description, enabled/focused/checked state and absolute
// bounds. Used by tests and by a platform accessibility bridge.
std::string accessibilityTree(const View& root);

// The AT-SPI role id for a role, as org.a11y.atspi.Accessible.GetRole
// returns it. Kept here so a bridge needs no AT-SPI development headers.
int atspiRole(AccessibleRole role);

// The AT-SPI state bits a view carries, split into the two 32-bit words that
// cover bits 0..63 (enabled, sensitive, focusable, focused, checked, editable,
// visible, showing, selected).
struct AccessibleStates
{
    uint32_t first = 0;
    uint32_t second = 0;
};

AccessibleStates atspiStates(const View& view);

} // namespace Lingmo::ui
