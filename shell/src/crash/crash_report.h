// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

namespace Lingmo::Crash {

// Where the compositor records a fatal crash or a startup failure for the
// session to show on the crash screen.
std::string reportPath();

// Starts capturing recent log lines and installs the fatal-signal handlers.
void install();

// Records a startup failure without a fatal signal, with the recent log tail.
void writeFailure(const char *reason);

} // namespace Lingmo::Crash
