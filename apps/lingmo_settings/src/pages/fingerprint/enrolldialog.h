// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <string>

#include "base/signal.h"
#include "lingmo/fprint/fingerprint_reader.h"
#include "widgets/formdialog.h"

namespace Lingmo::ui {
class Animation;
class DialogButton;
class Label;
class RowLayout;
}

namespace settings {

class FingerprintView;

// Records one fingerprint: a print that fills in as the finger is placed on
// the sensor again and again, and what to do next under it. It opens on an
// enrollment that has started, and closes at once when polkit was refused.
// Cancel (or Escape) closes it and stops the enrollment.
class EnrollDialog : public FormDialog
{
public:
    EnrollDialog(SettingsWindow& parent, Lingmo::fprint::Reader& reader,
                 std::unique_ptr<Lingmo::fprint::Enrollment> enrollment);
    ~EnrollDialog() override;

private:
    void watch();
    void update();
    void tryAgain();
    void showAction(bool show);

    Lingmo::fprint::Reader& m_reader;
    std::unique_ptr<Lingmo::fprint::Enrollment> m_enrollment;
    Lingmo::base::Subscription m_changed;
    FingerprintView* m_print;
    Lingmo::ui::Label* m_title;
    Lingmo::ui::Label* m_detail;
    Lingmo::ui::RowLayout* m_buttons;
    std::unique_ptr<Lingmo::ui::Animation> m_fade;
    Lingmo::ui::DialogButton* m_cancel;
    Lingmo::ui::DialogButton* m_action;
};

} // namespace settings
