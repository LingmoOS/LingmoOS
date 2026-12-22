// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pages/accounts/userrow.h"

#include <algorithm>
#include <string>

#include "base/i18n.h"
#include "ui/cell_layout.h"
#include "ui/label.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "widgets/iconbutton.h"
#include "widgets/metrics.h"
#include "widgets/useravatar.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::tr;

namespace settings {

UserRow::UserRow(std::shared_ptr<accounts::UserAccount> account, int64_t loggedInUid)
    : m_account(std::move(account))
    , m_loggedInUid(loggedInUid)
{
    // As much room above and below the picture as before it.
    setMinimumRowHeight(UserAvatar::kSize + 2 * metrics::cardHorizontalPadding);
    m_avatar = setLeading<UserAvatar>();
    m_avatar->onClicked = [this] {
        if (onPictureClicked)
            onPictureClicked();
    };
    m_userName = addContent<Label>();
    m_realName = addContent<Label>();
    addContent<View>()->setLayoutHints({.fillWidth = true});
    m_loggedIn = addContent<Label>(tr("Logged in"));
    m_info = addContent<IconButton>("info", 20);
    m_info->onClicked = [this] {
        if (onInfo)
            onInfo();
    };
    onClicked = [this] {
        if (onInfo)
            onInfo();
    };

    m_changed = m_account->changed.connect([this] { update(); });
    update();
}

UserRow::~UserRow() = default;

void UserRow::showPicture(const std::string& path)
{
    m_avatar->setPicture(path);
}

void UserRow::layout()
{
    const Theme& theme = Theme::current();
    m_realName->setColor(theme.disabledText);
    m_loggedIn->setColor(theme.disabledText);
    m_info->setColor(theme.highlight);
    ListRow::layout();
}

void UserRow::update()
{
    const std::string userName = m_account->userName();
    const std::string realName = m_account->realName();
    setName("user:" + userName);
    m_avatar->setUserName(userName);
    m_avatar->setPicture(m_account->iconFileName());
    m_userName->setText(userName);
    m_realName->setText(realName);
    m_realName->setVisible(realName != userName);
    m_loggedIn->setVisible(m_account->userId() == m_loggedInUid);
    requestLayout();
}

std::vector<std::shared_ptr<accounts::UserAccount>>
loggedInFirst(const std::vector<std::shared_ptr<accounts::UserAccount>>& accounts, int64_t loggedInUid)
{
    std::vector<std::shared_ptr<accounts::UserAccount>> ordered = accounts;
    std::stable_partition(ordered.begin(), ordered.end(),
                          [loggedInUid](const auto& account) { return account->userId() == loggedInUid; });
    return ordered;
}

} // namespace settings
