// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "base/i18n.h"
#include "base/dbus.h"
#include "ui/button.h"
#include "pages/input/checkrow.h"
#include "pages/keyboard/inputmethod.h"
#include "pages/keyboard/keyboard.h"
#include "ui/label.h"
#include "ui/keys.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/hero.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "widgets/sliderrow.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::tr;
using Lingmo::i18n::trc;

namespace settings {

// Slider stops, slowest first, in milliseconds.
static const std::vector<int> kRepeatDelays{1500, 1000, 750, 500, 400, 300, 250, 200, 150};
static const std::vector<int> kRepeatIntervals{500, 250, 100, 67, 50, 40, 33, 25, 20};

static int nearestStop(const std::vector<int>& stops, int value)
{
    size_t best = 0;
    for (size_t i = 1; i < stops.size(); ++i) {
        if (std::abs(stops[i] - value) < std::abs(stops[best] - value))
            best = i;
    }
    return int(best);
}

namespace {

// A wrapped secondary text in a padded card.
class NoteCard : public Card
{
public:
    explicit NoteCard(std::string text)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setWrap(true);
        m_label->setLayoutHints({.fillWidth = true});
    }

protected:
    void layout() override
    {
        m_label->setColor(Theme::current().disabledText);
        Card::layout();
    }

private:
    Label* m_label;
};

// One keycap in the keyboard view: a rounded key with its label, lit in the
// accent colour while it is held down.
class KeyCap : public View
{
public:
    KeyCap(std::string label, double units)
        : m_labelText(std::move(label))
        , m_units(units)
    {
        m_label = addChild<Label>(m_labelText);
        m_label->setFontSize(metrics::points(5.5));
        m_label->setWeight(500);
        m_label->setTextAlignment(Label::TextAlignment::Center);
    }

    double units() const { return m_units; }

    void setLabel(std::string text)
    {
        if (m_labelText == text)
            return;
        m_labelText = std::move(text);
        m_label->setText(m_labelText);
        requestLayout();
    }

    void setPressed(bool pressed)
    {
        if (m_pressed == pressed)
            return;
        m_pressed = pressed;
        requestLayout();
        requestPaint();
    }

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        m_label->setColor(m_pressed ? Color::rgb(0xFFFFFF) : theme.text.withAlpha(0.92));
        const double height = m_label->sizeHint().height;
        m_label->setGeometry({0, (geometry().height - height) / 2, geometry().width, height});
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const Color fill = m_pressed ? theme.highlight : theme.background;
        painter.fillRoundedRect(bounds, 3, fill);
        if (!m_pressed)
            painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), 2.5,
                                      theme.text.withAlpha(theme.darkMode ? 0.22 : 0.12),
                                      painter.borderWidth(1));
    }

private:
    std::string m_labelText;
    double m_units;
    bool m_pressed = false;
    Label* m_label = nullptr;
};

// The live keyboard: a compact keyboard view with real key labels. Keys
// pressed on the physical keyboard, or held with the pointer on the drawing,
// light up in the accent colour until they are released.
class KeyboardPreview : public View
{
public:
    KeyboardPreview()
    {
        buildRows();
    }

    void setConvention(const std::string& convention)
    {
        if (m_convention == convention)
            return;
        m_convention = convention;
        const bool command = convention == "command";
        if (m_superKey)
            m_superKey->setLabel(command ? "Cmd" : "Super");
        if (m_altKey)
            m_altKey->setLabel(command ? "Opt" : "Alt");
        requestPaint();
    }

    SizeF sizeHint() const override { return {236, 116}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    bool handleKeyPress(const KeyEvent& event)
    {
        const uint32_t code = normalize(event.key);
        if (!code || std::find(m_codes.begin(), m_codes.end(), code) == m_codes.end())
            return false;
        m_held.insert(code);
        updateModifiers(event.modifiers);
        updatePressed();
        // Tab still moves focus, so keyboard navigation keeps working.
        return event.key != key::Tab;
    }

    bool handleKeyRelease(const KeyEvent& event)
    {
        const uint32_t code = normalize(event.key);
        if (!code || std::find(m_codes.begin(), m_codes.end(), code) == m_codes.end())
            return false;
        m_held.erase(code);
        updateModifiers(event.modifiers);
        updatePressed();
        return event.key != key::Tab;
    }

protected:
    void layout() override
    {
        const double padX = 9;
        const double padY = 8;
        const double gap = 2.5;
        const RectF deck{4, 6, geometry().width - 8, geometry().height - 12};
        const double rowHeight = (deck.height - 2 * padY - 4 * gap) / 5;
        m_keyRects.clear();
        for (size_t row = 0; row < m_rows.size(); ++row) {
            double totalUnits = 0;
            for (KeyCap* key : m_rows[row])
                totalUnits += key->units();
            const double usable = deck.width - 2 * padX;
            const double unit = (usable - gap * double(m_rows[row].size() - 1)) / totalUnits;
            double x = deck.x + padX;
            const double y = deck.y + padY + row * (rowHeight + gap);
            for (KeyCap* key : m_rows[row]) {
                const double width = unit * key->units();
                key->setGeometry({x, y, width, rowHeight});
                m_keyRects.push_back({key, {x, y, width, rowHeight}});
                x += width + gap;
            }
        }
        if (!m_focusRequested && window() && isVisible()) {
            m_focusRequested = true;
            setFocus(FocusReason::Other);
        }
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const RectF deck{4, 6, bounds.width - 8, bounds.height - 12};
        painter.fillRoundedRect(deck, 10, theme.alternateBackground, themeCorners());
        painter.strokeRoundedRect(deck.adjusted(0.5, 0.5, -0.5, -0.5), 9.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.22 : 0.12),
                                  painter.borderWidth(1), themeCorners());
        if (hasVisibleFocus()) {
            painter.strokeRoundedRect(deck.adjusted(-2.5, -2.5, 2.5, 2.5), 12,
                                      theme.highlight.withAlpha(0.55), painter.borderWidth(2), themeCorners());
        }
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;
        setFocus(FocusReason::Mouse);
        const uint32_t code = keyAt(event.position);
        if (code) {
            m_pointerKey = code;
            updatePressed();
        }
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;
        if (m_pointerKey) {
            m_pointerKey = 0;
            updatePressed();
        }
    }

    void focusOut() override
    {
        if (!m_held.empty() || m_pointerKey || m_ctrl || m_shift || m_alt || m_super) {
            m_held.clear();
            m_pointerKey = 0;
            m_ctrl = m_shift = m_alt = m_super = false;
            updatePressed();
        }
        requestPaint();
    }

    void focusIn(FocusReason) override { requestPaint(); }

private:
    static constexpr uint32_t kBack = 0xff08;
    static constexpr uint32_t kTab = 0xff09;
    static constexpr uint32_t kEnter = 0xff0d;
    static constexpr uint32_t kShift = 0xffe1;
    static constexpr uint32_t kCtrl = 0xffe3;
    static constexpr uint32_t kCaps = 0xffe5;
    static constexpr uint32_t kAlt = 0xffe9;
    static constexpr uint32_t kSuper = 0xffeb;

    static uint32_t normalize(uint32_t key)
    {
        if (key >= 'A' && key <= 'Z')
            return key - 'A' + 'a';
        switch (key) {
        case 0xffe1: case 0xffe2: return kShift;
        case 0xffe3: case 0xffe4: return kCtrl;
        case 0xffe9: case 0xffea: return kAlt;
        case 0xffeb: case 0xffec: return kSuper;
        case 0xffe5: return kCaps;
        case 0xff0d: case 0xff8d: return kEnter;
        case 0xff09: return kTab;
        case 0xff08: return kBack;
        default: return key;
        }
    }

    void buildRows()
    {
        const auto addRow = [this](std::vector<std::pair<std::string, double>> defs,
                                   std::vector<uint32_t> codes) {
            std::vector<KeyCap*> row;
            for (size_t i = 0; i < defs.size(); ++i) {
                KeyCap* key = addChild<KeyCap>(defs[i].first, defs[i].second);
                row.push_back(key);
                m_codes.push_back(codes[i]);
            }
            m_rows.push_back(row);
        };
        addRow({{"1", 1}, {"2", 1}, {"3", 1}, {"4", 1}, {"5", 1}, {"6", 1}, {"7", 1}, {"8", 1},
                {"9", 1}, {"0", 1}, {"-", 1}, {"=", 1}, {"Back", 2}},
               {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', kBack});
        addRow({{"Tab", 1.5}, {"Q", 1}, {"W", 1}, {"E", 1}, {"R", 1}, {"T", 1}, {"Y", 1}, {"U", 1},
                {"I", 1}, {"O", 1}, {"P", 1}, {"[", 1}, {"]", 1}, {"\\", 1.5}},
               {kTab, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\\'});
        addRow({{"Caps", 1.75}, {"A", 1}, {"S", 1}, {"D", 1}, {"F", 1}, {"G", 1}, {"H", 1}, {"J", 1},
                {"K", 1}, {"L", 1}, {";", 1}, {"'", 1}, {"Enter", 2.25}},
               {kCaps, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', kEnter});
        addRow({{"Shift", 2.25}, {"Z", 1}, {"X", 1}, {"C", 1}, {"V", 1}, {"B", 1}, {"N", 1}, {"M", 1},
                {",", 1}, {".", 1}, {"/", 1}, {"Shift", 2.75}},
               {kShift, 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', kShift});
        addRow({{"Ctrl", 1.5}, {"Super", 1.5}, {"Space", 9}, {"Alt", 1.5}, {"Ctrl", 1.5}},
               {kCtrl, kSuper, ' ', kAlt, kCtrl});
        // Remember the modifier keys whose captions follow the convention.
        m_superKey = m_rows[4][1];
        m_altKey = m_rows[4][3];
    }

    uint32_t keyAt(PointF position) const
    {
        for (const auto& [key, rect] : m_keyRects) {
            if (rect.contains(position)) {
                // Find the code by pointer identity across rows.
                size_t flat = 0;
                for (const auto& row : m_rows) {
                    for (KeyCap* candidate : row) {
                        if (candidate == key)
                            return m_codes[flat];
                        ++flat;
                    }
                }
            }
        }
        return 0;
    }

    void updateModifiers(uint32_t modifiers)
    {
        m_shift = (modifiers & ShiftModifier) != 0;
        m_ctrl = (modifiers & ControlModifier) != 0;
        m_alt = (modifiers & AltModifier) != 0;
        m_super = (modifiers & SuperModifier) != 0;
    }

    bool isActive(uint32_t code) const
    {
        if (m_held.contains(code) || m_pointerKey == code)
            return true;
        if (code == kCtrl && m_ctrl)
            return true;
        if (code == kShift && m_shift)
            return true;
        if (code == kAlt && m_alt)
            return true;
        if (code == kSuper && m_super)
            return true;
        return false;
    }

    void updatePressed()
    {
        size_t flat = 0;
        for (auto& row : m_rows) {
            for (KeyCap* key : row) {
                key->setPressed(isActive(m_codes[flat]));
                ++flat;
            }
        }
        requestPaint();
    }

    std::string m_convention = "pc";
    std::vector<std::vector<KeyCap*>> m_rows;
    std::vector<uint32_t> m_codes;
    std::vector<std::pair<KeyCap*, RectF>> m_keyRects;
    std::set<uint32_t> m_held;
    uint32_t m_pointerKey = 0;
    bool m_ctrl = false;
    bool m_shift = false;
    bool m_alt = false;
    bool m_super = false;
    bool m_focusRequested = false;
    KeyCap* m_superKey = nullptr;
    KeyCap* m_altKey = nullptr;
};

class KeyboardPage : public Page
{
public:
    explicit KeyboardPage(SettingsWindow& window)
        : Page(window, tr("Keyboard"))
    {
        buildHero();

        auto* screenSection = content()->addChild<Section>(tr("Screen keyboard"));
        auto* screenCard = screenSection->addChild<Card>(Card::Style::List);
        auto* screenRow = screenCard->addChild<ListRow>(tr("Type using the mouse or touch screen"));
        screenRow->setInteractive(false);
        screenRow->setLeading<RowIcon>("keyboard.svg", accent::purple);
        m_screenButton = screenRow->addContent<Button>(tr("Show keyboard"));
        m_screenButton->setName("keyboard:screen-keyboard");
        m_screenButton->setEnabled(false);
        m_screenButton->onClicked = [this] {
            auto* bus = base::dbus::Connection::session();
            if (!bus) return;
            base::dbus::Proxy keyboard(bus, "org.lingmo.ScreenKeyboard", "/org/lingmo/ScreenKeyboard", "org.lingmo.ScreenKeyboard");
            m_screenRequest = keyboard.callAsync("show", [this](const base::dbus::Reply& reply) {
                if (reply.isError()) m_screenNote->setText(tr("Screen keyboard is unavailable. Start a Lingmo desktop session."));
            });
        };
        m_screenNote = screenSection->addChild<Footnote>(tr("Super+Ctrl+K toggles the keyboard. Select an input field before typing."));
        if (auto* bus = base::dbus::Connection::session())
            m_screenWatch = bus->watchName("org.lingmo.ScreenKeyboard", [this](const std::string& owner) {
                m_screenButton->setEnabled(!owner.empty());
                m_screenNote->setText(owner.empty() ? tr("Screen keyboard is unavailable. Start a Lingmo desktop session.")
                    : tr("Super+Ctrl+K toggles the keyboard. Select an input field before typing."));
            });

        Section* inputMethods = content()->addChild<Section>(tr("Input method"));
        m_noInputMethods = inputMethods->addChild<NoteCard>(
                tr("Input methods can only be selected in a Lingmo Wayland session."));
        m_inputMethodCard = inputMethods->addChild<Card>(Card::Style::List);
        m_inputMethodCard->setName("keyboard:inputMethods");
        m_notRunning = inputMethods->addChild<Footnote>(tr("The selected input method is not running."));
        m_restartNote = inputMethods->addChild<Footnote>(
                tr("Applications started before the input method may need to be restarted."));
        m_restartNote->setOpacity(0.8);

        m_shortcutKey = content()->addChild<Section>(tr("Shortcut key"));
        Card* conventions = m_shortcutKey->addChild<Card>(Card::Style::List);
        m_pc = conventions->addChild<CheckRow>(trc("key", "Ctrl"));
        m_pc->onClicked = [this] { m_keyboard.setShortcutConvention("pc"); };
        m_command = conventions->addChild<CheckRow>(trc("key", "Command"));
        m_command->onClicked = [this] { m_keyboard.setShortcutConvention("command"); };
        m_conventionNote = m_shortcutKey->addChild<Footnote>();

        Section* navigationSection = content()->addChild<Section>(tr("Layout and shortcuts"));
        Card* navigation = navigationSection->addChild<Card>(Card::Style::List);
        m_layout = navigation->addChild<NavigationItem>(tr("Layout"));
        m_layout->setLeading<RowIcon>("keyboard.svg", accent::blue);
        m_layout->onClicked = [&window] { window.pushPage("keyboardlayout"); };
        NavigationItem* shortcuts = navigation->addChild<NavigationItem>(tr("Keyboard Shortcuts"));
        shortcuts->setLeading<RowIcon>("keyboard.svg", accent::orange);
        shortcuts->onClicked = [&window] { window.pushPage("shortcuts"); };

        m_repeatCard = content()->addChild<Card>(Card::Style::List);
        m_repeatCard->setName("keyboard:repeat");
        m_repeat = m_repeatCard->addChild<SwitchRow>(tr("Key repeat"));
        m_repeat->setLeading<RowIcon>("keyboard.svg", accent::green);
        m_repeat->onToggled = [this](bool checked) { m_keyboard.setRepeatEnabled(checked); };
        m_delay = m_repeatCard->addChild<SliderRow>(tr("Delay until repeat"));
        m_delay->setLeading<RowIcon>("keyboard.svg", accent::green);
        m_delay->setRange(0, double(kRepeatDelays.size() - 1));
        m_delay->setStepSize(1);
        m_delay->onMoved = [this](double value) { m_keyboard.setRepeatDelay(kRepeatDelays[size_t(std::round(value))]); };
        m_rate = m_repeatCard->addChild<SliderRow>(tr("Repeat rate"));
        m_rate->setLeading<RowIcon>("keyboard.svg", accent::green);
        m_rate->setRange(0, double(kRepeatIntervals.size() - 1));
        m_rate->setStepSize(1);
        m_rate->onMoved = [this](double value) {
            m_keyboard.setRepeatInterval(kRepeatIntervals[size_t(std::round(value))]);
        };

        m_inputMethodChanged = m_inputMethod.changed().connect([this] { updateInputMethods(); });
        m_keyboardChanged = m_keyboard.changed().connect([this] { updateKeyboard(); });
        updateInputMethods();
        updateKeyboard();
    }

private:
protected:
    bool keyPress(const KeyEvent& event) override
    {
        if (m_preview && m_preview->handleKeyPress(event))
            return true;
        return Page::keyPress(event);
    }

    bool keyRelease(const KeyEvent& event) override
    {
        if (m_preview && m_preview->handleKeyRelease(event))
            return true;
        return Page::keyRelease(event);
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("keyboard:hero");

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_preview = row->addChild<KeyboardPreview>();
        m_preview->setName("keyboard:preview");
        m_preview->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Input device"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        m_heroTitle = text->addChild<Label>();
        m_heroTitle->setName("keyboard:hero-title");
        m_heroTitle->setFontSize(metrics::points(15));
        m_heroTitle->setWeight(700);
        m_heroTitle->setElide(Label::Elide::Right);
        m_heroTitle->setLayoutHints({.fillWidth = true});

        m_heroSubtitle = text->addChild<Label>();
        m_heroSubtitle->setName("keyboard:hero-subtitle");
        m_heroSubtitle->setFontSize(metrics::points(9));
        m_heroSubtitle->setColor(ColorId::DisabledText);
        m_heroSubtitle->setElide(Label::Elide::Right);
        m_heroSubtitle->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_layoutChip = chips->addChild<HeroChip>();
        m_layoutChip->setName("keyboard:chip-layout");
        m_conventionChip = chips->addChild<HeroChip>();
        m_conventionChip->setName("keyboard:chip-convention");
        m_conventionChip->setTone(accent::purple);
        m_repeatChip = chips->addChild<HeroChip>();
        m_repeatChip->setName("keyboard:chip-repeat");
        m_repeatChip->setTone(accent::green);
    }

    void updateInputMethods()
    {
        const bool available = m_inputMethod.isAvailable();
        const std::string current = m_inputMethod.current();
        m_noInputMethods->setVisible(!available);
        m_inputMethodCard->setVisible(available);
        m_notRunning->setVisible(available && !current.empty() && !m_inputMethod.isRunning());
        m_restartNote->setVisible(available);

        std::vector<InputMethod::Method> methods{{"", tr("None"), ""}};
        methods.insert(methods.end(), m_inputMethod.methods().begin(), m_inputMethod.methods().end());
        std::vector<std::string> ids;
        for (const InputMethod::Method& method : methods)
            ids.push_back(method.id);
        if (ids != m_methodIds) {
            while (!m_inputMethodCard->children().empty())
                m_inputMethodCard->takeChild(m_inputMethodCard->children().back().get());
            m_methodRows.clear();
            for (const InputMethod::Method& method : methods) {
                CheckRow* row = m_inputMethodCard->addChild<CheckRow>(method.name);
                row->setIcon(method.icon.empty() ? "input-keyboard" : method.icon);
                row->onClicked = [this, id = method.id] { m_inputMethod.select(id); };
                m_methodRows.push_back(row);
            }
            m_methodIds = ids;
        }
        for (size_t i = 0; i < m_methodRows.size(); ++i)
            m_methodRows[i]->setChecked(m_methodIds[i] == current);
    }

    void updateKeyboard()
    {
        const bool available = m_keyboard.isAvailable();
        const std::string convention = m_keyboard.shortcutConvention();
        m_shortcutKey->setVisible(available);
        m_pc->setChecked(convention == "pc");
        m_command->setChecked(convention == "command");
        m_conventionNote->setText(
                convention == "command"
                        ? tr("The key next to the space bar works as Command and the one beside it as Option, on "
                             "any keyboard: Command+C copies, Command+Tab switches windows, Command+Q quits. The "
                             "shortcuts can be changed in Keyboard Shortcuts.")
                        : tr("Ctrl is the shortcut key and Alt switches windows. The shortcuts can be changed in "
                             "Keyboard Shortcuts."));
        m_layout->setVisible(available);
        m_layout->setValue(m_keyboard.layoutName());
        m_repeatCard->setVisible(available);
        const bool repeat = m_keyboard.repeatEnabled();
        m_repeat->setChecked(repeat);
        m_delay->setEnabled(repeat);
        m_delay->setValue(nearestStop(kRepeatDelays, m_keyboard.repeatDelay()));
        m_rate->setEnabled(repeat);
        m_rate->setValue(nearestStop(kRepeatIntervals, m_keyboard.repeatInterval()));

        m_preview->setConvention(convention);
        const std::string layoutName = m_keyboard.layoutName();
        m_heroTitle->setText(layoutName.empty() ? tr("Keyboard") : layoutName);
        m_heroSubtitle->setText(available ? (convention == "command" ? tr("Command is the shortcut key")
                                                                     : tr("Ctrl is the shortcut key"))
                                          : tr("No keyboard service is running"));
        m_layoutChip->setVisible(!layoutName.empty());
        m_layoutChip->setText(layoutName);
        m_conventionChip->setText(convention == "command" ? trc("key", "Command") : trc("key", "Ctrl"));
        m_repeatChip->setText(repeat ? tr("Key repeat on") : tr("Key repeat off"));
    }

    HeroCard* m_hero = nullptr;
    KeyboardPreview* m_preview = nullptr;
    Label* m_heroTitle = nullptr;
    Label* m_heroSubtitle = nullptr;
    HeroChip* m_layoutChip = nullptr;
    HeroChip* m_conventionChip = nullptr;
    HeroChip* m_repeatChip = nullptr;
    Button* m_screenButton;
    Footnote* m_screenNote;
    base::dbus::NameWatch m_screenWatch;
    base::dbus::PendingCall m_screenRequest;
    InputMethod m_inputMethod;
    Keyboard m_keyboard;
    base::Subscription m_inputMethodChanged;
    base::Subscription m_keyboardChanged;
    NoteCard* m_noInputMethods;
    Card* m_inputMethodCard;
    Footnote* m_notRunning;
    Footnote* m_restartNote;
    std::vector<std::string> m_methodIds;
    std::vector<CheckRow*> m_methodRows;
    Section* m_shortcutKey;
    CheckRow* m_pc;
    CheckRow* m_command;
    Footnote* m_conventionNote;
    NavigationItem* m_layout;
    Card* m_repeatCard;
    SwitchRow* m_repeat;
    SliderRow* m_delay;
    SliderRow* m_rate;
};

} // namespace

static const PageRegistration registration("keyboard", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<KeyboardPage>(window);
});

} // namespace settings
