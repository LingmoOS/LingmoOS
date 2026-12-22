// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/statusbar/dbus_menu_popup.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <string_view>
#include <utility>

#include "shell/statusbar/dbus_menu.h"
#include "ui/icon.h"
#include "ui/menu.h"

namespace Lingmo::Shell {

// What the menus' closures share with the popup: null once it is gone, so a
// menu still on its way out reaches no exporter.
struct DBusMenuPopup::State {
    // A menu built for an id of the exporter: the root or a submenu row.
    // `alive` expires with the menu, so a cleared submenu leaves nothing to
    // refill.
    struct Shown {
        ui::Menu *menu = nullptr;
        std::weak_ptr<void> alive;
    };

    DBusMenu *dbus = nullptr;
    DBusMenuPopup *owner = nullptr;
    bool prepared = false;
    std::map<int32_t, Shown> shown;
};

DBusMenuPopup::DBusMenuPopup(DBusMenu *menu, int32_t id)
    : m_id(id)
    , m_state(std::make_shared<State>())
    , m_menu(std::make_unique<ui::Menu>())
{
    m_state->dbus = menu;
    m_state->owner = this;
    wire(m_state, *m_menu, m_id);
    std::weak_ptr<State> weak = m_state;
    m_subscriptions.push_back(menu->menuUpdated.connect([weak](int32_t updated) {
        if (const std::shared_ptr<State> state = weak.lock())
            update(state, updated);
    }));
    m_subscriptions.push_back(menu->itemChanged.connect([weak](int32_t changed) {
        const std::shared_ptr<State> state = weak.lock();
        if (!state || !state->dbus)
            return;
        if (const DBusMenuItem *item = state->dbus->item(changed))
            update(state, item->parent);
    }));
}

DBusMenuPopup::~DBusMenuPopup()
{
    m_subscriptions.clear();
    m_state->dbus = nullptr;
    m_state->owner = nullptr;
    m_menu->onClosed = nullptr;
    m_menu->close();
}

void DBusMenuPopup::detach()
{
    m_subscriptions.clear();
    m_state->dbus = nullptr;
}

void DBusMenuPopup::setPrepared()
{
    m_state->prepared = true;
}

std::string DBusMenuPopup::plainLabel(const std::string &label)
{
    std::string text;
    text.reserve(label.size());
    for (size_t i = 0; i < label.size(); ++i) {
        if (label[i] == '_') {
            if (i + 1 < label.size() && label[i + 1] == '_') {
                text += '_';
                ++i;
            } else if (i >= 1 && label[i - 1] == '(' && i + 2 < label.size()
                       && label[i + 2] == ')'
                       && std::isalnum(static_cast<unsigned char>(label[i + 1]))) {
                // GTK translations write a mnemonic on a Latin key as "(_A)";
                // the brackets are part of the access key, not label text.
                if (!text.empty() && text.back() == '(') {
                    text.pop_back();
                    if (!text.empty() && text.back() == ' ')
                        text.pop_back();
                }
                i += 2;
            }
            continue;
        }
        text += label[i];
    }
    return text;
}

namespace {

std::string trimmedLowered(const std::string &text)
{
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;
    std::string lowered = text.substr(begin, end - begin);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](unsigned char ch) { return char(std::tolower(ch)); });
    return lowered;
}

const char *modifierLabel(const std::string &lowered)
{
    static const std::pair<const char *, const char *> kModifiers[] = {
        {"control", "Ctrl"}, {"control_l", "Ctrl"}, {"control_r", "Ctrl"},
        {"ctrl", "Ctrl"},    {"ctl", "Ctrl"},       {"primary", "Ctrl"},
        {"shift", "Shift"},  {"shift_l", "Shift"},  {"shift_r", "Shift"},
        {"shft", "Shift"},   {"alt", "Alt"},        {"alt_l", "Alt"},
        {"alt_r", "Alt"},    {"mod1", "Alt"},       {"super", "Super"},
        {"super_l", "Super"},{"super_r", "Super"},  {"meta", "Super"},
        {"hyper", "Super"},  {"win", "Super"},      {"cmd", "Super"},
        {"command", "Super"},
    };
    for (const auto &[name, label] : kModifiers) {
        if (lowered == name)
            return label;
    }
    return nullptr;
}

std::string shortcutKeyLabel(const std::string &key, const std::string &lowered)
{
    static const std::pair<const char *, const char *> kKeys[] = {
        {"backspace", "Backspace"}, {"back_space", "Backspace"}, {"return", "Enter"},
        {"enter", "Enter"},         {"kp_enter", "Enter"},       {"kpenter", "Enter"},
        {"escape", "Esc"},          {"esc", "Esc"},              {"space", "Space"},
        {"spacebar", "Space"},      {"tab", "Tab"},              {"delete", "Delete"},
        {"del", "Delete"},          {"insert", "Insert"},        {"ins", "Insert"},
        {"home", "Home"},           {"end", "End"},              {"page_up", "Page Up"},
        {"pageup", "Page Up"},      {"prior", "Page Up"},        {"pgup", "Page Up"},
        {"page_down", "Page Down"}, {"pagedown", "Page Down"},   {"next", "Page Down"},
        {"pgdn", "Page Down"},      {"up", "Up"},                {"down", "Down"},
        {"left", "Left"},           {"right", "Right"},          {"print", "Print"},
        {"printscreen", "Print"},   {"print_screen", "Print"},   {"menu", "Menu"},
        {"caps_lock", "Caps Lock"}, {"capslock", "Caps Lock"},   {"num_lock", "Num Lock"},
        {"numlock", "Num Lock"},    {"scroll_lock", "Scroll Lock"},
        {"scrolllock", "Scroll Lock"}, {"pause", "Pause"},
        {"comma", ","},             {"period", "."},            {"dot", "."},
        {"slash", "/"},             {"backslash", "\\"},        {"semicolon", ";"},
        {"apostrophe", "'"},        {"quote", "'"},             {"grave", "`"},
        {"backtick", "`"},          {"minus", "-"},             {"hyphen", "-"},
        {"equal", "="},             {"plus", "+"},              {"bracketleft", "["},
        {"bracket_left", "["},      {"bracketright", "]"},      {"bracket_right", "]"},
        {"question", "?"},          {"exclam", "!"},            {"at", "@"},
        {"numbersign", "#"},        {"dollar", "$"},            {"percent", "%"},
        {"asciicircum", "^"},       {"ampersand", "&"},         {"asterisk", "*"},
        {"parenleft", "("},         {"parenright", ")"},        {"underscore", "_"},
        {"bar", "|"},               {"asciitilde", "~"},        {"tilde", "~"},
        {"quotedbl", "\""},         {"colon", ":"},             {"less", "<"},
        {"greater", ">"},           {"braceleft", "{"},         {"braceright", "}"},
        {"kp_add", "+"},            {"kp_subtract", "-"},       {"kp_multiply", "*"},
        {"kp_divide", "/"},         {"kp_decimal", "."},        {"kp_equal", "="},
    };
    for (const auto &[name, label] : kKeys) {
        if (lowered == name)
            return label;
    }
    // Function keys and keypad digits.
    if (lowered.size() >= 2 && lowered.front() == 'f'
        && std::all_of(lowered.begin() + 1, lowered.end(), [](unsigned char c) { return std::isdigit(c); }))
        return "F" + lowered.substr(1);
    if (lowered.size() == 4 && lowered.starts_with("kp_") && std::isdigit(static_cast<unsigned char>(lowered[3])))
        return std::string(1, lowered[3]);
    if (key.size() == 1)
        return std::string(1, char(std::toupper(static_cast<unsigned char>(key.front()))));
    return key;
}

} // namespace

std::string DBusMenuPopup::formatShortcut(const std::vector<std::vector<std::string>> &shortcuts)
{
    for (const std::vector<std::string> &keys : shortcuts) {
        std::string modifiers[4];
        std::string key;
        bool hasKey = false;
        for (const std::string &raw : keys) {
            if (raw.empty())
                continue;
            const std::string lowered = trimmedLowered(raw);
            if (lowered.empty())
                continue;
            if (const char *modifier = modifierLabel(lowered)) {
                const int slot = std::string_view(modifier) == "Ctrl" ? 0
                        : std::string_view(modifier) == "Shift"       ? 1
                        : std::string_view(modifier) == "Alt"         ? 2
                                                                      : 3;
                modifiers[slot] = modifier;
                continue;
            }
            hasKey = true;
            key = shortcutKeyLabel(raw, lowered);
        }
        if (!hasKey)
            continue;

        std::string label;
        for (const std::string &part : modifiers) {
            if (part.empty())
                continue;
            if (!label.empty())
                label += '+';
            label += part;
        }
        if (!label.empty())
            label += '+';
        label += key;
        return label;
    }
    return {};
}

void DBusMenuPopup::wire(const std::shared_ptr<State> &state, ui::Menu &menu, int32_t id)
{
    ui::Menu *target = &menu;
    // The token lives in the menu's own closure, so it expires with the menu.
    auto alive = std::make_shared<char>(0);
    state->shown[id] = {target, alive};
    // The exporter fills the menu on aboutToShow, and the
    // rows show what has arrived so far.
    const bool root = id == (state->owner ? state->owner->m_id : -1);
    menu.onAboutToShow = [state, target, id, root, alive] {
        if (!state->dbus)
            return;
        if (root && state->prepared) {
            state->prepared = false;
            state->dbus->opened(id);
        } else {
            state->dbus->aboutToShow(id);
        }
        fill(state, *target, id);
    };
    menu.onClosed = [state, id, root, alive] {
        if (!state->dbus)
            return;
        state->dbus->closed(id);
        if (root && state->owner && state->owner->onClosed)
            state->owner->onClosed();
    };
}

void DBusMenuPopup::update(const std::shared_ptr<State> &state, int32_t id)
{
    if (!state->dbus)
        return;
    const auto it = state->shown.find(id);
    if (it == state->shown.end())
        return;
    if (it->second.alive.expired()) {
        state->shown.erase(it);
        return;
    }
    ui::Menu *menu = it->second.menu;
    if (!menu || !menu->isOpen())
        return;
    const DBusMenuItem *item = state->dbus->item(id);
    // Entries that have not arrived yet stay as they are; the layout that
    // brings them emits menuUpdated again.
    if (!item || !item->childrenLoaded)
        return;
    fill(state, *menu, id);
    menu->itemsChanged();
}

void DBusMenuPopup::fill(const std::shared_ptr<State> &state, ui::Menu &menu, int32_t id)
{
    menu.clear();
    DBusMenu *dbus = state->dbus;
    const DBusMenuItem *parent = dbus ? dbus->item(id) : nullptr;
    if (!parent)
        return;

    std::vector<const DBusMenuItem *> rows;
    for (int32_t childId : parent->children) {
        const DBusMenuItem *child = dbus->item(childId);
        if (!child || !child->visible)
            continue;
        // A separator is only worth a line between two entries.
        if (child->separator && (rows.empty() || rows.back()->separator))
            continue;
        rows.push_back(child);
    }
    while (!rows.empty() && rows.back()->separator)
        rows.pop_back();

    // Rows are counted as the menu counts them, separators included.
    size_t index = 0;
    for (const DBusMenuItem *row : rows) {
        if (row->separator) {
            menu.addSeparator();
            ++index;
            continue;
        }
        // Some exporters put the shortcut after a tab in the label instead
        // of in the shortcut property.
        std::string rawLabel = row->label;
        std::string shortcut = formatShortcut(row->shortcut);
        if (const size_t tab = rawLabel.find('\t'); tab != std::string::npos) {
            if (shortcut.empty()) {
                shortcut = rawLabel.substr(tab + 1);
                const size_t begin = shortcut.find_first_not_of(' ');
                const size_t end = shortcut.find_last_not_of(' ');
                shortcut = begin == std::string::npos ? std::string() : shortcut.substr(begin, end - begin + 1);
            }
            rawLabel.resize(tab);
        }
        const std::string text = plainLabel(rawLabel);
        if (row->hasSubmenu || !row->children.empty()) {
            wire(state, *menu.addSubmenu(text), row->id);
            // Its rows ready for when it opens.
            if (!row->childrenLoaded)
                dbus->refresh(row->id);
        } else {
            const int32_t rowId = row->id;
            menu.addItem(text, [state, rowId] {
                if (state->dbus)
                    state->dbus->activate(rowId);
            }, shortcut);
        }
        menu.setItemEnabled(index, row->enabled);
        menu.setItemChecked(index, row->toggle != DBusMenuItem::Toggle::None && row->toggleState == 1);
        // A name the theme has; a picture of the exporter's own is not shown.
        if (!row->iconName.empty() && !ui::themeIconPath(row->iconName, 22).empty())
            menu.setItemIcon(index, row->iconName);
        ++index;
    }
}

} // namespace Lingmo::Shell
