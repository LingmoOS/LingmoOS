// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/signal.h"
#include "lingmo/accounts/accounts_manager.h"
#include "ui/view.h"

namespace Lingmo::ui {
class Label;
class ScrollView;
}

namespace settings {

struct PageInfo;
class SearchField;
class SidebarFade;
class SidebarIdentity;
class SidebarList;

// The window's left column: its title, a search field, and the pages by
// category. Typing lists matching pages, sub pages included, in place of the
// categories; Up and Down walk the sidebar or the results, Return opens one,
// and Escape clears the search.
class Sidebar : public Lingmo::ui::View
{
public:
    Sidebar();
    ~Sidebar() override;

    // The sidebar pages shown, in order, and the root pages search also looks
    // through (including unlisted pages such as Users).
    void setEntries(std::vector<const PageInfo*> entries,
                    std::vector<const PageInfo*> searchEntries = {});
    // Takes its text again after the session language changed.
    void retranslate();
    const std::vector<const PageInfo*>& entries() const { return m_entries; }
    // Sub pages whose entry is unavailable stay out of search results.
    void setSubPageAvailable(const std::string& id, bool available);

    // The page shown, and the sidebar page it belongs to.
    void setCurrent(const std::string& page, const std::string& rootPage);

    void focusSearch();
    bool isSearching() const;
    // A press at this point of the window, outside the search field, takes
    // the focus off it.
    void releaseSearch(Lingmo::ui::PointF windowPosition);

    // The title's text, laid out as the header's title lines up with it.
    Lingmo::ui::Label* titleLabel() const { return m_title; }

    // A click on a sidebar page, or a search result opened.
    std::function<void(const std::string& page, const std::string& rootPage)> onActivated;

    Lingmo::ui::SizeF sizeHint() const override;
    bool acceptsFocus() const override { return true; }

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;
    bool keyPress(const Lingmo::ui::KeyEvent& event) override;

private:
    // The veils' strength, from how much each list is cut off under them.
    void updateFades();

    struct Result
    {
        const PageInfo* page;
        const PageInfo* rootPage;
    };

    void updateResults();
    void openResult(int index);
    void updateAccount();
    void refreshIdentityUser();

    // The accounts service keeps the real picture and names the Users page
    // shows; the sidebar follows the same account so both avatars agree.
    Lingmo::Accounts::AccountsManager m_accounts;
    base::Subscription m_accountsChanged;
    std::shared_ptr<Lingmo::Accounts::UserAccount> m_userAccount;
    base::Subscription m_userChanged;
    std::vector<const PageInfo*> m_entries;
    std::vector<const PageInfo*> m_searchEntries;
    std::vector<std::string> m_unavailableSubPages;
    std::vector<Result> m_results;
    int m_currentResult = -1;
    std::string m_currentPage;
    std::string m_currentRootPage;
    Lingmo::ui::Label* m_title;
    SearchField* m_search;
    SidebarIdentity* m_identity;
    Lingmo::ui::ScrollView* m_listScroll;
    SidebarList* m_list;
    Lingmo::ui::ScrollView* m_resultsScroll;
    SidebarList* m_resultsList;
    SidebarFade* m_topFade;
    SidebarFade* m_bottomFade;
    Lingmo::ui::Label* m_noResults;
};

} // namespace settings
