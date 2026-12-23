// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <vector>

namespace dm {

// The paths the boot integrity check protects. Every field has a production
// default; tests point them into a temporary tree.
struct SystemPaths {
    std::string vendor = "/vendor";
    std::string system = "/system";
    std::string aurora = "/usr/bin/lingmo-aurora";
    // Packaged copy of lingmo-aurora kept outside the regular binary so a
    // deleted or corrupted /usr/bin/lingmo-aurora can be restored at boot.
    std::string auroraRecovery = "/usr/share/lingmo-aurora/lingmo-aurora.recovery";
    // Invalid entries found in place of a required path are moved here before
    // the directory or binary is recreated.
    std::string backupRoot = "/var/lib/lingmo-integrity/backup";
    std::string reportPath = "/run/lingmo-dm/system-integrity.txt";
    std::string crashScreen = "/usr/bin/lingmo-crash-screen";
    std::string plymouth = "/usr/bin/plymouth";
    bool quitPlymouth = true;
    bool repair = true;
};

struct SystemCheckResult {
    // Why the system failed the check.
    std::vector<std::string> errors;
    // Repairs that succeeded, in order.
    std::vector<std::string> repairs;
    // Problems that could not be repaired.
    std::vector<std::string> unresolved;

    bool failed() const { return !errors.empty(); }
};

// Checks that /vendor and /system are directories and that lingmo-aurora is
// present and executable, repairing what it can when `repair` is set.
SystemCheckResult checkSystemIntegrity(const SystemPaths &paths = {}, bool repair = true);

// Formats the result as the report shown on the blue screen.
std::string integrityReport(const SystemCheckResult &result);

// Boot-time gate for lingmo-dm: checks and repairs the system, shows the blue
// crash screen when anything was wrong, and returns false only when the
// problem remains unresolved after `maxAttempts` (0 means keep retrying with
// the screen up).
bool runBootIntegrityCheck(const SystemPaths &paths = {}, int holdMs = 5000,
                           int maxAttempts = 0);

} // namespace dm
