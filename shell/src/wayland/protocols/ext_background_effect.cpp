// Copyright 2026 Jordi Gomez <gnugomez@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "wayland/protocols/ext_background_effect.h"

#include <ext-background-effect-v1-server-protocol.h>
#include <memory>
#include <new>
#include <unordered_set>

#include "base/region.h"
#include "compositor/surface.h"
#include "compositor/surface_observer.h"
#include "wayland/server_util.h"

namespace Lingmo::Wayland {
namespace {

// Surfaces that have a background effect object, for background_effect_exists.
std::unordered_set<const compositor::Surface *> &surfacesWithEffect()
{
    static std::unordered_set<const compositor::Surface *> surfaces;
    return surfaces;
}

base::Region regionToLogical(const base::Region &region, double scale)
{
    if (scale == 1)
        return region;
    base::Region result;
    for (const base::Rect &rect : region)
        result += clientToLogical(rect, scale);
    return result;
}

class BackgroundEffect final : public compositor::SurfaceObserver
{
public:
    explicit BackgroundEffect(compositor::Surface *surface)
        : m_surface(surface)
    {
        surface->addSurfaceObserver(this);
        surfacesWithEffect().insert(surface);
    }

    ~BackgroundEffect() override
    {
        if (!m_surface)
            return;
        // The effect goes away with the surface's next commit.
        if (m_hasBlur)
            m_surface->setBackgroundBlurRegion({});
        surfacesWithEffect().erase(m_surface);
        m_surface->removeSurfaceObserver(this);
    }

    compositor::Surface *surface() const { return m_surface; }

    void setBlurRegion(const base::Region &region)
    {
        m_hasBlur = !region.isEmpty();
        m_surface->setBackgroundBlurRegion(region);
    }

    void onSurfaceDestroying(compositor::Surface *surface) override
    {
        surfacesWithEffect().erase(surface);
        surface->removeSurfaceObserver(this);
        m_surface = nullptr;
    }

private:
    compositor::Surface *m_surface;
    bool m_hasBlur = false;
};

void destroy(wl_client *, wl_resource *resource)
{
    wl_resource_destroy(resource);
}

void setBlurRegion(wl_client *client, wl_resource *resource, wl_resource *regionResource)
{
    auto *effect = getUserDataAs<BackgroundEffect>(resource);
    if (!effect->surface()) {
        wl_resource_post_error(resource, EXT_BACKGROUND_EFFECT_SURFACE_V1_ERROR_SURFACE_DESTROYED,
                               "the surface has been destroyed");
        return;
    }
    // The region is copied: the client may destroy or reuse the wl_region.
    const base::Region region = regionResource
            ? regionToLogical(*getUserDataAs<base::Region>(regionResource), clientScale(client))
            : base::Region();
    effect->setBlurRegion(region);
}

const struct ext_background_effect_surface_v1_interface effectImplementation = {destroy,
                                                                                setBlurRegion};

void getBackgroundEffect(wl_client *client, wl_resource *manager, uint32_t id,
                         wl_resource *surfaceResource)
{
    auto *surface = getUserDataAs<compositor::Surface>(surfaceResource);
    if (surfacesWithEffect().contains(surface)) {
        wl_resource_post_error(manager,
                               EXT_BACKGROUND_EFFECT_MANAGER_V1_ERROR_BACKGROUND_EFFECT_EXISTS,
                               "the surface already has a background effect object");
        return;
    }
    auto *resource = wl_resource_create(client, &ext_background_effect_surface_v1_interface, 1, id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    try {
        setImplementation(resource, &effectImplementation,
                          std::make_unique<BackgroundEffect>(surface));
    } catch (const std::bad_alloc &) {
        wl_resource_destroy(resource);
        wl_client_post_no_memory(client);
    }
}

const struct ext_background_effect_manager_v1_interface managerImplementation = {
        destroy, getBackgroundEffect};

void bind(wl_client *client, void *, uint32_t, uint32_t id)
{
    auto *resource = wl_resource_create(client, &ext_background_effect_manager_v1_interface, 1, id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &managerImplementation, nullptr, nullptr);
    ext_background_effect_manager_v1_send_capabilities(
            resource, EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR);
}

} // namespace

wl_global *createBackgroundEffectGlobal(wl_display *display)
{
    return wl_global_create(display, &ext_background_effect_manager_v1_interface, 1, nullptr,
                            bind);
}

} // namespace Lingmo::Wayland
