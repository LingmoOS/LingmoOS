// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>

#include "base/i18n.h"
#include "pages/mouse/mouse.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/slider.h"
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

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::format;
using Lingmo::i18n::tr;

namespace settings {

// Ten steps, one per acceleration curve the compositor has. Speed 0 is the
// fourth and default; below it a step is a third of the range, above it a
// sixth.
static constexpr int kSteps = 9;
static constexpr int kDefaultStep = 3;

static int stepForSpeed(double speed)
{
    return int(std::round(speed < 0 ? kDefaultStep * (1 + speed) : kDefaultStep + speed * (kSteps - kDefaultStep)));
}

static double speedForStep(int step)
{
    return step < kDefaultStep ? double(step) / kDefaultStep - 1 : double(step - kDefaultStep) / (kSteps - kDefaultStep);
}

namespace {

// A plain mouse drawn in the theme's own surfaces: the primary button takes
// the accent side for the left-handed setting, the wheel arrow follows
// natural scrolling, and clicking a button on the drawing lights it up while
// the pointer is held down.
class MousePreview : public View
{
public:
    void setState(bool leftHanded, bool naturalScroll)
    {
        if (m_leftHanded == leftHanded && m_naturalScroll == naturalScroll)
            return;
        m_leftHanded = leftHanded;
        m_naturalScroll = naturalScroll;
        requestPaint();
    }

    SizeF sizeHint() const override { return {150, 108}; }
    bool acceptsPointer() const override { return true; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double w = 58;
        const double h = 88;
        const RectF body{(bounds.width - w) / 2, (bounds.height - h) / 2, w, h};
        const double radius = w / 2;

        painter.fillRoundedRect(body, radius, theme.alternateBackground, themeCorners());
        painter.strokeRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.24 : 0.14),
                                  painter.borderWidth(1), themeCorners());

        const RectF buttons{body.x + 3, body.y + 3, w - 6, h * 0.36};
        const RectF left{buttons.x, buttons.y, buttons.width / 2, buttons.height};
        const RectF right{buttons.x + buttons.width / 2, buttons.y, buttons.width / 2, buttons.height};
        const RectF wheel{body.x + w / 2 - 4, buttons.y + 9, 8, 18};
        // The physical left button is primary unless the mouse is left-handed.
        const int primary = m_leftHanded ? 2 : 0;
        const Color idle = theme.highlight.withAlpha(theme.darkMode ? 0.22 : 0.12);
        const Color active = theme.highlight;

        painter.save();
        painter.clipRoundedRect(body.adjusted(3, 3, -3, -3), radius - 3, themeCorners());
        const auto fillButton = [&](const RectF& area, int button) {
            if (m_pressed == button)
                painter.fillRect(area, active);
            else if (button == primary)
                painter.fillRect(area, idle);
        };
        fillButton(left, 0);
        fillButton(right, 2);
        painter.fillRect({body.x + w / 2 - 0.5, buttons.y, 1, buttons.height}, theme.text.withAlpha(0.14));
        painter.fillRect({buttons.x, buttons.y + buttons.height - 0.5, buttons.width, 1}, theme.text.withAlpha(0.14));
        painter.fillRoundedRect(wheel, 4, m_pressed == 1 ? active : theme.text.withAlpha(0.28));
        const Color arrow = m_pressed == 1 ? theme.highlightedText : theme.background;
        const double ax = wheel.x + wheel.width / 2;
        const double ay = wheel.y + wheel.height / 2;
        if (m_naturalScroll) {
            painter.drawLine({ax - 2.5, ay + 2}, {ax, ay - 1}, arrow, 1.4);
            painter.drawLine({ax, ay - 1}, {ax + 2.5, ay + 2}, arrow, 1.4);
        } else {
            painter.drawLine({ax - 2.5, ay - 2}, {ax, ay + 1}, arrow, 1.4);
            painter.drawLine({ax, ay + 1}, {ax + 2.5, ay - 2}, arrow, 1.4);
        }
        painter.restore();
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button == MouseButton::Right) {
            m_pressed = 2;
            requestPaint();
            return;
        }
        if (event.button != MouseButton::Left)
            return;
        const RectF bounds = localRect();
        const double w = 58;
        const double h = 88;
        const RectF body{(bounds.width - w) / 2, (bounds.height - h) / 2, w, h};
        const RectF buttons{body.x + 3, body.y + 3, w - 6, h * 0.36};
        const RectF wheel{body.x + w / 2 - 4, buttons.y + 9, 8, 18};
        int pressed = -1;
        if (wheel.contains(event.position)) {
            pressed = 1;
        } else if (buttons.contains(event.position)) {
            pressed = event.position.x < body.x + w / 2 ? 0 : 2;
        } else if (body.contains(event.position)) {
            pressed = m_leftHanded ? 2 : 0;
        }
        if (pressed != m_pressed) {
            m_pressed = pressed;
            requestPaint();
        }
    }

    void pointerRelease(const PointerEvent& event) override
    {
        (void)event;
        if (m_pressed != -1) {
            m_pressed = -1;
            requestPaint();
        }
    }

private:
    bool m_leftHanded = false;
    bool m_naturalScroll = false;
    int m_pressed = -1;
};

class MousePage : public Page
{
public:
    explicit MousePage(SettingsWindow& window)
        : Page(window, tr("Mouse"))
    {
        buildHero();

        Section* pointer = content()->addChild<Section>(tr("Pointer"));
        pointer->setName("mouse:pointer");
        m_card = pointer->addChild<Card>(Card::Style::List);
        m_card->setName("mouse:card");
        m_leftHanded = m_card->addChild<SwitchRow>(tr("Left hand"));
        m_leftHanded->setName("mouse:leftHanded");
        m_leftHanded->setLeading<RowIcon>("cursor.svg", accent::blue);
        m_leftHanded->onToggled = [this](bool checked) { m_mouse.setLeftHanded(checked); };
        m_acceleration = m_card->addChild<SwitchRow>(tr("Mouse acceleration"));
        m_acceleration->setLeading<RowIcon>("cursor.svg", accent::purple);
        m_acceleration->onToggled = [this](bool checked) { m_mouse.setAcceleration(checked); };
        m_speed = m_card->addChild<SliderRow>(tr("Pointer speed"));
        m_speed->setName("mouse:speed");
        m_speed->setLeading<RowIcon>("cursor.svg", accent::blue);
        m_speed->setRange(0, kSteps);
        m_speed->setStepSize(1);
        m_speed->slider()->setSnapMode(Slider::SnapMode::SnapAlways);
        m_speed->onMoved = [this](double value) { m_mouse.setPointerAcceleration(speedForStep(int(std::round(value)))); };

        Section* scrolling = content()->addChild<Section>(tr("Scrolling"));
        scrolling->setName("mouse:scrolling");
        Card* scrollCard = scrolling->addChild<Card>(Card::Style::List);
        m_naturalScroll = scrollCard->addChild<SwitchRow>(tr("Natural scrolling"));
        m_naturalScroll->setLeading<RowIcon>("cursor.svg", accent::green);
        m_naturalScroll->onToggled = [this](bool checked) { m_mouse.setNaturalScroll(checked); };

        Section* locate = content()->addChild<Section>(tr("Locate"));
        locate->setName("mouse:locate");
        Card* locatorCard = locate->addChild<Card>(Card::Style::List);
        m_locator = locatorCard->addChild<SwitchRow>(tr("Shake pointer to locate"));
        m_locator->setName("mouse:shakeToLocate");
        m_locator->setLeading<RowIcon>("cursor.svg", accent::orange);
        m_locator->onToggled = [this](bool checked) { m_mouse.setShakeToLocate(checked); };
        locate->addChild<Footnote>(tr("Shake the pointer quickly to make it grow and stand out on screen."));

        m_changed = m_mouse.changed().connect([this] { update(); });
        update();
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("mouse:hero");

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_preview = row->addChild<MousePreview>();
        m_preview->setName("mouse:preview");
        m_preview->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Pointer device"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        Label* title = text->addChild<Label>(tr("Mouse"));
        title->setName("mouse:hero-title");
        title->setFontSize(metrics::points(15));
        title->setWeight(700);
        title->setLayoutHints({.fillWidth = true});

        m_subtitle = text->addChild<Label>();
        m_subtitle->setName("mouse:hero-subtitle");
        m_subtitle->setFontSize(metrics::points(9));
        m_subtitle->setColor(ColorId::DisabledText);
        m_subtitle->setElide(Label::Elide::Right);
        m_subtitle->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_handChip = chips->addChild<HeroChip>();
        m_handChip->setName("mouse:chip-hand");
        m_speedChip = chips->addChild<HeroChip>();
        m_speedChip->setName("mouse:chip-speed");
        m_speedChip->setTone(accent::green);
        m_accelerationChip = chips->addChild<HeroChip>();
        m_accelerationChip->setName("mouse:chip-acceleration");
        m_accelerationChip->setTone(accent::orange);
    }

    void update()
    {
        const bool available = m_mouse.isAvailable();
        m_locator->setEnabled(m_mouse.locatorAvailable());
        m_locator->setChecked(m_mouse.shakeToLocate());
        m_card->setEnabled(available);
        m_leftHanded->setChecked(m_mouse.leftHanded());
        m_naturalScroll->setChecked(m_mouse.naturalScroll());
        m_acceleration->setChecked(m_mouse.acceleration());
        m_speed->setValue(stepForSpeed(m_mouse.pointerAcceleration()));

        m_preview->setState(m_mouse.leftHanded(), m_mouse.naturalScroll());
        m_subtitle->setText(available ? tr("Connected and ready to use") : tr("No mouse is connected"));
        m_handChip->setText(m_mouse.leftHanded() ? tr("Left hand") : tr("Right hand"));
        m_speedChip->setText(format(tr("Speed {percent}%"),
                                    {{"percent", std::to_string(int(std::lround(m_speed->value() * 100 / kSteps)))}}));
        m_accelerationChip->setText(m_mouse.acceleration() ? tr("Acceleration on") : tr("Acceleration off"));
    }

    Mouse m_mouse;
    base::Subscription m_changed;
    HeroCard* m_hero = nullptr;
    MousePreview* m_preview = nullptr;
    Label* m_subtitle = nullptr;
    HeroChip* m_handChip = nullptr;
    HeroChip* m_speedChip = nullptr;
    HeroChip* m_accelerationChip = nullptr;
    Card* m_card;
    SwitchRow* m_leftHanded;
    SwitchRow* m_locator;
    SwitchRow* m_naturalScroll;
    SwitchRow* m_acceleration;
    SliderRow* m_speed;
};

} // namespace

static const PageRegistration registration("mouse", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<MousePage>(window);
});

} // namespace settings
