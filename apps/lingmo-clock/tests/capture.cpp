// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "clockwindow.h"
#include "clockstore.h"
#include <base/event_loop.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <ui/application.h>
#include <ui/image_view.h>
#include <ui/test_input.h>
#include <ui/text_field.h>
#include <ui/theme.h>
namespace {
Lingmo::ui::View* find(Lingmo::ui::View* root, const std::string& name) {
    if (root->name() == name)
        return root;
    for (const auto& child : root->children())
        if (auto* found = find(child.get(), name))
            return found;
    return nullptr;
}
void click(Lingmo::ui::Window& window, const std::string& name) {
    window.grab();
    auto* view = find(window.contentView(), name);
    if (!view)
        std::exit(10);
    Lingmo::ui::PointF point{view->geometry().width / 2, view->geometry().height / 2};
    for (auto* node = view; node; node = node->parent())
        point += node->geometry().topLeft();
    Lingmo::ui::TestInput::click(window, point);
}
Lingmo::ui::PointF absolute(Lingmo::ui::View* view) {
    Lingmo::ui::PointF point{view->geometry().width / 2, view->geometry().height / 2};
    for (auto* node = view; node; node = node->parent())
        point += node->geometry().topLeft();
    return point;
}
void collect(Lingmo::ui::View* root, const std::string& name, std::vector<Lingmo::ui::View*>& found) {
    if (root->name() == name)
        found.push_back(root);
    for (const auto& child : root->children())
        collect(child.get(), name, found);
}
void pump(Lingmo::ui::Window& window, int rounds = 5) {
    for (int i = 0; i < rounds; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        Lingmo::ui::Application::instance()->loop().dispatch();
        window.grab();
    }
}
Lingmo::ui::Window* lastDialog(Lingmo::ui::Window& main) {
    auto& windows = Lingmo::ui::Application::instance()->windows();
    Lingmo::ui::Window* dialog = nullptr;
    for (auto* window : windows) {
        if (window != &main)
            dialog = window;
    }
    return dialog;
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 2)
        return 1;
    std::filesystem::create_directories(argv[1]);
    Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
    Lingmo::ui::TestInput::setGlassAvailable(true);
    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());
    const std::string directory = argv[1];
    for (const char* name : {"/clock.db", "/clock.db-wal", "/clock.db-shm", "/fallback.db", "/fallback.db-wal",
                             "/fallback.db-shm", "/dark.db", "/dark.db-wal", "/dark.db-shm", "/picker.db", "/picker.db-wal", "/picker.db-shm"})
        std::filesystem::remove(directory + name);
    Clock::ClockWindow window(directory + "/clock.db");
    window.window().setScale(1.25);
    window.show();
    auto& w = window.window();
    pump(w, 8);
    auto image = w.grab();
    if (!Lingmo::ui::TestInput::backgroundGlass(w) || image.pixel(30, 20).a >= 255 ||
        image.pixel(30, 200).a != 255)
        return 4;
    auto* tabs = find(w.contentView(), "clock-tabs");
    if (!tabs || !find(w.contentView(), "page-world") || !find(w.contentView(), "page-add") ||
        !find(w.contentView(), "world-night") || find(w.contentView(), "sidebar:world"))
        return 9;
    Lingmo::ui::PointF tabsCentre{tabs->geometry().width / 2, 0};
    for (auto* node = tabs; node; node = node->parent())
        tabsCentre += node->geometry().topLeft();
    if (std::abs(tabsCentre.x - w.size().width / 2) > 24)
        return 26;
    if (auto* map = dynamic_cast<Lingmo::ui::ImageView*>(find(w.contentView(), "world-image"));
        !map || map->status() != Lingmo::ui::ImageView::Status::Ready) {
        std::fprintf(stderr, "map status %d\n", map ? int(map->status()) : -1);
        return 18;
    }
    if (!image.savePng(directory + "/world-clock-preview.png"))
        return 2;

    for (const auto& page : {std::pair{"alarms", "alarms-preview.png"},
                             std::pair{"stopwatch", "stopwatch-preview.png"},
                             std::pair{"timers", "timers-preview.png"}}) {
        window.openPage(page.first);
        pump(w, 4);
        if (!w.grab().savePng(directory + "/" + page.second))
            return 3;
    }

    window.openPage("stopwatch");
    click(w, "stopwatch-toggle");
    pump(w, 6);
    click(w, "stopwatch-lap");
    pump(w, 6);
    click(w, "stopwatch-lap");
    pump(w, 6);
    click(w, "stopwatch-lap");
    pump(w, 2);
    if (!w.grab().savePng(directory + "/stopwatch-running-preview.png"))
        return 6;
    window.setAnalogStopwatch(true);
    pump(w, 4);
    if (!w.grab().savePng(directory + "/stopwatch-analog-preview.png"))
        return 12;
    window.setAnalogStopwatch(false);

    window.openPage("timers");
    pump(w, 2);
    auto* minutes = dynamic_cast<Lingmo::ui::TextField*>(find(w.contentView(), "timer-minutes"));
    auto* hours = find(w.contentView(), "timer-hours");
    auto* seconds = find(w.contentView(), "timer-seconds");
    auto* addTimer = find(w.contentView(), "add-timer");
    if (!hours || !minutes || !seconds || !addTimer || hours->parent() != minutes->parent() ||
        minutes->parent() != seconds->parent() || seconds->parent() != addTimer->parent() ||
        hours->geometry().x >= minutes->geometry().x || minutes->geometry().x >= seconds->geometry().x ||
        seconds->geometry().x >= addTimer->geometry().x || std::abs(hours->geometry().y - minutes->geometry().y) > 1)
        return 5;
    minutes->setText("1");
    click(w, "add-timer");
    pump(w, 6);
    if (!w.grab().savePng(directory + "/timer-running-preview.png"))
        return 7;

    window.openPage("alarms");
    click(w, "page-add");
    pump(w, 3);
    auto* editor = lastDialog(w);
    if (!editor)
        return 13;
    editor->grab();
    if (!editor->grab().savePng(directory + "/alarm-editor-preview.png"))
        return 14;
    if (auto* label = dynamic_cast<Lingmo::ui::TextField*>(find(editor->contentView(), "alarm-label")))
        label->setText("Read a book");
    click(*editor, "alarm-save");
    pump(w, 5);
    if (!w.grab().savePng(directory + "/alarms-filled-preview.png"))
        return 19;

    Lingmo::ui::TestInput::setGlassAvailable(false);
    Clock::ClockWindow fallbackWindow(directory + "/fallback.db");
    fallbackWindow.window().setScale(1.25);
    fallbackWindow.show();
    pump(fallbackWindow.window(), 4);
    const auto fallback = fallbackWindow.window().grab();
    if (Lingmo::ui::TestInput::backgroundGlass(fallbackWindow.window()) ||
        fallback.pixel(30, 20).a != 255)
        return 8;

    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::dark());
    {
        Clock::Store store(directory + "/dark.db");
        store.addWorldClock({"new-york", "New York", "America/New_York"});
        Clock::Alarm alarm;
        alarm.name = "Morning run";
        alarm.hour = 6;
        alarm.minute = 30;
        alarm.weekdays = 0x1f;
        alarm.nextOccurrenceUtc =
            Clock::nextAlarmOccurrenceUtc(alarm.hour, alarm.minute, alarm.weekdays,
                                          std::chrono::system_clock::now());
        store.saveAlarm(alarm);
    }
    Clock::ClockWindow darkWindow(directory + "/dark.db");
    darkWindow.window().setScale(1.25);
    darkWindow.show();
    auto& dw = darkWindow.window();
    pump(dw, 8);
    if (!dw.grab().savePng(directory + "/world-clock-dark.png"))
        return 11;
    darkWindow.openPage("alarms");
    pump(dw, 3);
    if (!dw.grab().savePng(directory + "/alarms-dark.png"))
        return 17;
    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());
    Clock::ClockWindow pickerWindow(directory + "/picker.db");
    pickerWindow.window().setScale(1.25);
    pickerWindow.show();
    auto& pw = pickerWindow.window();
    pump(pw, 4);
    click(pw, "page-add");
    pump(pw, 4);
    auto* picker = lastDialog(pw);
    if (!picker)
        return 20;
    picker->grab();
    if (!picker->grab().savePng(directory + "/add-city-preview.png"))
        return 21;
    if (auto* search = dynamic_cast<Lingmo::ui::TextField*>(find(picker->contentView(), "city-search"))) {
        search->setText("Tokyo");
        Lingmo::ui::Application::instance()->loop().dispatch();
        pump(*picker, 2);
    }
    click(*picker, "city-row");
    pump(pw, 8);
    if (!pw.grab().savePng(directory + "/world-with-tokyo-preview.png"))
        return 22;
    std::vector<Lingmo::ui::View*> cards;
    collect(pw.contentView(), "world-card", cards);
    if (cards.size() != 2)
        return 23;
    const auto from = absolute(cards[0]);
    const auto to = absolute(cards[1]);
    Lingmo::ui::TestInput::press(pw, from);
    Lingmo::ui::TestInput::movePointer(pw, {from.x + 20, from.y});
    Lingmo::ui::TestInput::movePointer(pw, {to.x + 40, to.y});
    Lingmo::ui::TestInput::release(pw, {to.x + 40, to.y});
    pump(pw, 8);
    {
        Clock::Store store(directory + "/picker.db");
        const auto clocks = store.worldClocks();
        if (clocks.size() != 2 || clocks[0].city != "Tokyo")
            return 24;
    }
    if (!pw.grab().savePng(directory + "/world-reordered-preview.png"))
        return 25;
    return 0;
}
