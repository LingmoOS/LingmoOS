// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/i18n.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace Lingmo::ui;
using Lingmo::i18n::tr;

namespace settings {

namespace {

class LicensesPage : public Page
{
public:
    explicit LicensesPage(SettingsWindow& window)
        : Page(window, tr("Open-Source Licenses"))
    {
        Section* lingmo = content()->addChild<Section>(tr("Lingmo"));
        Card* lingmoCard = lingmo->addChild<Card>(Card::Style::List);
        lingmoCard->addChild<InfoRow>(tr("Desktop and applications"), "GPL-3.0-or-later / BSD-3-Clause");
        lingmo->addChild<Footnote>(tr("Terminal and the icon theme are under the GNU General Public License 3.0."));

        Section* compositor = content()->addChild<Section>(tr("Compositor"));
        Card* compositorCard = compositor->addChild<Card>(Card::Style::List);
        compositorCard->addChild<InfoRow>(tr("Wayland and window management, designed after Chromium's Exo and Ash"),
                                          "BSD-3-Clause");
        compositorCard->addChild<InfoRow>(tr("Xwayland window manager and selection bridge, adapted from sommelier"),
                                          "BSD-3-Clause");
        compositorCard->addChild<InfoRow>(tr("Pointer acceleration curve"), "APSL-2.0");
        // Apple Public Source License 2.0, section 2.3: the executable carries a notice of where its source is.
        compositor->addChild<Footnote>(
                tr("The source code of the pointer acceleration curve is available under the Apple Public Source "
                   "License 2.0 at https://github.com/LingmoOS/lingmo-aurora."));
    }
};

} // namespace

static const PageRegistration registration("licenses", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<LicensesPage>(window);
});

} // namespace settings
