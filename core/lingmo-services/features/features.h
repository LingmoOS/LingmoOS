// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace services_features {

// Feature ids owned by the lingmo-services component. Keep these in sync
// with features/*.conf, which install the manifests read by lingmo-policyd.
inline constexpr char kCrashDialogs[] = "org.lingmo.feature.crash.dialogs";
inline constexpr char kUpdateAutoCheck[] = "org.lingmo.feature.updates.automatic";

} // namespace services_features
