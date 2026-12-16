// Copyright 2026 Jordi Gomez <gnugomez@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef LINGMO_WAYLAND_PROTOCOLS_EXT_BACKGROUND_EFFECT_H_
#define LINGMO_WAYLAND_PROTOCOLS_EXT_BACKGROUND_EFFECT_H_

struct wl_display;
struct wl_global;

namespace Lingmo::Wayland {

// ext_background_effect_manager_v1: blur behind a surface region.
wl_global *createBackgroundEffectGlobal(wl_display *display);

} // namespace Lingmo::Wayland

#endif // LINGMO_WAYLAND_PROTOCOLS_EXT_BACKGROUND_EFFECT_H_
