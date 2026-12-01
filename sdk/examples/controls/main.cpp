// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The controls the states page does not show: the header's buttons and tab
// bar, the sidebar, a settings row, a list, a text area, dialog buttons and a
// menu. The states page stays the place where the animated controls are judged
// state by state; this one is for the rest, so that a change to a token or a
// material can be looked at on every surface that uses it.
//
//   lingmo-sdk-controls --capture=preview [--glass] [--dark]

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "base/event_loop.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/dialog_window.h"
#include "ui/header_button.h"
#include "ui/navigation_buttons.h"
#include "ui/header_button_group.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/list_view.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/round_image_button.h"
#include "ui/row_combo_box.h"
#include "ui/sidebar.h"
#include "ui/test_input.h"
#include "ui/text_area.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "ui/window_header.h"
#include "ui/window_tab_bar.h"

using namespace Lingmo::UI;

namespace {

constexpr double kWidth = 720;
constexpr uint64_t kFrameNs = 1000000000;
constexpr uint64_t kMs = 1000000;
constexpr double kScale = 2.0;

struct Page
{
    std::unique_ptr<View> root;
    std::unique_ptr<Menu> menu;
    Button *menuButton = nullptr;
    HeaderButton *close = nullptr;
    HeaderButton *glyph = nullptr;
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

// A settings row: the name on the left, the choice on the right, as the
// applications' pages lay them out.
Row *setting(Column *column, const std::string &text)
{
    Row *line = row(column);
    Label *name = line->addChild<Label>(text);
    name->setLayoutHints({.fillWidth = true});
    return line;
}

// A window's chrome in a page: the real header, on a card standing in for the
// window's surface, so the three controls can be judged where they live rather
// than as three loose buttons.
class HeaderPreview : public View
{
public:
    HeaderPreview()
    {
        m_header = addChild<WindowHeader>(44);
        Row *line = m_header->setContent<Row>();
        line->setMargins(Margins{12, 0, 0, 0});
        Label *title = line->addChild<Label>("设计规范 — 窗口标题");
        title->setVerticallyCentered(true);
    }

    SizeF sizeHint() const override { return {0, 44}; }

protected:
    void layout() override { m_header->setGeometry(localRect()); }

    void paint(Painter &painter) override
    {
        const RectF bounds = localRect();
        painter.fillRoundedRect(bounds, 10, Theme::current().alternateBackground, themeCorners());
    }

private:
    WindowHeader *m_header = nullptr;
};

Page buildPage()
{
    Page page;
    auto root = std::make_unique<Column>();
    root->setMargins(Margins::all(24));
    root->setSpacing(14);
    Column *body = root.get();

    // --- A window's chrome ---
    heading(body, "窗口头部");
    body->addChild<HeaderPreview>()->setLayoutHints({.fillWidth = true});

    heading(body, "标题栏控件");
    Row *header = row(body);
    // A window's three, on one plate as in the header itself.
    HeaderButtonGroup *windowControls = header->addChild<HeaderButtonGroup>(32);
    windowControls->addButton(std::make_unique<HeaderButton>("minimize", 32));
    windowControls->addButton(std::make_unique<HeaderButton>("maximize", 32));
    page.close = windowControls->addButton(std::make_unique<HeaderButton>("close", 32));
    // Back and forward, the pair a file manager's header carries.
    header->addChild<NavigationButtons>(32);
    header->addChild<HeaderButton>("menu")->setChecked(true);
    HeaderButtonGroup *group = header->addChild<HeaderButtonGroup>();
    page.glyph = group->addButton("search");
    group->addButton("list");
    group->addButton("grid");
    RoundImageButton *refresh = header->addChild<RoundImageButton>("refresh");
    refresh->setHighlighted(true);

    WindowTabBar *tabs = body->addChild<WindowTabBar>();
    for (const char *title : {"终端", "文本编辑器", "文件管理"})
        tabs->insertTab(tabs->count(), title);
    tabs->setCurrentIndex(1);
    tabs->setTabWidthRange(150, 210);
    tabs->setLayoutHints({.fillWidth = true});

    // --- Sidebar ---
    heading(body, "侧栏");
    SidebarList *sidebar = body->addChild<SidebarList>();
    sidebar->setEntries({{"home", "主目录", "folder"},
                         {"pictures", "图片", "image"},
                         {"network", "网络", "network-wireless-connected-100"},
                         {"privacy", "隐私与安全", "lock"}});
    sidebar->setCurrent("pictures");
    sidebar->setLayoutHints({.fillWidth = true});

    // --- A settings row's choice ---
    heading(body, "设置行");
    RowComboBox *appearance = setting(body, "外观")->addChild<RowComboBox>(
            std::vector<std::string>{"自动", "浅色", "深色"});
    appearance->setCurrentIndex(0);
    RowComboBox *accent = setting(body, "强调色")->addChild<RowComboBox>(
            std::vector<std::string>{"蓝色", "紫色", "橙色"});
    accent->setCurrentIndex(1);

    // --- A list ---
    heading(body, "列表");
    ListView *list = body->addChild<ListView>();
    list->createItem = [] { return std::make_unique<Label>(); };
    list->bindItem = [](View *item, size_t at) {
        static const char *const documents[] = {"设计规范.md", "变更记录.md", "控件清单.md",
                                                "构建说明.md", "接口约定.md", "发布流程.md"};
        static_cast<Label *>(item)->setText(documents[at % 6]);
    };
    list->setRowHeight(30);
    list->setRowCount(6);
    list->setLayoutHints({.fillWidth = true, .preferredHeight = 30 * 6});

    // --- A text area ---
    heading(body, "文本区");
    TextArea *area = body->addChild<TextArea>("第一行文本\n第二行文本，比第一行更长一些\n第三行");
    area->setLayoutHints({.fillWidth = true, .preferredHeight = 96});

    // --- Dialog buttons ---
    heading(body, "对话框按钮");
    Row *dialog = row(body);
    dialog->addChild<DialogButton>("取消");
    DialogButton *prominent = dialog->addChild<DialogButton>("确定", true);
    dialog->addChild<DialogButton>("删除")->setDestructive(true);

    // --- A menu, opened by the pointer in the demo ---
    heading(body, "菜单");
    page.menuButton = body->addChild<Button>("打开菜单");
    page.menu = std::make_unique<Menu>();
    Menu *menu = page.menu.get();
    menu->addItem("新建窗口", [] {}, "Ctrl+N");
    menu->addItem("新建标签页", [] {}, "Ctrl+T");
    menu->addSeparator();
    menu->addItem("关闭窗口", [] {}, "Ctrl+W");
    menu->setItemIcon(0, "window-add");
    Button *button = page.menuButton;
    page.menuButton->onClicked = [menu, button] { menu->popupFor(button); };

    page.height = root->heightForWidth(kWidth);
    page.root = std::move(root);
    return page;
}

enum class Shot { Page, HoverClose, HoverGlyph, Menu };

bool grabPage(const std::string &path, const Theme &theme, Shot shot)
{
    Theme::setCurrent(theme);
    Window window;
    window.setScale(kScale);
    Page page = buildPage();
    window.setContentView(std::move(page.root));
    window.resize({kWidth, std::ceil(page.height)});
    window.show();
    TestInput::configure(window, 0, 0, {.activated = true});
    Application::instance()->loop().dispatch();
    window.grab(kFrameNs);
    TestInput::setKeyboardFocus(window, true);

    if (shot == Shot::HoverClose) {
        // The window controls' states are the group's: the pointer over one
        // segment must light that segment, not a bead inside the plate.
        const RectF bounds = page.close->geometry();
        const PointF centre = page.close->parent()->mapToWindow(
                {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2});
        TestInput::movePointer(window, centre);
        // The frame the hover spring is anchored on, then the capture well
        // past the quarter second it takes to settle: one grab would show the
        // move but not yet the state it began.
        window.grab(kFrameNs + 200 * kMs);
        return window.grab(kFrameNs + 800 * kMs).savePng(path);
    }
    if (shot == Shot::HoverGlyph) {
        // A glyph button in a group has no plate of its own: the pointer must
        // light the segment, not a bead laid on the plate.
        const RectF bounds = page.glyph->geometry();
        const PointF centre = page.glyph->parent()->mapToWindow(
                {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2});
        TestInput::movePointer(window, centre);
        window.grab(kFrameNs + 200 * kMs);
        return window.grab(kFrameNs + 800 * kMs).savePng(path);
    }
    if (shot == Shot::Page)
        return window.grab(kFrameNs + 800 * kMs).savePng(path);

    const RectF bounds = page.menuButton->geometry();
    const PointF centre = page.menuButton->parent()->mapToWindow(
            {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2});
    TestInput::movePointer(window, centre);
    TestInput::click(window, centre);
    const Image page_shot = window.grab(kFrameNs + 300 * kMs);
    // The menu is a window of its own, so it is grabbed beside the page.
    for (Window *other : Application::instance()->windows()) {
        if (other == &window || other->size().width <= 0 || other->size().height <= 0)
            continue;
        other->grab(kFrameNs + 300 * kMs)
                .savePng(path.substr(0, path.size() - 4) + "-menu.png");
    }
    return page_shot.savePng(path);
}

int capture(const std::string &directory)
{
    const Theme base = Theme::current();
    Theme glass = base;
    glass.controlStyle = 1;

    int failures = 0;
    const auto shot = [&](const char *name, const Theme &theme, Shot which) {
        const std::string path = directory + "/controls-" + name + ".png";
        if (!grabPage(path, theme, which)) {
            fprintf(stderr, "lingmo-sdk-controls: cannot write %s\n", path.c_str());
            ++failures;
        }
    };

    shot("classic", base, Shot::Page);
    shot("glass", glass, Shot::Page);
    shot("hover", glass, Shot::HoverClose);
    shot("hover-glyph", glass, Shot::HoverGlyph);
    shot("menu", glass, Shot::Menu);

    Theme::setCurrent(base);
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
    window.setTitle("Controls");
    Page page = buildPage();
    window.resize({kWidth, std::ceil(page.height)});
    window.setContentView(std::move(page.root));
    window.addShortcut(ControlModifier, key::letter('q'), [&application] { application.quit(); });
    window.show();
    return application.run();
}
