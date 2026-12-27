// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

#include "notice.h"
#include "reminderstore.h"

using Reminders::Smart;
using Reminders::Store;

TEST(ReminderStore, ASampleStartsWithAFewLists)
{
    const Store store = Store::sample();
    ASSERT_EQ(size_t(4), store.lists().size());
    EXPECT_EQ("groceries", store.lists()[3].id);
    const Reminders::List* groceries = store.list("groceries");
    ASSERT_NE(nullptr, groceries);
    const auto& sections = groceries->sections;
    ASSERT_EQ(size_t(2), sections.size());
    EXPECT_EQ("Bakery", sections[0].name);
    EXPECT_EQ(size_t(2), sections[0].items.size());
    EXPECT_EQ(size_t(4), store.total(*groceries));
    EXPECT_EQ(4, store.open(*groceries));
    EXPECT_EQ(0, store.completed(*groceries));
}

TEST(ReminderStore, TheSmartCardsCountEveryList)
{
    const Store store = Store::sample();
    const Reminders::SmartCounts counts = store.counts();
    EXPECT_EQ(0, counts.today);
    EXPECT_EQ(0, counts.scheduled);
    EXPECT_EQ(14, counts.all);
    EXPECT_EQ(0, counts.flagged);
    EXPECT_EQ(0, counts.completed);
    EXPECT_EQ(1, counts.assigned);

    EXPECT_EQ(counts.all, int(store.entries(Smart::All).size()));
    EXPECT_EQ(counts.assigned, int(store.entries(Smart::Assigned).size()));
}

TEST(ReminderStore, SampleRemindersHaveNoDatesOrNotifications)
{
    const Store store = Store::sample();
    for (const Reminders::List& list : store.lists()) {
        for (const Reminders::Section& section : list.sections) {
            for (const Reminders::Item& item : section.items) {
                EXPECT_TRUE(item.due.empty()) << item.title;
                EXPECT_EQ(Reminders::Repeat::Never, item.repeat) << item.title;
            }
        }
    }
    EXPECT_TRUE(Reminders::dueNotices(store, Store::today(), {}).empty());
}

TEST(ReminderStore, TickingAReminderMovesItToCompletedAndBack)
{
    Store store = Store::sample();
    store.setDone("groceries", 0, 0, true);
    EXPECT_EQ(3, store.open(*store.list("groceries")));
    EXPECT_EQ(1, store.completed(*store.list("groceries")));
    EXPECT_EQ(1, store.counts().completed);

    store.setDone("groceries", 0, 0, false);
    EXPECT_EQ(4, store.open(*store.list("groceries")));
    EXPECT_EQ(0, store.counts().completed);
}

TEST(ReminderStore, ClearingFinishedRemindersLeavesTheRest)
{
    Store store = Store::sample();
    store.setDone("groceries", 0, 0, true);
    store.setDone("groceries", 1, 1, true);
    EXPECT_EQ(2, store.clearCompleted("groceries"));
    EXPECT_EQ(2, store.total(*store.list("groceries")));
    EXPECT_EQ(0, store.completed(*store.list("groceries")));
    EXPECT_EQ("Bread", store.list("groceries")->sections[0].items[0].title);
}

TEST(ReminderStore, AnAddedReminderLandsInItsSection)
{
    Store store = Store::sample();
    store.addItem("groceries", "Bakery", "Rye bread", "🍞");
    EXPECT_EQ(5, store.total(*store.list("groceries")));
    EXPECT_EQ("Rye bread", store.list("groceries")->sections[0].items.back().title);

    store.addItem("groceries", "Frozen", "Peas");
    EXPECT_EQ(size_t(3), store.list("groceries")->sections.size());
    EXPECT_EQ("Frozen", store.list("groceries")->sections.back().name);
}

TEST(ReminderStore, AStoreSurvivesTheRoundTripThroughJson)
{
    Store store = Store::sample();
    store.setDone("groceries", 1, 0, true);
    const std::string text = store.toJson();
    const Store read = Store::fromJson(text);
    ASSERT_EQ(store.lists().size(), read.lists().size());
    EXPECT_EQ(4, read.total(*read.list("groceries")));
    EXPECT_EQ(1, read.completed(*read.list("groceries")));
    EXPECT_EQ("Milk", read.list("groceries")->sections[1].items[0].title);
    EXPECT_TRUE(read.list("groceries")->sections[1].items[0].done);
}

TEST(ReminderStore, ANewListStartsEmptyWithAnIdOfItsOwn)
{
    Store store = Store::sample();
    const std::string id = store.addList("Ideas");
    ASSERT_NE(nullptr, store.list(id));
    EXPECT_EQ("Ideas", store.list(id)->name);
    EXPECT_FALSE(store.list(id)->color.empty());
    EXPECT_FALSE(store.list(id)->icon.empty());
    EXPECT_EQ(size_t(5), store.lists().size());
    // No section until the first reminder makes one, named after the list.
    EXPECT_TRUE(store.list(id)->sections.empty());
    EXPECT_EQ(0, store.total(*store.list(id)));
    store.addItem(id, "Ideas", "Sketch the kitchen");
    ASSERT_EQ(size_t(1), store.list(id)->sections.size());
    EXPECT_EQ("Ideas", store.list(id)->sections[0].name);

    // A second list made in the same second must not take the same id.
    EXPECT_NE(id, store.addList("Ideas"));
}

TEST(ReminderStore, RenamingAListKeepsEverythingInIt)
{
    Store store = Store::sample();
    store.renameList("groceries", "Shopping");
    EXPECT_EQ("Shopping", store.list("groceries")->name);
    EXPECT_EQ(4, store.total(*store.list("groceries")));
    // An empty name is not a rename.
    store.renameList("groceries", "");
    EXPECT_EQ("Shopping", store.list("groceries")->name);
}

TEST(ReminderStore, RemovingAListTakesItsRemindersWithIt)
{
    Store store = Store::sample();
    const int before = store.counts().all;
    EXPECT_EQ(4, store.total(*store.list("groceries")));
    EXPECT_TRUE(store.removeList("groceries"));
    EXPECT_EQ(nullptr, store.list("groceries"));
    EXPECT_EQ(size_t(3), store.lists().size());
    EXPECT_EQ(before - 4, store.counts().all);
    // Removing what is not there reports it.
    EXPECT_FALSE(store.removeList("groceries"));
}

TEST(ReminderStore, FlaggingAndDatingAReminder)
{
    Store store = Store::sample();
    store.setFlagged("groceries", 0, 0, true);
    EXPECT_EQ(1, store.counts().flagged);
    ASSERT_EQ(size_t(1), store.entries(Smart::Flagged).size());
    EXPECT_EQ("Croissants", store.entries(Smart::Flagged)[0].item->title);

    store.setDue("groceries", 0, 0, Store::isoDay(0));
    EXPECT_EQ(1, store.counts().today);
    store.setDue("groceries", 0, 0, std::string());
    EXPECT_TRUE(store.entries(Smart::Today).empty());
    EXPECT_EQ(0, store.counts().today);
}

TEST(ReminderStore, AReminderMovesToAnotherListIntact)
{
    Store store = Store::sample();
    store.setFlagged("groceries", 0, 0, true);
    store.setDue("groceries", 0, 0, Store::isoDay(2));
    const int work = store.total(*store.list("work"));

    store.moveItem("groceries", 0, 0, "work");
    EXPECT_EQ(3, store.total(*store.list("groceries")));
    EXPECT_EQ(work + 1, store.total(*store.list("work")));
    const Reminders::Item& moved = store.list("work")->sections[0].items.back();
    EXPECT_EQ("Croissants", moved.title);
    EXPECT_TRUE(moved.flagged);
    EXPECT_EQ(Store::isoDay(2), moved.due);
}

TEST(ReminderStore, RemovingAReminderLeavesTheSection)
{
    Store store = Store::sample();
    store.removeItem("groceries", 0, 0);
    EXPECT_EQ(3, store.total(*store.list("groceries")));
    EXPECT_EQ(size_t(2), store.list("groceries")->sections.size());
    EXPECT_EQ("Bread", store.list("groceries")->sections[0].items[0].title);
    // Out of range does nothing at all.
    store.removeItem("groceries", 9, 9);
    EXPECT_EQ(3, store.total(*store.list("groceries")));
}

TEST(ReminderStore, ASectionIsAppendedOnce)
{
    Store store = Store::sample();
    store.addSection("groceries", "Frozen");
    EXPECT_EQ(size_t(3), store.list("groceries")->sections.size());
    store.addSection("groceries", "Frozen");
    EXPECT_EQ(size_t(3), store.list("groceries")->sections.size());
}

TEST(ReminderStore, AReminderCanBeGivenToSomeoneAndTakenBack)
{
    Store store = Store::sample();
    EXPECT_EQ(1, store.counts().assigned);
    store.setAssignee("groceries", 0, 0, "Mei");
    EXPECT_EQ(2, store.counts().assigned);
    EXPECT_EQ("Mei", store.list("groceries")->sections[0].items[0].assignee);
    EXPECT_EQ(2, int(store.entries(Smart::Assigned).size()));

    store.setAssignee("groceries", 0, 0, std::string());
    EXPECT_EQ(1, store.counts().assigned);
    EXPECT_TRUE(store.list("groceries")->sections[0].items[0].assignee.empty());
}

TEST(ReminderStore, ListsMoveOnePlaceAtATime)
{
    Store store = Store::sample();
    ASSERT_EQ("reminders", store.lists()[0].id);
    ASSERT_EQ("family", store.lists()[1].id);

    EXPECT_TRUE(store.moveList("family", -1));
    EXPECT_EQ("family", store.lists()[0].id);
    EXPECT_EQ("reminders", store.lists()[1].id);

    // Nothing moves past either end, and the store says so.
    EXPECT_FALSE(store.moveList("family", -1));
    EXPECT_TRUE(store.moveList("family", 1));
    EXPECT_EQ("reminders", store.lists()[0].id);
    EXPECT_FALSE(store.moveList("reminders", -1));
}

TEST(ReminderStore, RemovingASectionTakesItsReminders)
{
    Store store = Store::sample();
    const int before = store.counts().all;
    const size_t items = store.list("groceries")->sections[0].items.size();
    store.removeSection("groceries", "Bakery");
    ASSERT_EQ(size_t(1), store.list("groceries")->sections.size());
    EXPECT_EQ(0, store.list("groceries")->sections[0].name.compare("Dairy"));
    EXPECT_EQ(before - int(items), store.counts().all);
    // A name that is not there changes nothing.
    store.removeSection("groceries", "Bakery");
    EXPECT_EQ(size_t(1), store.list("groceries")->sections.size());
}

TEST(ReminderStore, TheViewSettingsTravelWithTheReminders)
{
    Store store = Store::sample();
    EXPECT_EQ(0, store.sortOrder());
    EXPECT_FALSE(store.hideCompleted());
    EXPECT_EQ(0, store.sidebarWidth());
    store.setSortOrder(2);
    store.setHideCompleted(true);
    store.setSidebarWidth(311);

    const Store read = Store::fromJson(store.toJson());
    EXPECT_EQ(2, read.sortOrder());
    EXPECT_TRUE(read.hideCompleted());
    EXPECT_EQ(311, read.sidebarWidth());
    // An order out of range falls back to the manual one.
    EXPECT_EQ(0, Store::fromJson(R"({"lists":[],"settings":{"sortOrder":9}})").sortOrder());
    // So does a width that is not one.
    EXPECT_EQ(0, Store::fromJson(R"({"lists":[],"settings":{"sidebarWidth":-40}})").sidebarWidth());
}

TEST(ReminderStore, BrokenJsonLeavesAnEmptyStore)
{
    const Store store = Store::fromJson("{not json");
    EXPECT_TRUE(store.lists().empty());
}

TEST(ReminderStore, DatesMoveByWholeDays)
{
    EXPECT_EQ("2026-03-01", Store::addDays("2026-02-28", 1));
    EXPECT_EQ("2024-03-01", Store::addDays("2024-02-29", 1));
    EXPECT_EQ("2026-01-01", Store::addDays("2025-12-31", 1));
    EXPECT_EQ("2026-03-31", Store::addDays("2026-04-01", -1));
    EXPECT_EQ(7, Store::daysBetween("2026-03-01", "2026-03-08"));
    EXPECT_EQ(-1, Store::daysBetween("2026-03-02", "2026-03-01"));
    EXPECT_EQ(365, Store::daysBetween("2026-01-01", "2027-01-01"));
    // Not a date at all: nothing to move, nothing to count.
    EXPECT_TRUE(Store::addDays("tomorrow", 1).empty());
    EXPECT_EQ(0, Store::daysBetween("", "2026-03-01"));
    EXPECT_TRUE(Store::addDays("2026-02-31", 0).empty());
}

TEST(ReminderStore, ARepeatingReminderKeepsItsOwnDayOfTheWeek)
{
    // A Thursday, ticked off on the Saturday after it was due.
    EXPECT_EQ("2026-03-12", Store::nextOccurrence("2026-03-05", Reminders::Repeat::Weekly, "2026-03-07"));
    // Several turns missed at once: the next one is still a Thursday.
    EXPECT_EQ("2026-03-19", Store::nextOccurrence("2026-03-05", Reminders::Repeat::Weekly, "2026-03-13"));
    // Daily counts from the day it is ticked, not from the date it was due.
    EXPECT_EQ("2026-03-08", Store::nextOccurrence("2026-03-01", Reminders::Repeat::Daily, "2026-03-07"));
    // Weekdays skip the weekend: Friday's turn is the Monday.
    EXPECT_EQ("2026-03-09", Store::nextOccurrence("2026-03-06", Reminders::Repeat::Weekdays, "2026-03-06"));
    // The 31st falls on the last day of a month that is shorter.
    EXPECT_EQ("2026-02-28", Store::nextOccurrence("2026-01-31", Reminders::Repeat::Monthly, "2026-01-31"));
    EXPECT_EQ("2026-03-31", Store::nextOccurrence("2026-01-31", Reminders::Repeat::Monthly, "2026-02-28"));
    EXPECT_EQ("2027-02-28", Store::nextOccurrence("2026-02-28", Reminders::Repeat::Yearly, "2026-02-28"));
    // A date still ahead does not move, and a reminder without a rule has no
    // next turn at all.
    EXPECT_EQ("2026-04-01", Store::nextOccurrence("2026-04-01", Reminders::Repeat::Daily, "2026-03-07"));
    EXPECT_TRUE(Store::nextOccurrence("2026-04-01", Reminders::Repeat::Never, "2026-03-07").empty());
}

TEST(ReminderStore, TickingARepeatingReminderMovesItOn)
{
    Store store = Store::sample();
    store.setDue("reminders", 0, 0, Store::isoDay(0));
    store.setRepeat("reminders", 0, 0, Reminders::Repeat::Daily);
    const Reminders::Item& water = store.list("reminders")->sections[0].items[0];
    ASSERT_EQ("Water the plants", water.title);
    ASSERT_EQ(Reminders::Repeat::Daily, water.repeat);

    EXPECT_TRUE(store.tick("reminders", 0, 0));
    const Reminders::Item& after = store.list("reminders")->sections[0].items[0];
    EXPECT_FALSE(after.done);
    EXPECT_EQ(Store::isoDay(1), after.due);
    EXPECT_EQ(0, store.completed(*store.list("reminders")));
}

TEST(ReminderStore, TickingAReminderWithoutARuleFinishesIt)
{
    Store store = Store::sample();
    EXPECT_FALSE(store.tick("groceries", 0, 0));
    EXPECT_TRUE(store.list("groceries")->sections[0].items[0].done);
    // And unticking it brings it back.
    EXPECT_FALSE(store.tick("groceries", 0, 0));
    EXPECT_FALSE(store.list("groceries")->sections[0].items[0].done);
}

TEST(ReminderStore, ARuleNeedsADateToCountFrom)
{
    Store store = Store::sample();
    ASSERT_TRUE(store.list("groceries")->sections[0].items[0].due.empty());
    store.setRepeat("groceries", 0, 0, Reminders::Repeat::Weekly);
    const Reminders::Item& item = store.list("groceries")->sections[0].items[0];
    EXPECT_EQ(Reminders::Repeat::Weekly, item.repeat);
    EXPECT_EQ(Store::isoDay(0), item.due);

    store.setRepeat("groceries", 0, 0, Reminders::Repeat::Never);
    EXPECT_EQ(Reminders::Repeat::Never, store.list("groceries")->sections[0].items[0].repeat);
}

TEST(ReminderStore, TheRuleSurvivesTheRoundTrip)
{
    Store store = Store::sample();
    store.setRepeat("groceries", 0, 0, Reminders::Repeat::Monthly);
    const Store read = Store::fromJson(store.toJson());
    const Reminders::Item& item = read.list("groceries")->sections[0].items[0];
    EXPECT_EQ(Reminders::Repeat::Monthly, item.repeat);
    // A reminder without a rule writes no field, and reads back as one.
    EXPECT_EQ(Reminders::Repeat::Never, read.list("groceries")->sections[0].items[1].repeat);
}

TEST(ReminderStore, OverdueRemindersWaitInToday)
{
    Store store = Store::sample();
    store.setDue("groceries", 0, 0, Store::isoDay(-3));
    EXPECT_EQ(1, store.counts().today);
    bool found = false;
    for (const Store::Entry& entry : store.entries(Smart::Today))
        found = found || (entry.item->title == "Croissants");
    EXPECT_TRUE(found);
}

TEST(ReminderStore, WhatComesDueIsAnnouncedOnce)
{
    Store store = Store::sample();
    const std::string day = Store::isoDay(0);
    store.setDue("reminders", 0, 0, day);
    store.setRepeat("reminders", 0, 0, Reminders::Repeat::Daily);
    store.setDue("reminders", 0, 2, day);
    const std::vector<Reminders::Notice> notices = Reminders::dueNotices(store, day, {});
    ASSERT_EQ(size_t(2), notices.size());
    EXPECT_EQ("Water the plants", notices[0].title);
    EXPECT_EQ("Book the train tickets", notices[1].title);
    EXPECT_EQ(0, notices[0].late);
    EXPECT_FALSE(notices[0].key.empty());

    // Told once, and the next look has nothing to say.
    std::set<std::string> told;
    for (const Reminders::Notice& notice : notices)
        told.insert(notice.key);
    EXPECT_TRUE(Reminders::dueNotices(store, day, told).empty());
}

TEST(ReminderStore, ARepeatingReminderComesRoundAgainTheNextDay)
{
    Store store = Store::sample();
    const std::string today = Store::isoDay(0);
    store.setDue("reminders", 0, 0, today);
    store.setRepeat("reminders", 0, 0, Reminders::Repeat::Daily);
    std::set<std::string> told;
    for (const Reminders::Notice& notice : Reminders::dueNotices(store, today, {}))
        told.insert(notice.key);

    // Tomorrow the one that repeats is still due, and says so again; the
    // one-off has been dealt with.
    const std::vector<Reminders::Notice> tomorrow =
        Reminders::dueNotices(store, Store::isoDay(1), told);
    ASSERT_EQ(size_t(1), tomorrow.size());
    EXPECT_EQ("Water the plants", tomorrow[0].title);
    EXPECT_EQ(1, tomorrow[0].late);
}

TEST(ReminderStore, AReminderMissedLongAgoIsNoLongerNews)
{
    Store store = Store::sample();
    store.setDue("groceries", 0, 0, Store::isoDay(-40));
    for (const Reminders::Notice& notice : Reminders::dueNotices(store, Store::isoDay(0), {}))
        EXPECT_NE("Croissants", notice.title);

    store.setDue("groceries", 0, 0, Store::isoDay(-3));
    bool found = false;
    for (const Reminders::Notice& notice : Reminders::dueNotices(store, Store::isoDay(0), {}))
        found = found || (notice.title == "Croissants" && notice.late == 3);
    EXPECT_TRUE(found);
}

TEST(ReminderStore, AFinishedReminderIsNotAnnounced)
{
    Store store = Store::sample();
    store.setDue("reminders", 0, 2, Store::isoDay(0));
    store.setDone("reminders", 0, 2, true); // Book the train tickets
    for (const Reminders::Notice& notice : Reminders::dueNotices(store, Store::isoDay(0), {}))
        EXPECT_NE("Book the train tickets", notice.title);
}

TEST(ReminderStore, IsDateAcceptsOnlyCalendarDates)
{
    EXPECT_TRUE(Store::isDate("2026-12-03"));
    EXPECT_TRUE(Store::isDate("2024-02-29"));
    EXPECT_FALSE(Store::isDate("2026-2-3"));
    EXPECT_FALSE(Store::isDate("2026-02-31"));
    EXPECT_FALSE(Store::isDate(""));
    EXPECT_FALSE(Store::isDate("tomorrow"));
}

TEST(ReminderStore, ReplaceReadsAStoreAndRefusesAnythingElse)
{
    const Store source = Store::sample();
    Store target = Store::sample();
    ASSERT_TRUE(target.replace(source.toJson()));
    EXPECT_EQ(source.lists().size(), target.lists().size());

    const std::string before = target.toJson();
    EXPECT_FALSE(target.replace("not a store"));
    EXPECT_FALSE(target.replace("{\"lists\":[]}"));
    EXPECT_EQ(before, target.toJson());
}
