// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <clocale>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>

#include <libintl.h>

#include "reminderswindow.h"
#include "ui/about_dialog.h"
#include "ui/application.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "ui/test_input.h"
#include "ui/view.h"
#include "ui/theme.h"
#include "ui/window.h"

int main(int argc, char** argv)
{
    if (argc != 2)
        return 1;
    std::filesystem::create_directories(argv[1]);
    // A fresh data directory, so the preview always shows the seed lists.
    const std::string data = std::string(argv[1]) + "/data";
    std::error_code error;
    std::filesystem::remove_all(data, error);
    setenv("XDG_DATA_HOME", data.c_str(), 1);

    // The reference shots are in English whatever the session language is: a
    // preview that changed with the machine it ran on would be no reference.
    // The application follows the session language once it runs, so the
    // language is set before it starts rather than after.
    setenv("LANGUAGE", "C", 1);
    setenv("LANG", "C", 1);
    setenv("LC_ALL", "C", 1);
    setlocale(LC_ALL, "C");

    Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
    // The catalog the build wrote, not an installed one: the test must not need
    // the package to be installed first.
    Lingmo::I18n::setDomain("lingmo-reminders");
    bindtextdomain("lingmo-reminders", REMINDERS_LOCALE_DIR);
    // Dates read from the locale the process read before the one above.
    Lingmo::base::Locale::reloadSystem();

    for (bool dark : {false, true}) {
        Lingmo::ui::Theme::setCurrent(dark ? Lingmo::ui::Theme::dark() : Lingmo::ui::Theme::light());
        Reminders::RemindersWindow window;
        window.selectList("groceries");
        window.window().setScale(1.0);
        window.show();
        const std::string suffix = dark ? "dark" : "light";
        if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-" + suffix + ".png"))
            return 2;
        // A second shot with two reminders ticked off: the checked circle and
        // the completed line have to read, not just the empty state. The press
        // goes to the row itself, so the checkbox's hit box is covered too.
        const auto findRow = [](Lingmo::ui::View* root, const std::string& name,
                                const auto& self) -> Lingmo::ui::View* {
            if (!root)
                return nullptr;
            if (root->name() == name)
                return root;
            for (const auto& child : root->children())
                if (Lingmo::ui::View* hit = self(child.get(), name, self))
                    return hit;
            return nullptr;
        };
        // Both shots start from the same unticked row, whatever the last
        // iteration left in the store.
        window.store().setDone("groceries", 0, 0, false);
        window.refresh();
        // Laying out is what a frame does; the row has no place on screen
        // until one has been drawn.
        window.window().grab();
        Lingmo::ui::View* row = findRow(window.window().contentView(), "item-row-0-0", findRow);
        if (!row)
            return 3;
        Lingmo::ui::TestInput::click(window.window(), row->mapToWindow({12, 21}));

        const Reminders::List* groceries = window.store().list("groceries");
        if (!groceries || groceries->sections.empty() || groceries->sections[0].items.empty()
            || !groceries->sections[0].items[0].done)
            return 3;
        // The pointer leaves the row, so the shot shows the page rather than
        // the button being under the mouse.
        Lingmo::ui::TestInput::leavePointer(window.window());
        window.store().setDone("groceries", 1, 0, true);
        window.refresh();
        if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-" + suffix + "-done.png"))
            return 2;
        if (!dark) {
            // A list whose only section carries the list's name shows its rows
            // without a second title over them.
            window.selectList("reminders");
            if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-simple.png"))
                return 2;
            window.selectList("groceries");
            window.refresh();

            // The sidebar drags narrower until the cards are one across, which
            // is as narrow as it goes.
            window.setSidebarWidth(Reminders::RemindersWindow::kSidebarMinWidth);
            if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-narrow.png"))
                return 2;
            window.setSidebarWidth(Reminders::RemindersWindow::kSidebarDefaultWidth);
            window.refresh();

            // The splitter follows the pointer, and stops at the narrowest the
            // sidebar goes however far it is pulled.
            window.window().grab();
            const double start = window.sidebarWidth();
            const auto at = [](double x) { return Lingmo::ui::PointF{x, 400}; };
            Lingmo::ui::TestInput::press(window.window(), at(start));
            Lingmo::ui::TestInput::movePointer(window.window(), at(start - 40));
            Lingmo::ui::TestInput::release(window.window(), at(start - 40));
            if (std::abs(window.sidebarWidth() - (start - 40)) > 1.5)
                return 10;
            // The splitter sits where the last drag left it once the page has
            // laid out again.
            window.window().grab();
            Lingmo::ui::TestInput::press(window.window(), at(window.sidebarWidth()));
            Lingmo::ui::TestInput::movePointer(window.window(), at(20));
            Lingmo::ui::TestInput::release(window.window(), at(20));
            if (std::abs(window.sidebarWidth() - Reminders::RemindersWindow::kSidebarMinWidth) > 1.5)
                return 10;
            // Back to where the reference shots expect it, in memory and in the
            // store the next window reads.
            window.setSidebarWidth(Reminders::RemindersWindow::kSidebarDefaultWidth);
            window.saveSidebarWidth();
            window.refresh();

            // A section folds away when its title is pressed, and the page
            // closes up over it; pressing again brings it back.
            window.window().grab();
            Lingmo::ui::View* section = findRow(window.window().contentView(), "section", findRow);
            if (!section)
                return 11;
            const double openHeight = section->geometry().height;
            Lingmo::ui::TestInput::click(window.window(), section->mapToWindow({60, 12}));
            // Laying out is what a frame does.
            window.window().grab();
            if (section->geometry().height >= openHeight - 100)
                return 11;
            // Somewhere else on the title, or the two presses would be a
            // double click, which renames instead of unfolding.
            Lingmo::ui::TestInput::click(window.window(), section->mapToWindow({140, 22}));
            window.window().grab();
            if (std::abs(section->geometry().height - openHeight) > 1.5)
                return 11;

            // The search filters the page as it is typed.
            window.setSearch("mil");
            if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-search.png"))
                return 2;
            // The search covers every list, not only the one on screen.
            window.setSearch("sprint");
            if (window.heading() != "Search")
                return 6;
            if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-search-all.png"))
                return 2;
            window.setSearch("");
            window.refresh();

            // A section added from the list's menu shows up straight away, with
            // its own circle to add into, even while it is empty.
            window.addSection("groceries");
            if (window.store().list("groceries")->sections.size() != 3)
                return 5;
            window.store().list("groceries")->sections.pop_back();
            window.refresh();

            // Sorting by name reorders the rows of every section.
            window.setSort(Reminders::RemindersWindow::Sort::Title);
            if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-sorted.png"))
                return 2;
            window.setSort(Reminders::RemindersWindow::Sort::Manual);

            // A new list starts with a section and nothing in it, and the page
            // says so instead of drawing a blank sheet. Its name opens in the
            // row's editor; what is typed replaces the placeholder.
            window.createList();
            const std::string created_id = window.listId();
            Lingmo::ui::TestInput::setKeyboardFocus(window.window(), true);
            Lingmo::ui::TestInput::typeText(window.window(), "Ideas");
            Lingmo::ui::TestInput::typeKey(window.window(), Lingmo::ui::key::Return);
            const Reminders::List* created = window.store().list(created_id);
            if (!created || created->name != "Ideas")
                return 4;
            if (!created->sections.empty())
                return 4;
            if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-empty.png"))
                return 2;
            // Removing a list takes its reminders with it; the preview does not
            // keep the one it just made. The deletion leaves an Undo behind.
            window.deleteList(created_id);
            if (window.store().list(created_id))
                return 8;
            window.undo();
            if (!window.store().list(created_id))
                return 12;
            // Nothing of the preview's own is kept for the next window.
            window.deleteList(created_id);

            // The glass window, as a compositor that can draw glass gives it:
            // the sidebar is a tint over the blurred desktop, not a solid plate.
            Lingmo::ui::TestInput::setGlassAvailable(true);
            {
                Reminders::RemindersWindow glassWindow;
                glassWindow.selectList("groceries");
                glassWindow.window().setScale(1.0);
                glassWindow.show();
                if (!glassWindow.window().grab().savePng(
                        std::string(argv[1]) + "/reminders-glass.png"))
                    return 2;
            }
            Lingmo::ui::TestInput::setGlassAvailable(false);

            // The About description is a single line in a 300 wide dialog, so
            // the string has to fit inside it rather than run off both edges.
            const auto findLabel = [](Lingmo::ui::View* root, const std::string& text,
                                      const auto& self) -> Lingmo::ui::Label* {
                if (!root)
                    return nullptr;
                if (auto* label = dynamic_cast<Lingmo::ui::Label*>(root);
                    label && label->text() == text)
                    return label;
                for (const auto& child : root->children())
                    if (Lingmo::ui::Label* hit = self(child.get(), text, self))
                        return hit;
                return nullptr;
            };
            const std::string description =
                Lingmo::I18n::tr("Lists, due dates, repeats and due notices.");
            Lingmo::ui::AboutDialog about(&window.window());
            about.setName(Lingmo::I18n::tr("Reminders"));
            about.setIconSource("planner");
            about.setDescription(description);
            about.show();
            about.window()->setScale(1.0);
            about.window()->grab();
            const Lingmo::ui::Label* descriptionLabel =
                findLabel(about.window()->contentView(), description, findLabel);
            if (!descriptionLabel || descriptionLabel->geometry().width > about.window()->size().width)
                return 14;
            if (!about.window()->grab().savePng(std::string(argv[1]) + "/reminders-about.png"))
                return 2;
        }
    }

    // A repeating reminder ticked off moves to its next turn instead of
    // finishing: the row keeps its place, dated again, its circle still empty.
    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());
    {
        Reminders::RemindersWindow window;
        window.selectList("reminders");
        window.window().setScale(1.0);
        window.show();
        window.window().grab();
        const Reminders::Item before = window.store().list("reminders")->sections[0].items[0];
        if (before.repeat == Reminders::Repeat::Never || before.due.empty())
            return 9;
        window.toggleItem("reminders", 0, 0);
        const Reminders::Item& after = window.store().list("reminders")->sections[0].items[0];
        if (after.done || after.due == before.due || after.title != before.title)
            return 9;
        window.refresh();
        if (!window.window().grab().savePng(std::string(argv[1]) + "/reminders-repeat.png"))
            return 2;
    }

    // And the same page in Chinese, from the catalog the build made: proof that
    // the strings really are looked up, not just marked. A machine without the
    // locale skips it, since the catalogs themselves are checked by the
    // translations test. It comes last because a catalog is read once per
    // process: a window opened after this one would be Chinese too.
    setenv("LANGUAGE", "zh_CN", 1);
    if (setlocale(LC_ALL, "zh_CN.UTF-8")) {
        // The dates are written in the session language too, so the shot is
        // not Chinese around English month names. The locale is read from the
        // environment rather than from setlocale(), so both are set.
        setenv("LC_ALL", "zh_CN.UTF-8", 1);
        Lingmo::base::Locale::reloadSystem();
        if (std::string(Lingmo::I18n::tr("Today")) != "今天"
            || std::string(Lingmo::I18n::tr("Search")) != "搜索")
            return 7;
        // The page a Chinese machine shows on its first run: the store is
        // seeded here, under this language, so the lists it starts with are
        // named in it. The shot above worked on a store seeded in English.
        const std::string chineseData = std::string(argv[1]) + "/data-zh";
        setenv("XDG_DATA_HOME", chineseData.c_str(), 1);
        Reminders::RemindersWindow localized;
        if (localized.store().lists().empty() || localized.store().lists().front().name != "提醒事项")
            return 7;
        localized.selectList("groceries");
        localized.window().setScale(1.0);
        localized.show();
        if (!localized.window().grab().savePng(std::string(argv[1]) + "/reminders-zh_CN.png"))
            return 2;
        unsetenv("LANGUAGE");
        setenv("LC_ALL", "C", 1);
        Lingmo::base::Locale::reloadSystem();
    } else {
        unsetenv("LANGUAGE");
    }

    // A smart view with nothing to show still takes a new reminder: the empty
    // state and + put it into the first list and show that page, rather than
    // doing nothing because the view itself holds no list to add beside.
    {
        const std::string smartData = std::string(argv[1]) + "/data-smart";
        setenv("XDG_DATA_HOME", smartData.c_str(), 1);
        Reminders::RemindersWindow smart;
        smart.selectSmart(Reminders::Smart::Flagged);
        if (!smart.store().entries(Reminders::Smart::Flagged).empty())
            return 13;
        const Reminders::List& first = smart.store().lists().front();
        const size_t before = first.sections.empty() ? 0 : first.sections.front().items.size();
        smart.addItemToCurrent();
        if (smart.mode() != Reminders::RemindersWindow::Mode::List)
            return 13;
        const Reminders::List* target = smart.store().list(smart.listId());
        if (!target || target->sections.empty()
            || target->sections.front().items.size() != before + 1)
            return 13;
    }
    return 0;
}
