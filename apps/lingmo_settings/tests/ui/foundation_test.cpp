// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <cctype>
#include <pwd.h>
#include <string>
#include <unistd.h>

#include "ui/application.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/scroll_view.h"
#include "ui/test_input.h"
#include "ui/window.h"
#include "ui/theme.h"
#include "widgets/rowicon.h"
#include "widgets/useravatar.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "window/page.h"
#include "window/settingswindow.h"

using namespace Lingmo::ui;
using namespace settings;

namespace {

// The dump line of the view with this name.
std::string dumpLine(const Window& window, const std::string& name)
{
    const std::string dump = window.layoutDump();
    const size_t at = dump.find("\"" + name + "\"");
    if (at == std::string::npos)
        return {};
    const size_t start = dump.rfind('\n', at) + 1;
    return dump.substr(start, dump.find('\n', at) - start);
}

// The view's logical rect in window coordinates, from its dump line.
RectF windowRect(const Window& window, const std::string& name)
{
    const std::string line = dumpLine(window, name);
    const size_t device = line.find(" device ");
    if (device == std::string::npos)
        return {-1, -1, -1, -1};
    long x, y, width, height;
    sscanf(line.c_str() + device, " device %ld %ld %ld %ld", &x, &y, &width, &height);
    const double scale = window.scale();
    return {x / scale, y / scale, width / scale, height / scale};
}

bool isHidden(const Window& window, const std::string& name)
{
    return dumpLine(window, name).ends_with(" hidden");
}

struct Fixture : testing::Test
{
    void SetUp() override
    {
        settingsWindow = std::make_unique<SettingsWindow>();
        window().setScale(1.5);
        window().resize({900, 610});
        settingsWindow->reveal();
        window().grab();
    }

    Window& window() { return settingsWindow->window(); }

    std::unique_ptr<SettingsWindow> settingsWindow;
};

} // namespace

TEST_F(Fixture, SidebarLinesUpWithTheMetrics)
{
    const RectF search = windowRect(window(), "search");
    EXPECT_EQ(search.x, 12);
    EXPECT_EQ(search.y, 60);
    EXPECT_EQ(search.width, 222);
    EXPECT_EQ(search.height, 34);
    const RectF identity = windowRect(window(), "sidebar:identity");
    EXPECT_EQ(identity.x, 12);
    EXPECT_EQ(identity.y, 106);
    EXPECT_EQ(identity.width, 222);
    EXPECT_EQ(identity.height, 56);
    // Wi-Fi opens first; its entry is 40 high, aligned with the search pill.
    const RectF wifi = windowRect(window(), "sidebar:wlan");
    EXPECT_EQ(wifi.x, 12);
    EXPECT_EQ(wifi.width, 222);
    EXPECT_EQ(wifi.height, 40);
    const RectF page = windowRect(window(), "page:wlan");
    EXPECT_EQ(page.x, 246);
    EXPECT_EQ(page.width, 654);
}

TEST_F(Fixture, SidebarIdentityScrollsWithEntries)
{
    std::function<View*(View*, const std::string&)> find = [&](View* root, const std::string& name) -> View* {
        if (root->name() == name)
            return root;
        for (const auto& child : root->children())
            if (View* result = find(child.get(), name))
                return result;
        return nullptr;
    };
    View* identity = find(window().contentView(), "sidebar:identity");
    ASSERT_NE(identity, nullptr);
    ScrollView* scroll = nullptr;
    for (View* parent = identity->parent(); parent; parent = parent->parent()) {
        if ((scroll = dynamic_cast<ScrollView*>(parent)))
            break;
    }
    ASSERT_NE(scroll, nullptr);
    scroll->setScrollPosition({0, 0});
    window().grab();
    const RectF atTop = windowRect(window(), "sidebar:identity");
    EXPECT_EQ(atTop.y, 106);
    scroll->setScrollPosition({0, 80});
    window().grab();
    const RectF scrolled = windowRect(window(), "sidebar:identity");
    EXPECT_NEAR(scrolled.y, atTop.y - 80, 0.5);

    settingsWindow->switchToPage("about");
    window().grab();
    const RectF onAbout = windowRect(window(), "sidebar:identity");
    EXPECT_LT(onAbout.y, atTop.y);
}

TEST_F(Fixture, SidebarIdentityShowsTheUserAndOpensUsers)
{
    std::function<View*(View*, const std::string&)> find = [&](View* root, const std::string& name) -> View* {
        if (root->name() == name)
            return root;
        for (const auto& child : root->children())
            if (View* result = find(child.get(), name))
                return result;
        return nullptr;
    };
    auto* name = dynamic_cast<Label*>(find(window().contentView(), "sidebar:identity-name"));
    ASSERT_NE(name, nullptr);
    const passwd* self = getpwuid(getuid());
    ASSERT_NE(self, nullptr);
    EXPECT_EQ(name->text(), self->pw_name);

    View* avatar = find(window().contentView(), "sidebar:identity-avatar");
    ASSERT_NE(avatar, nullptr);
    EXPECT_NE(dynamic_cast<UserAvatar*>(avatar), nullptr);
    ASSERT_FALSE(avatar->children().empty());
    auto* initial = dynamic_cast<Label*>(avatar->children().front().get());
    ASSERT_NE(initial, nullptr);
    const std::string expectedInitial(1, char(std::toupper(static_cast<unsigned char>(self->pw_name[0]))));
    EXPECT_EQ(initial->text(), expectedInitial);
    EXPECT_TRUE(initial->isVisible());

    const RectF identity = windowRect(window(), "sidebar:identity");
    // The Users page has no row under System; the identity block is its entry.
    EXPECT_EQ(dumpLine(window(), "sidebar:accounts"), "");
    TestInput::click(window(), {identity.x + identity.width / 2, identity.y + identity.height / 2});
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:accounts"), "");
    EXPECT_EQ(dumpLine(window(), "sidebar:accounts"), "");
    EXPECT_TRUE(settingsWindow->canGoBack());
    settingsWindow->goBack();
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:wlan"), "");
    EXPECT_TRUE(settingsWindow->canGoForward());
    settingsWindow->goForward();
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:accounts"), "");
}

TEST_F(Fixture, SearchFindsTheUsersPageWithoutASidebarRow)
{
    EXPECT_EQ(dumpLine(window(), "sidebar:accounts"), "");
    TestInput::setKeyboardFocus(window(), true);
    TestInput::typeKey(window(), key::letter('f'), ControlModifier);
    TestInput::typeText(window(), "users");
    window().grab();
    EXPECT_NE(dumpLine(window(), "result:accounts"), "");
    TestInput::typeKey(window(), key::Return);
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:accounts"), "");
}

TEST_F(Fixture, HistoryGoesBackAndForward)
{
    EXPECT_FALSE(settingsWindow->canGoBack());
    settingsWindow->switchToPage("about");
    settingsWindow->switchToPage("dock");
    settingsWindow->pushPage("hotcorners");
    window().grab();
    EXPECT_FALSE(isHidden(window(), "page:hotcorners"));
    settingsWindow->goBack();
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:dock"), "");
    settingsWindow->goBack();
    settingsWindow->goBack();
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:wlan"), "");
    EXPECT_FALSE(settingsWindow->canGoBack());
    EXPECT_TRUE(settingsWindow->canGoForward());
    // Going somewhere new drops the steps ahead.
    settingsWindow->switchToPage("sound");
    EXPECT_FALSE(settingsWindow->canGoForward());
}

TEST_F(Fixture, LanguageChangeMakesThePageAgain)
{
    settingsWindow->switchToPage("dock");
    settingsWindow->pushPage("hotcorners");
    const Page* before = settingsWindow->currentPage();
    Application::instance()->languageChanged.emit();
    window().grab();
    EXPECT_NE(settingsWindow->currentPage(), before);
    EXPECT_NE(dumpLine(window(), "page:hotcorners"), "");
    EXPECT_TRUE(settingsWindow->canGoBack());
    EXPECT_FALSE(settingsWindow->canGoForward());
}

TEST_F(Fixture, BackAndForwardKeys)
{
    settingsWindow->switchToPage("about");
    TestInput::setKeyboardFocus(window(), true);
    TestInput::typeKey(window(), key::Left, AltModifier);
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:wlan"), "");
    TestInput::typeKey(window(), key::Right, AltModifier);
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:about"), "");
}

TEST_F(Fixture, SubPagesOpenUnderTheirSidebarPage)
{
    settingsWindow->switchToPage("hotcorners");
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:hotcorners"), "");
    // The sidebar keeps Dock current.
    EXPECT_NE(dumpLine(window(), "sidebar:dock"), "");
}

TEST_F(Fixture, SearchMatchesWordStarts)
{
    TestInput::setKeyboardFocus(window(), true);
    TestInput::typeKey(window(), key::letter('f'), ControlModifier);
    TestInput::typeText(window(), "fo");
    window().grab();
    // "fo" finds Fonts, a sub page of Appearance, but not Power's "performance".
    EXPECT_NE(dumpLine(window(), "result:fonts"), "");
    EXPECT_EQ(dumpLine(window(), "result:power"), "");
    TestInput::typeKey(window(), key::Return);
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:fonts"), "");
    // Escape clears the search and shows the sidebar again.
    TestInput::typeKey(window(), key::Escape);
    window().grab();
    EXPECT_FALSE(isHidden(window(), "sidebar:appearance"));
}

TEST_F(Fixture, ArrowKeysWalkTheSidebar)
{
    settingsWindow->switchToPage("about");
    TestInput::setKeyboardFocus(window(), true);
    TestInput::typeKey(window(), key::letter('f'), ControlModifier);
    TestInput::typeKey(window(), key::Up);
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:power"), "");
    TestInput::typeKey(window(), key::Down);
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:about"), "");
}

TEST_F(Fixture, ClickingSidebarKeepsArrowKeys)
{
    settingsWindow->switchToPage("about");
    window().grab();
    const RectF about = windowRect(window(), "sidebar:about");
    TestInput::click(window(), {about.x + about.width / 2, about.y + about.height / 2});
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:about"), "");
    TestInput::typeKey(window(), key::Up);
    window().grab();
    EXPECT_NE(dumpLine(window(), "page:power"), "");
}

TEST(ListRow, KeepsTheRowHeights)
{
    Window window;
    window.setScale(1.5);
    window.resize({400, 300});
    // At its own height, as a page column holds it.
    auto page = std::make_unique<Column>();
    Card* card = page->addChild<Card>(Card::Style::List);
    ListRow* plain = card->addChild<ListRow>("Plain");
    plain->setName("plain");
    InfoRow* empty = card->addChild<InfoRow>("Empty", "");
    empty->setName("empty");
    InfoRow* info = card->addChild<InfoRow>("Info", "Value");
    info->setName("info");
    window.setContentView(std::move(page));
    window.show();
    window.grab();
    EXPECT_EQ(windowRect(window, "plain").height, 48);
    EXPECT_TRUE(isHidden(window, "empty"));
    EXPECT_EQ(windowRect(window, "info").y, 48);
}

TEST(SidebarAccent, TilesKeepTheirPageColorsInBothThemes)
{
    const Theme original = Theme::current();
    struct Restore { Theme theme; ~Restore() { Theme::setCurrent(theme); } } restore{original};
    SettingsWindow settings;
    settings.reveal();
    auto& window = settings.window();
    std::function<View*(View*, const std::string&)> find = [&](View* root, const std::string& name) -> View* {
        if (root->name() == name) return root;
        for (const auto& child : root->children()) if (auto* result = find(child.get(), name)) return result;
        return nullptr;
    };
    struct Case
    {
        const char* page;
        int dominant;
    };
    // r, g or b: the channel the page's icon colour leads with.
    const Case cases[] = {{"appearance", 2}, {"power", 0}, {"battery", 1}, {"keyboard", 2}};
    for (bool dark : {false, true}) for (const Case& test : cases) {
        Theme::setCurrent(dark ? Theme::dark() : Theme::light());
        settings.switchToPage(test.page);
        window.grab();
        const std::string name = std::string("sidebar:") + test.page;
        auto* row = find(window.contentView(), name);
        ASSERT_NE(row, nullptr);
        RowIcon* icon = nullptr;
        for (const auto& child : row->children()) if (auto* tile = dynamic_cast<RowIcon*>(child.get())) icon = tile;
        ASSERT_NE(icon, nullptr);
        PointF point{12, 21};
        for (View* node = icon; node; node = node->parent()) point += node->geometry().topLeft();
        const auto image = window.grab();
        const int x = int(point.x * window.scale()), y = int(point.y * window.scale());
        ASSERT_GE(x, 0); ASSERT_GE(y, 0); ASSERT_LT(x, image.width()); ASSERT_LT(y, image.height());
        const auto pixel = image.pixel(x, y);
        if (test.dominant == 0)
            EXPECT_GT(pixel.r, std::max(pixel.g, pixel.b));
        else if (test.dominant == 1)
            EXPECT_GT(pixel.g, std::max(pixel.r, pixel.b));
        else
            EXPECT_GT(pixel.b, std::max(pixel.r, pixel.g));
        if (test.page == std::string("appearance"))
            EXPECT_GT(pixel.b, pixel.r);
    }
}
