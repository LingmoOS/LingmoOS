// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <vector>

namespace Reminders {

// How a reminder comes back. Ticking a repeating reminder off does not finish
// it: its date moves on to the next turn, so the same reminder is there again.
enum class Repeat {
    Never,
    Daily,
    Weekdays,
    Weekly,
    Monthly,
    Yearly,
};

// The token the store keeps for a rule: "", "daily", "weekdays", "weekly",
// "monthly" or "yearly". An unknown token is a reminder that does not repeat.
Repeat repeatOf(const std::string& token);
const char* repeatToken(Repeat repeat);

// One thing to do. A reminder belongs to a section of a list; the smart lists
// at the top of the sidebar are views over every item, not containers of their
// own.
struct Item {
    std::string title;
    std::string emoji;
    bool done = false;
    bool flagged = false;
    // Empty when nobody is assigned.
    std::string assignee;
    // An ISO date, empty when the reminder has none.
    std::string due;
    Repeat repeat = Repeat::Never;
};

struct Section {
    std::string name;
    std::vector<Item> items;
};

struct List {
    std::string id;
    std::string name;
    // "#RRGGBB", the tile the list's glyph sits on.
    std::string color;
    // A glyphs::name.
    std::string icon;
    std::vector<Section> sections;
};

// The six cards above My Lists.
enum class Smart {
    Today,
    Scheduled,
    All,
    Flagged,
    Completed,
    Assigned,
};

struct SmartCounts {
    int today = 0;
    int scheduled = 0;
    int all = 0;
    int flagged = 0;
    int completed = 0;
    int assigned = 0;

    int of(Smart smart) const;
};

// The reminders of every list, kept in a JSON file under the data directory.
class Store {
public:
    // Reads the stored reminders; on a fresh account, seeds the sample lists
    // and writes them.
    static Store load();
    // The lists a fresh install starts with, in memory only.
    static Store sample();
    // Reads a store from text; an empty store when it does not parse.
    static Store fromJson(const std::string& text);
    static Store& sampleFor(Store& target);

    const std::vector<List>& lists() const { return m_lists; }
    const List* list(const std::string& id) const;
    List* list(const std::string& id);

    // Every item of a list, done or not.
    int total(const List& list) const;
    // The items still to do.
    int open(const List& list) const;
    int completed(const List& list) const;
    SmartCounts counts() const;

    // The reminders behind a smart card, in list order.
    struct Entry {
        const List* list = nullptr;
        const Section* section = nullptr;
        const Item* item = nullptr;
    };
    std::vector<Entry> entries(Smart smart) const;

    void setDone(const std::string& listId, int section, int item, bool done);
    // Ticks a reminder off. A repeating one instead moves to its next turn and
    // stays open; true when it did.
    bool tick(const std::string& listId, int section, int item);
    void setFlagged(const std::string& listId, int section, int item, bool flagged);
    // An empty due date takes the reminder off the schedule.
    void setDue(const std::string& listId, int section, int item, const std::string& due);
    // A rule needs a date to count from: one without a date is given today.
    void setRepeat(const std::string& listId, int section, int item, Repeat repeat);
    // An empty name leaves the reminder unassigned.
    void setAssignee(const std::string& listId, int section, int item, const std::string& name);
    void removeItem(const std::string& listId, int section, int item);
    // Appends the reminder to the first section of another list, keeping its
    // flags and its due date.
    void moveItem(const std::string& listId, int section, int item, const std::string& toListId);
    // Empties the finished reminders of a list; returns how many went.
    int clearCompleted(const std::string& listId);
    // Appends a reminder to a section, creating the section when it is new.
    void addItem(const std::string& listId, const std::string& section, const std::string& title,
                 const std::string& emoji = {});

    // A new list with an unused id, named `name`. Returns its id.
    std::string addList(const std::string& name);
    void renameList(const std::string& id, const std::string& name);
    bool removeList(const std::string& id);
    // Swaps the list with the one `delta` places along; false at an end.
    bool moveList(const std::string& id, int delta);
    // Appends a section, or does nothing when the list already has that name.
    void addSection(const std::string& listId, const std::string& name);
    // Drops a section and everything in it.
    void removeSection(const std::string& listId, const std::string& name);

    // Today plus `daysAhead`, as "YYYY-MM-DD".
    static std::string isoDay(int daysAhead);
    // The day the app counts as today, "YYYY-MM-DD".
    static std::string today();
    // Whether `iso` is a calendar date, "YYYY-MM-DD".
    static bool isDate(const std::string& iso);
    // A date moved by whole days, "YYYY-MM-DD"; empty when it is not a date.
    static std::string addDays(const std::string& iso, int days);
    // Whole days from one date to another, negative when the second is
    // earlier; 0 when either is not a date.
    static int daysBetween(const std::string& from, const std::string& to);
    // The first turn of the rule after `day`. The reminder's own date when it
    // is still ahead, since nothing has to move; empty without a rule.
    static std::string nextOccurrence(const std::string& due, Repeat repeat,
                                      const std::string& day);

    // The view's own settings, kept beside the reminders: how the page is
    // ordered and whether finished ones are left out.
    int sortOrder() const { return m_sortOrder; }
    void setSortOrder(int order) { m_sortOrder = order; }
    bool hideCompleted() const { return m_hideCompleted; }
    void setHideCompleted(bool hide) { m_hideCompleted = hide; }
    // How wide the sidebar was left; 0 for the width the page starts at.
    int sidebarWidth() const { return m_sidebarWidth; }
    void setSidebarWidth(int width) { m_sidebarWidth = width; }

    std::string toJson(bool indented = true) const;
    // Writes to the data directory; false when it could not.
    bool save() const;
    // Replaces the lists with those in `text`, as a store read from the file
    // would be; false when the text is not a store or holds no lists. The
    // caller saves it.
    bool replace(const std::string& text);

    static std::string path();

private:
    // The reminder itself, bounds checked, for the setters above.
    Item* mutableItem(const std::string& listId, int section, int item);

    std::vector<List> m_lists;
    int m_sortOrder = 0;
    bool m_hideCompleted = false;
    int m_sidebarWidth = 0;
    bool m_persistent = false;
};

} // namespace Reminders
