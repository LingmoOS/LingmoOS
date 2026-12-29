// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <ctime>
#include <functional>
#include <string>

#include "input_test_support.h"
#include "pagetest.h"
#include "ui/keys.h"
#include "ui/test_input.h"
#include "pages/about/aboutinfo.h"

TEST(AboutPage, ShowsTheSystemRows)
{
    PageFixture page("about");
    const std::string dump = page.dump();
    EXPECT_NE(dump.find("\"page:about\""), std::string::npos);
    // Only PC Name remains in the Device card; architecture moved to the grid.
    EXPECT_EQ(page.count("settings::InfoRow"), 1);
    EXPECT_NE(dump.find("\"about:pc-name\""), std::string::npos);
    EXPECT_NE(dump.find("InfoCell"), std::string::npos);
    EXPECT_GE(page.count("settings::(anonymous namespace)::InfoCell"), 5);
    EXPECT_NE(dump.find("\"about:hero\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:hero-title\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:hero-subtitle\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:summary-grid\""), std::string::npos);
    int summaryCards = 0;
    for (size_t at = 0; (at = dump.find("\"about:summary-card\"", at)) != std::string::npos; ++summaryCards)
        at += 4;
    EXPECT_EQ(summaryCards, 3);
    EXPECT_NE(dump.find("\"about:system-name\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:system-version\""), std::string::npos);
    EXPECT_NE(dump.find("settings::Picture \"about:system-icon\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:aurora-version\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:aurora-version-label\""), std::string::npos);
    EXPECT_NE(dump.find("ImageView \"about:aurora-icon\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:debian-version\""), std::string::npos);
    EXPECT_NE(dump.find("settings::Picture \"about:debian-icon\""), std::string::npos);
    // The three summary cards use the product marks; the grid uses plain
    // monochrome pictures without backgrounds.
    EXPECT_GE(page.count("settings::Picture"), 7);
    EXPECT_NE(dump.find("\"about:hardware-grid\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:software-grid\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:copy-info\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:more-info\""), std::string::npos);
    EXPECT_NE(dump.find("\"about:edit-pc-name\""), std::string::npos);
}

TEST(AboutPage, LinksToTheLicenses)
{
    PageFixture page("about");
    EXPECT_EQ(page.count("settings::NavigationItem"), 1);
    EXPECT_NE(page.dump().find("\"about:licenses\""), std::string::npos);
}

TEST(LicensesPage, ListsTheCompositorNotices)
{
    PageFixture page("about", "licenses");
    EXPECT_NE(page.dump().find("\"page:licenses\""), std::string::npos);
    EXPECT_EQ(page.count("settings::InfoRow"), 4);
    EXPECT_EQ(page.count("settings::Footnote"), 2);
}

TEST(AboutPage, HeroCyclesAutomaticallyWithFadeOutThenFadeIn)
{
    PageFixture page("about");
    Lingmo::ui::Window& window = page.window->window();

    std::function<Lingmo::ui::View*(Lingmo::ui::View*, const std::string&)> findView =
            [&](Lingmo::ui::View* root, const std::string& name) -> Lingmo::ui::View* {
        if (root->name() == name)
            return root;
        for (const auto& child : root->children())
            if (Lingmo::ui::View* found = findView(child.get(), name))
                return found;
        return nullptr;
    };
    Lingmo::ui::View* brand = findView(window.contentView(), "about:hero-brand");
    Lingmo::ui::View* logo = findView(window.contentView(), "about:hero-brand-logo");
    Lingmo::ui::View* rule = findView(window.contentView(), "about:hero-brand-rule");
    Lingmo::ui::View* wallpaper = findView(window.contentView(), "about:hero-wallpaper");
    ASSERT_NE(brand, nullptr);
    ASSERT_NE(logo, nullptr);
    ASSERT_NE(rule, nullptr);
    ASSERT_NE(wallpaper, nullptr);

    const Lingmo::ui::RectF solo = settings::testing::windowRect(window, "about:hero-wallpaper");
    EXPECT_TRUE(brand->isVisible() == false);
    EXPECT_TRUE(logo->isVisible() == false);
    EXPECT_TRUE(rule->isVisible() == false);
    EXPECT_TRUE(wallpaper->isVisible());
    EXPECT_DOUBLE_EQ(wallpaper->opacity(), 1.0);

    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    uint64_t time = uint64_t(now.tv_sec) * 1000000000 + uint64_t(now.tv_nsec);
    constexpr uint64_t step = 16000000;
    const auto present = [&] {
        time += step;
        Lingmo::ui::TestInput::presentFrame(window, time);
    };

    // Clicking or pressing keys no longer toggles the hero.
    const Lingmo::ui::RectF hero = settings::testing::windowRect(window, "about:hero-picture");
    Lingmo::ui::TestInput::click(window, {hero.x + hero.width / 2, hero.y + hero.height / 2});
    Lingmo::ui::TestInput::typeKey(window, Lingmo::ui::key::Space);
    present();
    EXPECT_FALSE(brand->isVisible());
    EXPECT_FALSE(logo->isVisible());
    EXPECT_FALSE(rule->isVisible());

    const auto deadline = time + 20000000000ULL;
    bool sawForwardMid = false;
    bool reachedBrand = false;
    Lingmo::ui::RectF brandPosition;
    while (time < deadline) {
        present();
        const Lingmo::ui::RectF current = settings::testing::windowRect(window, "about:hero-wallpaper");
        if (brand->isVisible() && brand->opacity() > 0.001 && brand->opacity() < 0.999
            && current.x > solo.x + 0.5 && current.width < solo.width - 0.5) {
            sawForwardMid = true;
        }
        if (brand->isVisible() && logo->isVisible() && rule->isVisible()
            && brand->opacity() >= 0.999999 && logo->opacity() >= 0.999999
            && rule->opacity() >= 0.999999 && wallpaper->opacity() >= 0.999999
            && current.x > solo.x + 1 && current.width <= 160.5) {
            brandPosition = current;
            reachedBrand = true;
            break;
        }
    }
    EXPECT_TRUE(sawForwardMid);
    ASSERT_TRUE(reachedBrand);

    // After holding the brand layout the whole logo + wallpaper block fades
    // out together, without sliding back.
    bool sawFadeOutMid = false;
    while (time < deadline) {
        present();
        const double opacity = brand->opacity();
        if (brand->isVisible() && opacity > 0.001 && opacity < 0.999) {
            EXPECT_TRUE(logo->isVisible());
            EXPECT_TRUE(rule->isVisible());
            EXPECT_TRUE(wallpaper->isVisible());
            EXPECT_NEAR(logo->opacity(), opacity, 1e-6);
            EXPECT_NEAR(rule->opacity(), opacity, 1e-6);
            EXPECT_NEAR(wallpaper->opacity(), opacity, 1e-6);
            const Lingmo::ui::RectF current = settings::testing::windowRect(window, "about:hero-wallpaper");
            EXPECT_NEAR(current.x, brandPosition.x, 1.5);
            EXPECT_NEAR(current.width, brandPosition.width, 1.5);
            sawFadeOutMid = true;
            break;
        }
    }
    EXPECT_TRUE(sawFadeOutMid);

    // The fade-out completes before the centred wallpaper fades in.
    bool fadeOutDone = false;
    while (time < deadline) {
        present();
        if (!brand->isVisible() && !logo->isVisible() && !rule->isVisible() && !wallpaper->isVisible()) {
            EXPECT_DOUBLE_EQ(wallpaper->opacity(), 0.0);
            const Lingmo::ui::RectF current = settings::testing::windowRect(window, "about:hero-wallpaper");
            EXPECT_NEAR(current.x, solo.x, 0.5);
            EXPECT_NEAR(current.width, solo.width, 0.5);
            fadeOutDone = true;
            break;
        }
    }
    EXPECT_TRUE(fadeOutDone);

    bool sawFadeInMid = false;
    while (time < deadline) {
        present();
        if (wallpaper->isVisible() && wallpaper->opacity() > 0.001 && wallpaper->opacity() < 0.999) {
            EXPECT_FALSE(brand->isVisible());
            EXPECT_FALSE(logo->isVisible());
            EXPECT_FALSE(rule->isVisible());
            const Lingmo::ui::RectF current = settings::testing::windowRect(window, "about:hero-wallpaper");
            EXPECT_NEAR(current.x, solo.x, 0.5);
            EXPECT_NEAR(current.width, solo.width, 0.5);
            sawFadeInMid = true;
            break;
        }
    }
    EXPECT_TRUE(sawFadeInMid);

    bool backToSolo = false;
    while (time < deadline) {
        present();
        if (wallpaper->opacity() >= 0.999999 && wallpaper->opacity() <= 1.0 && !brand->isVisible()) {
            backToSolo = true;
            break;
        }
    }
    ASSERT_TRUE(backToSolo);
    EXPECT_TRUE(wallpaper->isVisible());
    const Lingmo::ui::RectF back = settings::testing::windowRect(window, "about:hero-wallpaper");
    EXPECT_NEAR(back.x, solo.x, 0.5);
    EXPECT_NEAR(back.width, solo.width, 0.5);
    EXPECT_NE(page.dump().find("\"about:hero-title\""), std::string::npos);
    EXPECT_NE(page.dump().find("\"about:hero-subtitle\""), std::string::npos);

    // The cycle repeats on its own.
    bool cyclingAgain = false;
    while (time < deadline) {
        present();
        const Lingmo::ui::RectF current = settings::testing::windowRect(window, "about:hero-wallpaper");
        if (brand->isVisible() && logo->isVisible() && current.x > solo.x + 0.5) {
            cyclingAgain = true;
            break;
        }
    }
    EXPECT_TRUE(cyclingAgain);
}
TEST(AboutPage, FormatsSizesAsTheQtVersionDid)
{
    using settings::about::formatByteSize;
    EXPECT_EQ(formatByteSize(512), "512 B");
    EXPECT_EQ(formatByteSize(1536), "2 KB");
    EXPECT_EQ(formatByteSize(16.0 * 1024 * 1024 * 1024), "16 GB");
}

TEST(AboutPage, NamesTheComputerModel)
{
    using settings::about::computerModel;
    EXPECT_EQ(computerModel("VENDOR", "Book 13", "AB-1234", ""), "VENDOR Book 13");
    EXPECT_EQ(computerModel("Vendor Inc.", "Vendor Book", "", ""), "Vendor Book");
    EXPECT_EQ(computerModel("Vendor", "To be filled by O.E.M.", "Book 14", ""), "Vendor Book 14");
    EXPECT_EQ(computerModel("System manufacturer", "", "System Product Name", ""), "");
    EXPECT_EQ(computerModel("", "", "", "Board Model B"), "Board Model B");
    EXPECT_EQ(computerModel("Default string", "Default string", "Default string", ""), "");
}
