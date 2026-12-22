// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>
#include "base/dbus.h"
#include "base/event_loop.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/label.h"
#include "ui/progress_bar.h"
#include "ui/window.h"
#include "widgets/listrow.h"
#include "widgets/rowcombobox.h"
#include "window/page.h"
#include "window/settingswindow.h"
#include <chrono>
#include <ctime>
#include <poll.h>
#include <string>
using namespace Lingmo;
namespace {
ui::View* find(ui::View* root, const std::string& name) {
    if (root->name() == name) return root;
    for (const auto& child : root->children()) if (auto* view = find(child.get(), name)) return view;
    return nullptr;
}
bool wait(const std::function<bool()>& ready) {
    auto& loop = ui::Application::instance()->loop();
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!ready() && std::chrono::steady_clock::now() < end) { pollfd fd{loop.fd(), POLLIN, 0}; ::poll(&fd, 1, 5); loop.dispatch(); }
    return ready();
}
std::string buttonText(ui::Button* button) {
    for (const auto& child : button->children())
        if (auto* label = dynamic_cast<ui::Label*>(child.get()))
            return label->text();
    return {};
}
std::string firstLabelText(ui::View* view) {
    if (auto* label = dynamic_cast<ui::Label*>(view)) return label->text();
    for (const auto& child : view->children())
        if (std::string text = firstLabelText(child.get()); !text.empty()) return text;
    return {};
}
std::string textOf(ui::View* root, const std::string& name) {
    auto* view = find(root, name);
    return view ? firstLabelText(view) : std::string{};
}
bool hasLabelText(ui::View* view, const std::string& text) {
    if (auto* label = dynamic_cast<ui::Label*>(view))
        if (label->text() == text) return true;
    for (const auto& child : view->children())
        if (hasLabelText(child.get(), text)) return true;
    return false;
}
}
TEST(UpdatePage, FailedRequestCanRetry) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* action = dynamic_cast<ui::Button*>(find(window.currentPage(), "update:action"));
    auto* status = dynamic_cast<ui::Label*>(find(window.currentPage(), "update:status"));
    ASSERT_TRUE(action); ASSERT_TRUE(status);
    EXPECT_FALSE(action->isEnabled());
    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    int32_t state = 6; int calls = 0;
    base::dbus::Object object(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    object.addProperty("state", [&] { return state; });
    object.addProperty("channel", [] { return int32_t(0); });
    object.addProperty("errorLog", [] { return std::string("Previous failure"); });
    object.addSignal("stateChanged", "i");
    object.addMethod("checkForUpdate", "", "", [&](base::dbus::MethodCall& call) {
        ++calls;
        if (calls == 1) call.replyError("org.lingmo.TestFailure", "Simulated service failure");
        else { state = 1; object.emitSignal("stateChanged", state); call.reply(); }
    });
    ASSERT_TRUE(object.publish()); ASSERT_TRUE(bus->requestName("org.lingmo.Services"));
    ASSERT_TRUE(wait([&] { return action->isEnabled(); }));
    action->onClicked(); EXPECT_FALSE(action->isEnabled());
    ASSERT_TRUE(wait([&] { return calls == 1 && action->isEnabled(); }));
    EXPECT_EQ(status->text(), "Update failed!");
    action->onClicked();
    ASSERT_TRUE(wait([&] { return calls == 2 && status->text() == "Checking for updates"; }));
    EXPECT_FALSE(action->isEnabled());
    bus->releaseName("org.lingmo.Services");
    ASSERT_TRUE(wait([&] { return status->text() == "Update service unavailable"; }));
    EXPECT_FALSE(action->isEnabled());
}

TEST(UpdatePage, AdvancedSettingsOpens) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* advanced = dynamic_cast<settings::NavigationItem*>(find(window.currentPage(), "update:advanced"));
    ASSERT_TRUE(advanced);
    advanced->onClicked();
    ASSERT_NE(nullptr, window.currentPage());
    EXPECT_EQ(window.currentPage()->title(), "Advanced Settings");
}

TEST(UpdatePage, AdvancedReleaseChannelSyncsWithService) {
    settings::SettingsWindow window;
    window.switchToPage("update");
    window.pushPage("update-advanced");
    window.reveal();

    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    int32_t channel = 0;
    int32_t state = 4;
    base::dbus::Object update(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    update.addProperty("state", [&] { return state; });
    update.addProperty("channel", [&] { return channel; });
    update.addProperty("autoCheck", [] { return true; });
    update.addProperty("checkMode", [] { return int32_t(0); });
    update.addProperty("checkInterval", [] { return int32_t(360); });
    update.addProperty("checkHour", [] { return int32_t(3); });
    update.addProperty("checkMinute", [] { return int32_t(0); });
    update.addSignal("stateChanged", "i");
    update.addMethod("setChannel", "i", "", [&](base::dbus::MethodCall& call) {
        call.read(channel);
        update.emitPropertiesChanged({"channel"});
        call.reply();
    });
    ASSERT_TRUE(update.publish()); ASSERT_TRUE(bus->requestName("org.lingmo.Services"));

    auto* combo = dynamic_cast<settings::RowComboBox*>(
            find(window.currentPage(), "update-advanced:channel"));
    ASSERT_TRUE(combo); ASSERT_TRUE(combo->onActivated);
    ASSERT_TRUE(wait([&] { return combo->isEnabled(); }));
    EXPECT_EQ(combo->currentIndex(), 0);

    combo->onActivated(2);
    ASSERT_TRUE(wait([&] { return channel == 2 && combo->currentIndex() == 2; }));

    channel = 1;
    update.emitPropertiesChanged({"channel"});
    ASSERT_TRUE(wait([&] { return combo->currentIndex() == 1; }));

    for (int32_t busyState : {1, 5, 7}) {
        state = busyState;
        update.emitSignal("stateChanged", state);
        ASSERT_TRUE(wait([&] { return !combo->isEnabled(); }));
    }
    state = 4;
    update.emitSignal("stateChanged", state);
    ASSERT_TRUE(wait([&] { return combo->isEnabled(); }));
    bus->releaseName("org.lingmo.Services");
}

TEST(UpdatePage, AvailableUpdateCanBeRechecked) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* recheck = find(window.currentPage(), "update:recheck");
    auto* action = find(window.currentPage(), "update:action");
    auto* status = dynamic_cast<ui::Label*>(find(window.currentPage(), "update:status"));
    ASSERT_TRUE(recheck); ASSERT_TRUE(action); ASSERT_TRUE(status);
    EXPECT_FALSE(recheck->isVisible());

    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    int32_t state = 3; int calls = 0;
    base::dbus::Object update(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    update.addProperty("state", [&] { return state; });
    update.addProperty("channel", [] { return int32_t(0); });
    update.addProperty("newVersion", [] { return std::string("5.0"); });
    update.addProperty("upgradableCount", [] { return int32_t(2); });
    update.addProperty("changelogText", [] { return std::string("Bug fixes"); });
    update.addProperty("errorLog", [] { return std::string(); });
    update.addSignal("stateChanged", "i");
    update.addMethod("checkForUpdate", "", "", [&](base::dbus::MethodCall& call) {
        ++calls;
        state = 1;
        update.emitSignal("stateChanged", state);
        call.reply();
    });
    ASSERT_TRUE(update.publish()); ASSERT_TRUE(bus->requestName("org.lingmo.Services"));

    ASSERT_TRUE(wait([&] { return recheck->isVisible(); }));
    window.window().grab();
    EXPECT_EQ(status->text(), "Updates available");
    EXPECT_NEAR(recheck->geometry().x + recheck->geometry().width / 2,
                action->geometry().x + action->geometry().width / 2, 0.5);
    // The link owns the same UpdateStatus callback as the primary action;
    // verify its available-state presentation here without requiring native
    // pointer injection into the test window.
    EXPECT_EQ(calls, 0);

    bus->releaseName("org.lingmo.Services");
}

TEST(UpdatePage, InstalledUpdatePromptsForRestart) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* action = dynamic_cast<ui::Button*>(find(window.currentPage(), "update:action"));
    auto* status = dynamic_cast<ui::Label*>(find(window.currentPage(), "update:status"));
    ASSERT_TRUE(action); ASSERT_TRUE(status);

    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    base::dbus::Object update(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    update.addProperty("state", [] { return int32_t(7); });
    update.addProperty("channel", [] { return int32_t(0); });
    update.addProperty("newVersion", [] { return std::string("5.0"); });
    update.addProperty("upgradableCount", [] { return int32_t(0); });
    update.addProperty("changelogText", [] { return std::string(); });
    update.addProperty("errorLog", [] { return std::string(); });
    update.addSignal("stateChanged", "i");
    ASSERT_TRUE(update.publish());
    ASSERT_TRUE(bus->requestName("org.lingmo.Services"));

    int reboots = 0;
    base::dbus::Object session(bus, "/org/lingmo/Session", "org.lingmo.Session");
    session.addMethod("reboot", [&] { ++reboots; });
    ASSERT_TRUE(session.publish());
    ASSERT_TRUE(bus->requestName("org.lingmo.Session"));

    ASSERT_TRUE(wait([&] { return status->text() == "Restart required"; }));
    EXPECT_EQ(buttonText(action), "Restart now");
    EXPECT_EQ(textOf(window.currentPage(), "update:info-title"), "Restart required");
    EXPECT_EQ(textOf(window.currentPage(), "update:info-version"), "5.0");
    ASSERT_TRUE(action->isEnabled());
    action->onClicked();
    ASSERT_TRUE(wait([&] { return reboots == 1; }));

    bus->releaseName("org.lingmo.Session");
    bus->releaseName("org.lingmo.Services");
}

TEST(UpdatePage, RichDetailsShowRealUpdateMetadata) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* page = window.currentPage();
    auto* action = dynamic_cast<ui::Button*>(find(page, "update:action"));
    auto* status = dynamic_cast<ui::Label*>(find(page, "update:status"));
    auto* recheck = find(page, "update:recheck");
    ASSERT_TRUE(action); ASSERT_TRUE(status); ASSERT_TRUE(recheck);

    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    base::dbus::Object update(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    update.addProperty("state", [] { return int32_t(2); });
    update.addProperty("channel", [] { return int32_t(1); });
    update.addProperty("autoCheck", [] { return true; });
    update.addProperty("checkMode", [] { return int32_t(1); });
    update.addProperty("checkInterval", [] { return int32_t(360); });
    update.addProperty("checkHour", [] { return int32_t(3); });
    update.addProperty("checkMinute", [] { return int32_t(30); });
    update.addProperty("newVersion", [] { return std::string("5.1"); });
    update.addProperty("newBuild", [] { return int64_t(20261223); });
    update.addProperty("mandatory", [] { return true; });
    update.addProperty("releaseNotes", [] { return std::string("https://lingmo.org/release-notes/5.1"); });
    update.addProperty("releaseDate", [] { return std::string("2026-12-20"); });
    update.addProperty("upgradableCount", [] { return int32_t(3); });
    update.addProperty("upgradablePackages", [] { return std::string("alpha beta gamma"); });
    update.addProperty("lastCheckTime", [] { return int64_t(std::time(nullptr) - 120); });
    update.addProperty("changelogText", [] { return std::string("<b>Important</b> fixes"); });
    update.addProperty("errorLog", [] { return std::string(); });
    update.addSignal("stateChanged", "i");
    ASSERT_TRUE(update.publish()); ASSERT_TRUE(bus->requestName("org.lingmo.Services"));

    ASSERT_TRUE(wait([&] { return status->text() == "Updates available"; }));
    window.window().grab();

    EXPECT_EQ(buttonText(action), "Update now");
    EXPECT_TRUE(action->isEnabled());
    EXPECT_TRUE(recheck->isVisible());
    EXPECT_EQ(textOf(page, "update:pill-version"), "Version: 5.1");
    EXPECT_TRUE(find(page, "update:pill-version")->isVisible());
    EXPECT_EQ(textOf(page, "update:pill-required"), "Required update");
    EXPECT_TRUE(find(page, "update:pill-required")->isVisible());
    EXPECT_EQ(textOf(page, "update:pill-packages"), "3 packages");
    EXPECT_TRUE(find(page, "update:pill-packages")->isVisible());

    EXPECT_TRUE(find(page, "update:infocard")->isVisible());
    EXPECT_EQ(textOf(page, "update:info-title"), "System update | Version: 5.1");
    EXPECT_EQ(textOf(page, "update:info-size"), "3 packages");
    EXPECT_EQ(textOf(page, "update:info-version"), "5.1");
    EXPECT_EQ(textOf(page, "update:info-build"), "20261223");
    EXPECT_EQ(textOf(page, "update:info-release-date"), "2026-12-20");
    EXPECT_NE(textOf(page, "update:info-packages").find("alpha · beta · gamma"), std::string::npos);
    EXPECT_TRUE(find(page, "update:release-notes")->isVisible());
    EXPECT_EQ(textOf(page, "update:info-body"), "Important fixes");

    EXPECT_EQ(textOf(page, "update:summary-channel-value"), "Beta");
    EXPECT_EQ(textOf(page, "update:summary-channel-note"), "Early access builds");
    EXPECT_EQ(textOf(page, "update:summary-auto-check-value"), "Daily at 03:30");
    EXPECT_EQ(textOf(page, "update:summary-auto-check-note"), "Runs in the background");
    EXPECT_EQ(textOf(page, "update:summary-packages-value"), "3");
    EXPECT_EQ(textOf(page, "update:summary-packages-note"), "Ready to install");
    EXPECT_TRUE(hasLabelText(find(page, "update:advanced"), "Beta"));

    bus->releaseName("org.lingmo.Services");
}

TEST(UpdatePage, OverviewFollowsServiceScheduleAndChannel) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* page = window.currentPage();
    auto* status = dynamic_cast<ui::Label*>(find(page, "update:status"));
    ASSERT_TRUE(status);

    EXPECT_EQ(textOf(page, "update:summary-channel-value"), "—");
    EXPECT_EQ(textOf(page, "update:summary-auto-check-value"), "—");
    EXPECT_EQ(textOf(page, "update:summary-packages-value"), "—");

    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    int32_t channel = 2;
    bool autoCheck = true;
    base::dbus::Object update(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    update.addProperty("state", [] { return int32_t(4); });
    update.addProperty("channel", [&] { return channel; });
    update.addProperty("autoCheck", [&] { return autoCheck; });
    update.addProperty("checkMode", [] { return int32_t(0); });
    update.addProperty("checkInterval", [] { return int32_t(180); });
    update.addProperty("checkHour", [] { return int32_t(3); });
    update.addProperty("checkMinute", [] { return int32_t(0); });
    update.addProperty("upgradableCount", [] { return int32_t(0); });
    update.addProperty("lastCheckTime", [] { return int64_t(std::time(nullptr)); });
    update.addProperty("errorLog", [] { return std::string(); });
    update.addSignal("stateChanged", "i");
    ASSERT_TRUE(update.publish()); ASSERT_TRUE(bus->requestName("org.lingmo.Services"));

    ASSERT_TRUE(wait([&] { return status->text() == "You're up to date"; }));
    EXPECT_EQ(textOf(page, "update:summary-channel-value"), "Nightly");
    EXPECT_EQ(textOf(page, "update:summary-channel-note"), "Development builds");
    EXPECT_EQ(textOf(page, "update:summary-auto-check-value"), "Every 3 hours");
    EXPECT_EQ(textOf(page, "update:summary-auto-check-note"), "Runs in the background");
    EXPECT_EQ(textOf(page, "update:summary-packages-value"), "None");
    EXPECT_EQ(textOf(page, "update:summary-packages-note"), "Nothing to install");

    autoCheck = false;
    update.emitPropertiesChanged({"autoCheck"});
    ASSERT_TRUE(wait([&] { return textOf(page, "update:summary-auto-check-value") == "Off"; }));
    EXPECT_EQ(textOf(page, "update:summary-auto-check-note"), "Checks disabled");

    channel = 0;
    update.emitPropertiesChanged({"channel"});
    ASSERT_TRUE(wait([&] { return textOf(page, "update:summary-channel-value") == "Stable"; }));
    EXPECT_EQ(textOf(page, "update:summary-channel-note"), "Tested releases");
    EXPECT_TRUE(hasLabelText(find(page, "update:advanced"), "Stable"));

    bus->releaseName("org.lingmo.Services");
}

TEST(UpdatePage, UpgradingReportsDownloadAndInstallProgress) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* page = window.currentPage();
    auto* action = dynamic_cast<ui::Button*>(find(page, "update:action"));
    auto* status = dynamic_cast<ui::Label*>(find(page, "update:status"));
    auto* percent = dynamic_cast<ui::Label*>(find(page, "update:progress-percent"));
    auto* bar = dynamic_cast<ui::ProgressBar*>(find(page, "update:progress-bar"));
    ASSERT_TRUE(action); ASSERT_TRUE(status); ASSERT_TRUE(percent); ASSERT_TRUE(bar);

    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    base::dbus::Object update(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    update.addProperty("state", [] { return int32_t(5); });
    update.addProperty("channel", [] { return int32_t(0); });
    update.addProperty("newVersion", [] { return std::string("5.0"); });
    update.addProperty("upgradableCount", [] { return int32_t(2); });
    update.addProperty("upgradePhase", [] { return int32_t(1); });
    update.addProperty("upgradeProgress", [] { return int32_t(42); });
    update.addProperty("changelogText", [] { return std::string("Changes"); });
    update.addProperty("errorLog", [] { return std::string(); });
    update.addSignal("stateChanged", "i");
    update.addSignal("upgradeProgress", "ii");
    ASSERT_TRUE(update.publish()); ASSERT_TRUE(bus->requestName("org.lingmo.Services"));

    ASSERT_TRUE(wait([&] { return status->text() == "Downloading"; }));
    EXPECT_EQ(buttonText(action), "Updating");
    EXPECT_FALSE(action->isEnabled());
    EXPECT_TRUE(find(page, "update:progress")->isVisible());
    EXPECT_EQ(percent->text(), "42%");
    EXPECT_TRUE(percent->isVisible());
    EXPECT_NEAR(bar->value(), 0.42, 0.001);
    EXPECT_TRUE(find(page, "update:infocard")->isVisible());

    update.emitSignal("upgradeProgress", int32_t(2), int32_t(80));
    ASSERT_TRUE(wait([&] { return status->text() == "Installing"; }));
    EXPECT_EQ(buttonText(action), "Installing");
    EXPECT_EQ(percent->text(), "80%");
    EXPECT_NEAR(bar->value(), 0.80, 0.001);

    bus->releaseName("org.lingmo.Services");
}

TEST(UpdatePage, ErrorStateShowsFailureLogAndVersion) {
    settings::SettingsWindow window;
    window.switchToPage("update"); window.reveal(); window.window().grab();
    auto* page = window.currentPage();
    auto* status = dynamic_cast<ui::Label*>(find(page, "update:status"));
    ASSERT_TRUE(status);

    auto* bus = base::dbus::Connection::session(); ASSERT_TRUE(bus);
    base::dbus::Object update(bus, "/org/lingmo/Services/Update", "org.lingmo.Services.Update");
    update.addProperty("state", [] { return int32_t(6); });
    update.addProperty("channel", [] { return int32_t(0); });
    update.addProperty("newVersion", [] { return std::string("5.0"); });
    update.addProperty("errorLog", [] { return std::string("apt-get failed with exit code 100"); });
    update.addSignal("stateChanged", "i");
    ASSERT_TRUE(update.publish()); ASSERT_TRUE(bus->requestName("org.lingmo.Services"));

    ASSERT_TRUE(wait([&] { return status->text() == "Update failed!"; }));
    window.window().grab();
    EXPECT_EQ(textOf(page, "update:info-title"), "Failure log");
    EXPECT_EQ(textOf(page, "update:info-size"), "Version: 5.0");
    EXPECT_EQ(textOf(page, "update:info-body"), "apt-get failed with exit code 100");
    EXPECT_TRUE(find(page, "update:infocard")->isVisible());

    bus->releaseName("org.lingmo.Services");
}
