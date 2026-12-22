// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <unistd.h>

#include "lingmo/accounts/accounts_manager.h"
#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/paths.h"
#include "pages/accounts/password.h"
#include "pages/accounts/passwordchanger.h"
#include "pages/accounts/userdetailsdialog.h"
#include "pages/accounts/userrow.h"
#include "pages/accounts/userdialogs.h"
#include "ui/dialog_window.h"
#include "ui/file_chooser.h"
#include "ui/cell_layout.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/sections.h"
#include "widgets/standardbutton.h"
#include "widgets/useravatar.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::format;
using Lingmo::i18n::tr;

namespace settings {

namespace {

// A quiet accent pill for a real account state such as "Logged in".
class Badge : public View
{
public:
    explicit Badge(std::string text)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(metrics::points(8));
        m_label->setWeight(600);
        m_label->setColor(ColorId::Highlight);
    }

    SizeF sizeHint() const override
    {
        const SizeF text = m_label->sizeHint();
        return {text.width + 2 * metrics::s, text.height + 2 * metrics::xxs};
    }

protected:
    void layout() override
    {
        m_label->setGeometry(
                localRect().shrunk({metrics::s, metrics::xxs, metrics::s, metrics::xxs}));
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        painter.fillRoundedRect(localRect(), localRect().height / 2,
                                theme.highlight.withAlpha(theme.darkMode ? 0.22 : 0.12));
    }

private:
    Label* m_label;
};

class AccountsPage : public Page
{
public:
    explicit AccountsPage(SettingsWindow& window)
        : Page(window, tr("Users"))
    {
        buildProfile();
        buildList();
        m_accountsChanged = m_manager.accountsChanged.connect([this] { updateUsers(); });
        updateUsers();
    }

private:
    using AccountPtr = accounts::AccountsManager::AccountPtr;

    void buildProfile()
    {
        m_profileSection = content()->addChild<Section>(tr("Current user"));
        m_profileSection->setName("accounts:current-user");

        Card* profile = m_profileSection->addChild<Card>(Card::Style::Padded);
        profile->setName("accounts:profile-card");
        RowLayout* header = profile->addChild<RowLayout>();
        header->setSpacing(metrics::l);
        header->setLayoutHints({.fillWidth = true});

        m_profileAvatar = header->addChild<UserAvatar>(72, true);
        m_profileAvatar->setName("accounts:profile-avatar");
        m_profileAvatar->setAccessibleName(tr("Change picture…"));
        m_profileAvatar->onClicked = [this] { choosePicture(m_currentAccount); };

        ColumnLayout* text = header->addChild<ColumnLayout>();
        text->setSpacing(metrics::xxs);
        text->setLayoutHints({.fillWidth = true});

        RowLayout* nameRow = text->addChild<RowLayout>();
        nameRow->setSpacing(metrics::s);
        nameRow->setLayoutHints({.fillWidth = true});
        m_profileName = nameRow->addChild<Label>();
        m_profileName->setName("accounts:profile-name");
        m_profileName->setFontSize(metrics::points(16));
        m_profileName->setWeight(700);
        m_profileName->setElide(Label::Elide::Right);
        m_profileName->setLayoutHints({.fillWidth = true});
        m_profileBadge = nameRow->addChild<Badge>(tr("Logged in"));
        m_profileBadge->setName("accounts:profile-badge");

        m_profileUsername = text->addChild<Label>();
        m_profileUsername->setName("accounts:profile-username");
        m_profileUsername->setFontSize(metrics::points(10));
        m_profileUsername->setColor(ColorId::DisabledText);
        m_profileUsername->setElide(Label::Elide::Right);
        m_profileUsername->setLayoutHints({.fillWidth = true});

        m_profileDetails = text->addChild<Label>();
        m_profileDetails->setName("accounts:profile-details");
        m_profileDetails->setFontSize(metrics::points(9));
        m_profileDetails->setColor(ColorId::DisabledText);
        m_profileDetails->setWrap(true);
        m_profileDetails->setLayoutHints({.fillWidth = true});

        Card* actions = m_profileSection->addChild<Card>(Card::Style::List);
        actions->setName("accounts:profile-actions");
        NavigationItem* picture = actions->addChild<NavigationItem>(tr("Change picture…"));
        picture->setName("accounts:change-picture");
        picture->onClicked = [this] { choosePicture(m_currentAccount); };
        NavigationItem* password = actions->addChild<NavigationItem>(tr("Change password…"));
        password->setName("accounts:change-password");
        password->onClicked = [this] { changePassword(m_currentAccount); };
        NavigationItem* details = actions->addChild<NavigationItem>(tr("Account details"));
        details->setName("accounts:account-details");
        details->onClicked = [this] { openDetails(m_currentAccount); };
    }

    void buildList()
    {
        m_accountsSection = content()->addChild<Section>(tr("All accounts"));
        m_accountsSection->setName("accounts:all-accounts");
        m_users = m_accountsSection->addChild<Card>(Card::Style::List);
        m_users->setName("accounts:list");
        m_users->setLayoutHints({.fillWidth = true});
        StandardButton* add = m_accountsSection->addChild<StandardButton>(tr("Add user"));
        add->setName("accounts:add-user");
        add->onClicked = [this] {
            m_addUser = std::make_unique<AddUserDialog>(settingsWindow(), m_manager);
            m_addUser->onClosed = [this] { dispose(m_addUser); };
            m_addUser->show();
        };
        m_accountsSection->addChild<Footnote>(
                tr("Other accounts can sign in to this computer with their own password."));
    }

    // Lets a dialog finish the event that closed it before it goes.
    template<typename T>
    static void dispose(std::unique_ptr<T>& dialog)
    {
        std::shared_ptr<T> closing(dialog.release());
        base::EventLoop::current()->post([closing] {});
    }

    void updateUsers()
    {
        // Rows that are still there are kept; the one logged in goes first.
        std::vector<std::unique_ptr<View>> previous;
        while (!m_users->children().empty())
            previous.push_back(m_users->takeChild(m_users->children().front().get()));
        const auto accounts = loggedInFirst(m_manager.accounts(), int64_t(getuid()));
        for (const auto& account : accounts) {
            std::unique_ptr<View> row;
            for (auto& view : previous) {
                if (view && static_cast<UserRow*>(view.get())->account() == account) {
                    row = std::move(view);
                    break;
                }
            }
            if (!row)
                row = makeRow(account);
            m_users->addChild(std::move(row));
        }
        m_users->setVisible(!accounts.empty());

        std::shared_ptr<accounts::UserAccount> current;
        for (const auto& account : accounts) {
            if (account->userId() == int64_t(getuid())) {
                current = account;
                break;
            }
        }
        if (current != m_currentAccount) {
            m_currentChanged.reset();
            m_currentAccount = current;
            if (m_currentAccount)
                m_currentChanged = m_currentAccount->changed.connect([this] { updateProfile(); });
        }
        updateProfile();

        // The details of an account that is gone close with it.
        if (m_details && std::find(accounts.begin(), accounts.end(), m_details->account()) == accounts.end())
            m_details->close();
    }

    void updateProfile()
    {
        const bool have = m_currentAccount != nullptr;
        m_profileSection->setVisible(have);
        if (!have)
            return;

        const std::string userName = m_currentAccount->userName();
        const std::string displayName = m_currentAccount->displayName();
        m_profileName->setText(displayName.empty() ? userName : displayName);
        m_profileUsername->setText(userName.empty() ? std::string() : "@" + userName);
        m_profileUsername->setVisible(!userName.empty());
        std::string details = m_currentAccount->accountType() == accounts::UserAccount::Administrator
                                      ? tr("Administrator")
                                      : tr("Standard");
        const std::string email = m_currentAccount->email();
        if (!email.empty())
            details += " · " + email;
        m_profileDetails->setText(details);
        m_profileDetails->setVisible(!details.empty());
        m_profileAvatar->setUserName(userName.empty() ? displayName : userName);
        m_profileAvatar->setPicture(m_currentAccount->iconFileName());
    }

    std::unique_ptr<View> makeRow(const AccountPtr& account)
    {
        auto row = std::make_unique<UserRow>(account, int64_t(getuid()));
        row->onPictureClicked = [this, account] { choosePicture(account); };
        row->onInfo = [this, account] { openDetails(account); };
        return row;
    }

    void choosePicture(const AccountPtr& account)
    {
        if (!account)
            return;
        m_chooser = std::make_unique<FileChooser>(&settingsWindow().window());
        m_chooser->setMode(FileChooser::Mode::OpenFile);
        // As QML's FileDialog, window-modal.
        m_chooser->setModal(true);
        m_chooser->setFilters(
                {FileChooser::Filter::fromNameFilter(
                         format(tr("Image files ({patterns})"),
                                {{"patterns", "*.jpg *.jpeg *.png *.webp *.bmp *.tif *.tiff *.avif"}})),
                 FileChooser::Filter::fromNameFilter(tr("All files (*)"))});
        m_chooser->setCurrentFolder(base::paths::userDirectory(base::paths::UserDirectory::Pictures));
        m_chooser->onAccepted = [this, account](const std::vector<std::string>& paths, const std::string&) {
            if (paths.empty())
                return;
            account->setIconFileName(paths.front());
            // Shown from the file picked while the service copies it.
            for (const auto& child : m_users->children()) {
                auto* row = static_cast<UserRow*>(child.get());
                if (row->account() == account)
                    row->showPicture(paths.front());
            }
            if (account == m_currentAccount)
                m_profileAvatar->setPicture(paths.front());
        };
        m_chooser->open();
    }

    void openDetails(const AccountPtr& account)
    {
        if (!account || m_details)
            return;
        m_details = std::make_unique<UserDetailsDialog>(settingsWindow(), account, int64_t(getuid()));
        m_details->onChangePassword = [this, account] { changePassword(account); };
        m_details->onDelete = [this, account] { deleteUser(account); };
        m_details->onClosed = [this] { dispose(m_details); };
        m_details->show();
    }

    void changePassword(const AccountPtr& account)
    {
        if (!account)
            return;
        // The user's own goes through PAM, which asks for the current
        // password and updates the login keyring with it.
        const bool own = account->userId() == int64_t(getuid());
        m_changePassword = std::make_unique<ChangePasswordDialog>(
                settingsWindow(), account->userName(), own ? std::make_unique<PasswordChanger>() : nullptr);
        m_changePassword->onPasswordSubmitted = [account](const std::string& password) {
            account->setPassword(cryptPassword(password));
        };
        m_changePassword->onClosed = [this] { dispose(m_changePassword); };
        m_changePassword->show();
    }

    void deleteUser(const AccountPtr& account)
    {
        if (!account)
            return;
        const int64_t uid = account->userId();
        if (uid == int64_t(getuid()))
            return;
        m_confirm = std::make_unique<ConfirmDialog>(
                &settingsWindow().window(), tr("Delete this user"),
                format(tr("Delete user “{name}”? Their home directory and its contents will be permanently deleted. "
                          "This cannot be undone."),
                       {{"name", account->userName()}}));
        m_confirm->setCancelText(tr("Cancel"));
        m_confirm->setConfirmText(tr("Delete"));
        m_confirm->setDestructive(true);
        m_confirm->onAccepted = [this, uid] { m_manager.deleteUser(uid, true); };
        m_confirm->show();
    }

    accounts::AccountsManager m_manager;
    base::Subscription m_accountsChanged;
    base::Subscription m_currentChanged;
    std::shared_ptr<accounts::UserAccount> m_currentAccount;
    Section* m_profileSection = nullptr;
    UserAvatar* m_profileAvatar = nullptr;
    Label* m_profileName = nullptr;
    Label* m_profileUsername = nullptr;
    Label* m_profileDetails = nullptr;
    Badge* m_profileBadge = nullptr;
    Section* m_accountsSection = nullptr;
    Card* m_users;
    std::unique_ptr<UserDetailsDialog> m_details;
    std::unique_ptr<AddUserDialog> m_addUser;
    std::unique_ptr<ChangePasswordDialog> m_changePassword;
    std::unique_ptr<ConfirmDialog> m_confirm;
    std::unique_ptr<FileChooser> m_chooser;
};

} // namespace

static const PageRegistration registration("accounts", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<AccountsPage>(window);
});

} // namespace settings
