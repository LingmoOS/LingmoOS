// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "accessibility.h"

#include "ui/button.h"
#include "ui/check_box.h"
#include "ui/combo_box.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/list_view.h"
#include "ui/menu.h"
#include "ui/progress_bar.h"
#include "ui/scroll_view.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/text_area.h"
#include "ui/text_field.h"
#include "ui/toggle_control.h"
#include "ui/view.h"

#include <cstdio>
#include <string>

namespace Lingmo::ui {

const char* accessibleRoleName(AccessibleRole role)
{
    switch (role) {
    case AccessibleRole::Button:
        return "push button";
    case AccessibleRole::CheckBox:
        return "check box";
    case AccessibleRole::RadioButton:
        return "radio button";
    case AccessibleRole::Switch:
        return "switch";
    case AccessibleRole::ComboBox:
        return "combo box";
    case AccessibleRole::TextField:
        return "text field";
    case AccessibleRole::Label:
        return "label";
    case AccessibleRole::List:
        return "list";
    case AccessibleRole::ListItem:
        return "list item";
    case AccessibleRole::ScrollArea:
        return "scroll area";
    case AccessibleRole::Image:
        return "image";
    case AccessibleRole::Slider:
        return "slider";
    case AccessibleRole::ProgressBar:
        return "progress bar";
    case AccessibleRole::Menu:
        return "menu";
    case AccessibleRole::Separator:
        return "separator";
    case AccessibleRole::Unknown:
        break;
    }
    return "unknown";
}

AccessibleRole accessibleRole(const View& view)
{
    if (dynamic_cast<const Button*>(&view)) return AccessibleRole::Button;
    if (dynamic_cast<const Switch*>(&view)) return AccessibleRole::Switch;
    if (dynamic_cast<const CheckBox*>(&view)) return AccessibleRole::CheckBox;
    if (dynamic_cast<const RadioButton*>(&view)) return AccessibleRole::RadioButton;
    if (dynamic_cast<const ComboBox*>(&view)) return AccessibleRole::ComboBox;
    if (dynamic_cast<const TextField*>(&view)) return AccessibleRole::TextField;
    if (dynamic_cast<const TextArea*>(&view)) return AccessibleRole::TextField;
    // ListView is a ScrollView, so it is checked first.
    if (dynamic_cast<const ListView*>(&view)) return AccessibleRole::List;
    if (dynamic_cast<const ScrollView*>(&view)) return AccessibleRole::ScrollArea;
    if (dynamic_cast<const ImageView*>(&view)) return AccessibleRole::Image;
    if (dynamic_cast<const Slider*>(&view)) return AccessibleRole::Slider;
    if (dynamic_cast<const ProgressBar*>(&view)) return AccessibleRole::ProgressBar;
    if (dynamic_cast<const Menu*>(&view)) return AccessibleRole::Menu;
    if (dynamic_cast<const Label*>(&view)) return AccessibleRole::Label;
    return AccessibleRole::Unknown;
}

namespace {
std::string numberText(double value)
{
    char text[32];
    std::snprintf(text, sizeof text, "%g", value);
    return text;
}
} // namespace

std::string accessibleName(const View& view)
{
    if (!view.accessibleName().empty()) return view.accessibleName();
    switch (accessibleRole(view)) {
    case AccessibleRole::Button:
        return static_cast<const Button&>(view).text();
    case AccessibleRole::CheckBox:
    case AccessibleRole::RadioButton:
    case AccessibleRole::Switch:
        return static_cast<const ToggleControl&>(view).text();
    case AccessibleRole::TextField:
        if (const auto* field = dynamic_cast<const TextField*>(&view)) return field->text();
        if (const auto* area = dynamic_cast<const TextArea*>(&view)) return area->text();
        return view.name();
    case AccessibleRole::ComboBox:
        return static_cast<const ComboBox&>(view).currentText();
    case AccessibleRole::Label:
        return static_cast<const Label&>(view).text();
    case AccessibleRole::Slider:
        return numberText(static_cast<const Slider&>(view).value());
    case AccessibleRole::ProgressBar:
        return numberText(static_cast<const ProgressBar&>(view).value());
    default:
        return view.name();
    }
}

namespace {

// A button, check box or switch draws its text in a child label; announcing
// both would repeat the name, so the label is folded into its control.
bool isInnerLabel(AccessibleRole role, AccessibleRole parent)
{
    if (role != AccessibleRole::Label) return false;
    return parent == AccessibleRole::Button || parent == AccessibleRole::CheckBox ||
           parent == AccessibleRole::RadioButton || parent == AccessibleRole::Switch;
}

void appendString(std::string& out, const std::string& value)
{
    out += '"';
    for (char c : value) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += c;
            break;
        }
    }
    out += '"';
}

void appendNumber(std::string& out, double value)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", value);
    out += text;
}

void appendNode(std::string& out, const View& view, double originX, double originY, AccessibleRole parent)
{
    if (!view.isVisible()) return;
    const AccessibleRole role = accessibleRole(view);
    if (isInnerLabel(role, parent)) return;

    const double x = originX + view.geometry().x;
    const double y = originY + view.geometry().y;

    out += "{\"role\":";
    appendString(out, accessibleRoleName(role));
    out += ",\"name\":";
    appendString(out, accessibleName(view));
    out += ",\"description\":";
    appendString(out, view.accessibleDescription());
    out += ",\"enabled\":";
    out += view.isEnabled() ? "true" : "false";
    out += ",\"focused\":";
    out += view.hasFocus() ? "true" : "false";
    if (const auto* toggle = dynamic_cast<const ToggleControl*>(&view)) {
        out += ",\"checked\":";
        out += toggle->isChecked() ? "true" : "false";
    }
    out += ",\"bounds\":[";
    appendNumber(out, x);
    out += ',';
    appendNumber(out, y);
    out += ',';
    appendNumber(out, view.geometry().width);
    out += ',';
    appendNumber(out, view.geometry().height);
    out += "],\"children\":[";
    bool first = true;
    for (const auto& child : view.children()) {
        if (!child->isVisible()) continue;
        if (!first) out += ',';
        first = false;
        appendNode(out, *child, x, y, role);
    }
    out += "]}";
}

} // namespace

std::string accessibilityTree(const View& root)
{
    std::string out;
    appendNode(out, root, 0, 0, AccessibleRole::Unknown);
    return out;
}

int atspiRole(AccessibleRole role)
{
    // Mirrors AT-SPI's AtspiRole, so a bridge can answer GetRole without the
    // AT-SPI headers.
    switch (role) {
    case AccessibleRole::Button:
        return 43;
    case AccessibleRole::CheckBox:
        return 7;
    case AccessibleRole::RadioButton:
        return 44;
    case AccessibleRole::Switch:
        return 130;
    case AccessibleRole::ComboBox:
        return 11;
    case AccessibleRole::TextField:
        return 61;
    case AccessibleRole::Label:
        return 29;
    case AccessibleRole::List:
        return 31;
    case AccessibleRole::ListItem:
        return 32;
    case AccessibleRole::ScrollArea:
        return 49;
    case AccessibleRole::Image:
        return 27;
    case AccessibleRole::Slider:
        return 51;
    case AccessibleRole::ProgressBar:
        return 42;
    case AccessibleRole::Menu:
        return 33;
    case AccessibleRole::Separator:
        return 50;
    case AccessibleRole::Unknown:
        break;
    }
    return 67; // ATSPI_ROLE_UNKNOWN
}

AccessibleStates atspiStates(const View& view)
{
    AccessibleStates states;
    const auto set = [&states](int bit) {
        if (bit < 32)
            states.first |= 1u << bit;
        else
            states.second |= 1u << (bit - 32);
    };

    if (view.isEnabled()) {
        set(8);  // ATSPI_STATE_ENABLED
        set(24); // ATSPI_STATE_SENSITIVE
    }
    if (view.acceptsFocus() || view.hasFocus())
        set(11); // ATSPI_STATE_FOCUSABLE
    if (view.hasFocus())
        set(12); // ATSPI_STATE_FOCUSED
    if (const auto* toggle = dynamic_cast<const ToggleControl*>(&view); toggle && toggle->isChecked())
        set(4); // ATSPI_STATE_CHECKED
    if (dynamic_cast<const TextField*>(&view) || dynamic_cast<const TextArea*>(&view))
        set(7); // ATSPI_STATE_EDITABLE
    if (view.isVisible()) {
        set(30); // ATSPI_STATE_VISIBLE
        set(25); // ATSPI_STATE_SHOWING
    }
    return states;
}

} // namespace Lingmo::ui
