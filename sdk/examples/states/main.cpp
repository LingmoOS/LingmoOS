// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The controls the toolkit animates, in the states a change is judged by:
// idle, hover, pressed, focused and disabled, in both style levels.
//
// `--capture=<dir>` renders the page headless into PNGs, one per state, so a
// control change can be looked at without a session:
//
//   lingmo-sdk-states --capture=preview
//
// The pointer states are driven through TestInput, the same path the widgets
// take from a real pointer, and the frames are advanced by fixed steps so the
// ripple is caught at the same phase on every run.

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "base/event_loop.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/check_box.h"
#include "ui/combo_box.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/progress_bar.h"
#include "ui/search_field.h"
#include "ui/segmented_control.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/test_input.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "ui/window_tab_bar.h"

using namespace Lingmo::UI;

namespace {

constexpr double kWidth = 720;
// The frame time the captures advance from, so every run shows the same phase.
constexpr uint64_t kFrameNs = 1000000000;
constexpr uint64_t kMs = 1000000;
// Detail for viewing a control's edge light and its ripple.
constexpr double kScale = 2.0;

enum class Mode { Idle, Hover, Press, ComboHover, ComboOpen };

// The page: one row per control family, plus the controls the pointer and the
// keyboard work. `group` owns the radio group the rows point at.
struct Page
{
    std::unique_ptr<View> root;
    std::shared_ptr<ButtonGroup> group;
    Button *hero = nullptr;
    Button *focused = nullptr;
    ComboBox *combo = nullptr;
    double height = 0;
};

Label *heading(Column *column, const std::string &text)
{
    Label *label = column->addChild<Label>(text);
    label->setWeight(600);
    return label;
}

Row *row(Column *column)
{
    Row *line = column->addChild<Row>();
    line->setSpacing(Theme::current().largeSpacing);
    line->setLayoutHints({.fillWidth = true});
    return line;
}

// Content under glass: a band of colour and light with the glass control on
// top of it. On a flat page the backdrop and the page are the same colour, so
// a glass control looks like a plain pill; here the button has something to
// show through itself, which is the whole point of the material.
class GlassOverContent : public View
{
public:
    GlassOverContent()
    {
        m_button = addChild<Button>("玻璃压在内容上");
    }

    SizeF sizeHint() const override { return {0, 92}; }

protected:
    void layout() override
    {
        const RectF bounds = localRect();
        m_button->setGeometry({std::round((bounds.width - 200) / 2), 30, 200, 32});
    }

    void paint(Painter& painter) override
    {
        const RectF bounds = localRect();
        painter.fillRoundedRect(bounds, 12,
                                LinearGradient::vertical(bounds, Color{0x2F, 0x6B, 0xFF},
                                                         Color{0xB4, 0x3F, 0xD8}),
                                Corners::Circular);
        // Bands stand in for text and pictures: a blur has to have something to
        // blur, and a flat fill would look the same blurred or not.
        const Color ink{255, 255, 255, 150};
        painter.fillRoundedRect({24, 16, 320, 10}, 5, ink, Corners::Circular);
        painter.fillRoundedRect({24, 34, 520, 10}, 5, ink.withAlpha(0.5), Corners::Circular);
        painter.fillRoundedRect({24, 66, 240, 10}, 5, ink.withAlpha(0.75), Corners::Circular);
    }

private:
    Button* m_button = nullptr;
};

Page buildPage()
{
    Page page;
    page.group = std::make_shared<ButtonGroup>();

    auto root = std::make_unique<Column>();
    root->setMargins(Margins::all(24));
    root->setSpacing(14);
    Column *body = root.get();

    heading(body, "按钮");
    Row *buttons = row(body);
    buttons->addChild<Button>("普通");
    buttons->addChild<Button>("禁用")->setEnabled(false);
    page.focused = buttons->addChild<Button>("聚焦");

    // Wide enough for the ripple to be seen as a circle rather than a wash.
    Row *rippleRow = row(body);
    page.hero = rippleRow->addChild<Button>("按住看涟漪");
    page.hero->setLayoutHints({.fillWidth = true});

    body->addChild<GlassOverContent>()->setLayoutHints({.fillWidth = true});

    heading(body, "开关");
    Row *toggles = row(body);
    toggles->addChild<Switch>("关闭");
    toggles->addChild<Switch>("开启")->setChecked(true);
    toggles->addChild<Switch>("禁用")->setEnabled(false);
    Row *checks = row(body);
    checks->addChild<CheckBox>("未选");
    checks->addChild<CheckBox>("已选")->setChecked(true);
    Row *radios = row(body);
    RadioButton *chosen = radios->addChild<RadioButton>("选项一");
    chosen->setGroup(page.group.get());
    chosen->setChecked(true);
    radios->addChild<RadioButton>("选项二")->setGroup(page.group.get());

    heading(body, "数值");
    Slider *slider = body->addChild<Slider>();
    slider->setValue(0.4);
    slider->setLayoutHints({.fillWidth = true});
    ProgressBar *progress = body->addChild<ProgressBar>();
    progress->setValue(0.65);
    progress->setLayoutHints({.fillWidth = true});
    Row *busy = row(body);
    busy->addChild<BusyIndicator>();
    busy->addChild<Label>("处理中");

    heading(body, "选择");
    Row *choices = row(body);
    choices->addChild<SegmentedControl>(std::vector<std::string>{"Day", "Week", "Month"});
    page.combo = choices->addChild<ComboBox>(std::vector<std::string>{"自动", "浅色", "深色"});
    // The resting, the hovered and the disabled trigger, side by side: a
    // pop-up button that is greyed or that shows no hover is a dead control.
    Row *pickers = row(body);
    pickers->addChild<ComboBox>(std::vector<std::string>{"英文", "中文"});
    pickers->addChild<ComboBox>(std::vector<std::string>{"禁用"})->setEnabled(false);

    heading(body, "文本");
    SearchField *search = body->addChild<SearchField>("搜索");
    search->setLayoutHints({.fillWidth = true});
    TextField *field = body->addChild<TextField>();
    field->setText("已输入的内容");
    field->setLayoutHints({.fillWidth = true});

    heading(body, "导航");
    TabBar *tabs = body->addChild<TabBar>(std::vector<std::string>{"通用", "显示", "声音"});
    tabs->setLayoutHints({.fillWidth = true});

    page.height = root->heightForWidth(kWidth);
    page.root = std::move(root);
    return page;
}

// Renders the page in one state. The pointer works the hero button, which is
// the first one on the page: hover and press are the same gesture a person
// makes, not a flag set on the view.
bool render(const std::string &path, const Theme &theme, Mode mode)
{
    Theme::setCurrent(theme);
    Window window;
    window.setScale(kScale);
    Page page = buildPage();
    window.setContentView(std::move(page.root));
    window.resize({kWidth, std::ceil(page.height)});
    window.show();
    // An active window, as the compositor would say; the focus ring and the
    // hover shading both wait for it.
    TestInput::configure(window, 0, 0, {.activated = true});
    // The activation is scheduled rather than applied, and focus rings and
    // hover shading wait for it: run the pending work before grabbing.
    Application::instance()->loop().dispatch();
    // Settles the layout before anything is placed on it.
    window.grab(kFrameNs);
    TestInput::setKeyboardFocus(window, true);
    if (page.focused)
        page.focused->setFocus(FocusReason::Keyboard);

    if (mode != Mode::Idle) {
        // The dropdown's own states: hover, and the list open with the trigger
        // held down. Both go through the pointer, as a person would.
        View *target = page.hero;
        if (mode == Mode::ComboHover || mode == Mode::ComboOpen)
            target = page.combo;
        const RectF box = target->geometry();
        const PointF centre = target->parent()->mapToWindow(
                {box.x + box.width / 2, box.y + box.height / 2});
        TestInput::movePointer(window, centre);
        // The frame that anchors the hover spring; it settles about a quarter
        // of a second after it, which the capture below is well past.
        window.grab(kFrameNs + 200 * kMs);
        if (mode == Mode::ComboOpen) {
            TestInput::click(window, centre);
            const Image shot = window.grab(kFrameNs + 800 * kMs);
            // The list is a window of its own, so the page shows the trigger
            // held down and the list is grabbed beside it.
            for (Window *other : Application::instance()->windows()) {
                if (other == &window || other->size().width <= 0 || other->size().height <= 0)
                    continue;
                other->grab(kFrameNs + 800 * kMs)
                        .savePng(path.substr(0, path.size() - 4) + "-list.png");
            }
            return shot.savePng(path);
        }
        if (mode == Mode::Press) {
            TestInput::press(window, centre);
            // The next frame anchors the ripple spring, so the capture below
            // catches it halfway out rather than already filling the button.
            window.grab(kFrameNs + 260 * kMs);
            // The wavefront is a ring that dims as it travels: 40ms into the
            // sweep is where it reads most clearly.
            return window.grab(kFrameNs + 300 * kMs).savePng(path);
        }
    }

    return window.grab(kFrameNs + 800 * kMs).savePng(path);
}

int capture(const std::string &directory)
{
    const Theme light = Theme::current();
    Theme glass = light;
    glass.controlStyle = 1;

    int failures = 0;
    const auto shot = [&](const char *name, const Theme &theme, Mode mode) {
        const std::string path = directory + "/states-" + name + ".png";
        if (!render(path, theme, mode)) {
            fprintf(stderr, "lingmo-sdk-states: cannot write %s\n", path.c_str());
            ++failures;
        }
    };

    shot("classic-idle", light, Mode::Idle);
    shot("classic-hover", light, Mode::Hover);
    shot("classic-press", light, Mode::Press);
    shot("glass-idle", glass, Mode::Idle);
    shot("glass-press", glass, Mode::Press);
    shot("glass-combo-hover", glass, Mode::ComboHover);
    shot("glass-combo-open", glass, Mode::ComboOpen);

    Theme::setCurrent(light);
    return failures ? 1 : 0;
}

} // namespace

int main(int argc, char **argv)
{
    std::string captureDirectory;
    bool dark = false;
    bool glass = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument.starts_with("--capture="))
            captureDirectory = argument.substr(10);
        else if (argument == "--dark")
            dark = true;
        else if (argument == "--glass")
            glass = true;
    }

    // The style flags apply to a capture as well: a screenshot is the only way
    // to look at the dark theme without a session.
    const auto applyStyle = [&] {
        if (dark)
            Theme::setCurrent(Theme::dark());
        if (glass) {
            Theme theme = Theme::current();
            theme.controlStyle = 1;
            Theme::setCurrent(theme);
        }
    };

    if (!captureDirectory.empty()) {
        Application application(argc, argv, Application::Platform::Headless);
        applyStyle();
        return capture(captureDirectory);
    }

    Application application(argc, argv);
    applyStyle();

    Window window;
    window.setTitle("Control States");
    Page page = buildPage();
    window.resize({kWidth, std::ceil(page.height)});
    window.setContentView(std::move(page.root));
    window.addShortcut(ControlModifier, key::letter('q'), [&application] { application.quit(); });
    window.show();
    return application.run();
}
