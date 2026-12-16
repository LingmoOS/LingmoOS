// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ext-background-effect-v1-client-protocol.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <thread>
#include <wayland-client.h>
#include <wayland-server-core.h>

#include "compositor/compositor.h"
#include "compositor/surface.h"
#include "scene/scene.h"
#include "shm_test_util.h"
#include "wayland/protocols/ext_background_effect.h"
#include "wayland/protocols/wl_compositor.h"
#include "wayland/protocols/wl_shm.h"

using namespace Lingmo;

namespace {

class BackgroundEffectProtocolTest : public testing::Test
{
protected:
    scene::Scene scene;
    compositor::Compositor compositor {scene.root()};
    wl_display *server = nullptr;
    wl_display *client = nullptr;
    wl_registry *registry = nullptr;
    wl_compositor *clientCompositor = nullptr;
    wl_shm *shm = nullptr;
    ext_background_effect_manager_v1 *manager = nullptr;
    uint32_t capabilities = 0;

    void SetUp() override
    {
        server = wl_display_create();
        ASSERT_TRUE(server);
        ASSERT_TRUE(wayland::createCompositorGlobal(server, &compositor));
        ASSERT_TRUE(wayland::createShmGlobal(server, &compositor));
        ASSERT_TRUE(wayland::createBackgroundEffectGlobal(server));
        int sockets[2];
        ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        ASSERT_TRUE(wl_client_create(server, sockets[0])) << std::strerror(errno);
        client = wl_display_connect_to_fd(sockets[1]);
        ASSERT_TRUE(client);
        registry = wl_display_get_registry(client);
        static const wl_registry_listener listener = {
                [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t) {
                    auto *self = static_cast<BackgroundEffectProtocolTest *>(data);
                    if (std::strcmp(interface, "wl_compositor") == 0) {
                        self->clientCompositor = static_cast<wl_compositor *>(
                                wl_registry_bind(registry, name, &wl_compositor_interface, 4));
                    } else if (std::strcmp(interface, "wl_shm") == 0) {
                        self->shm = static_cast<wl_shm *>(
                                wl_registry_bind(registry, name, &wl_shm_interface, 1));
                    } else if (std::strcmp(interface, "ext_background_effect_manager_v1") == 0) {
                        self->manager = static_cast<ext_background_effect_manager_v1 *>(
                                wl_registry_bind(registry, name, &ext_background_effect_manager_v1_interface, 1));
                        static const ext_background_effect_manager_v1_listener managerListener = {
                                [](void *data, ext_background_effect_manager_v1 *, uint32_t flags) {
                                    static_cast<BackgroundEffectProtocolTest *>(data)->capabilities = flags;
                                }};
                        ext_background_effect_manager_v1_add_listener(self->manager, &managerListener, self);
                    }
                },
                [](void *, wl_registry *, uint32_t) {}};
        wl_registry_add_listener(registry, &listener, this);
        ASSERT_GE(roundtrip(), 0);
        ASSERT_GE(roundtrip(), 0);
        ASSERT_TRUE(manager);
        ASSERT_TRUE(clientCompositor);
        ASSERT_TRUE(shm);
    }

    int roundtrip()
    {
        std::atomic<bool> done = false;
        int result = -1;
        std::thread worker([&] {
            result = wl_display_roundtrip(client);
            done = true;
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (!done && std::chrono::steady_clock::now() < deadline) {
            wl_event_loop_dispatch(wl_display_get_event_loop(server), 1);
            wl_display_flush_clients(server);
        }
        if (!done)
            shutdown(wl_display_get_fd(client), SHUT_RDWR);
        worker.join();
        return result;
    }

    wl_region *region(std::initializer_list<std::array<int32_t, 4>> rects)
    {
        wl_region *result = wl_compositor_create_region(clientCompositor);
        for (const auto &rect : rects)
            wl_region_add(result, rect[0], rect[1], rect[2], rect[3]);
        return result;
    }

    // The surface's content, for the blur to stay within.
    wl_buffer *attach(wl_surface *surface, int width, int height)
    {
        const int fd = testsupport::makeMemfd(width * height * 4);
        EXPECT_GE(fd, 0);
        auto *pool = wl_shm_create_pool(shm, fd, width * height * 4);
        close(fd);
        auto *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4,
                                                 WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
        wl_surface_attach(surface, buffer, 0, 0);
        return buffer;
    }

    void TearDown() override
    {
        if (shm)
            wl_shm_destroy(shm);
        if (manager)
            ext_background_effect_manager_v1_destroy(manager);
        if (clientCompositor)
            wl_compositor_destroy(clientCompositor);
        if (registry)
            wl_registry_destroy(registry);
        if (client)
            wl_display_disconnect(client);
        if (server) {
            wl_display_destroy_clients(server);
            wl_display_destroy(server);
        }
    }
};

TEST_F(BackgroundEffectProtocolTest, AdvertisesBlur)
{
    EXPECT_EQ(capabilities, uint32_t(EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR));
}

TEST_F(BackgroundEffectProtocolTest, BlurRegionFollowsCommitsAndObjectLifetime)
{
    auto *surface = wl_compositor_create_surface(clientCompositor);
    auto *effect = ext_background_effect_manager_v1_get_background_effect(manager, surface);
    wl_buffer *buffer = attach(surface, 200, 100);
    wl_region *rect = region({{{5, 6, 100, 50}}});
    ext_background_effect_surface_v1_set_blur_region(effect, rect);
    wl_region_destroy(rect);
    ASSERT_GE(roundtrip(), 0);
    ASSERT_EQ(compositor.surfaces().size(), 1u);
    auto *model = compositor.surfaces().front();
    // Double-buffered: nothing until the commit.
    EXPECT_TRUE(model->backgroundBlurRect().isEmpty());
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_EQ(model->backgroundBlurRect(), base::Rect(5, 6, 100, 50));
    EXPECT_TRUE(model->backgroundBlurShape().isEmpty());

    // Several rectangles: their bounds, shaped to the region.
    wl_region *two = region({{{0, 0, 10, 10}}, {{20, 0, 10, 10}}});
    ext_background_effect_surface_v1_set_blur_region(effect, two);
    wl_region_destroy(two);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_EQ(model->backgroundBlurRect(), base::Rect(0, 0, 30, 10));
    EXPECT_FALSE(model->backgroundBlurShape().isEmpty());

    // A null region removes the blur.
    ext_background_effect_surface_v1_set_blur_region(effect, nullptr);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_TRUE(model->backgroundBlurRect().isEmpty());

    // Destroying the object removes the blur with the next commit.
    wl_region *again = region({{{0, 0, 40, 40}}});
    ext_background_effect_surface_v1_set_blur_region(effect, again);
    wl_region_destroy(again);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_FALSE(model->backgroundBlurRect().isEmpty());
    ext_background_effect_surface_v1_destroy(effect);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_FALSE(model->backgroundBlurRect().isEmpty());
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_TRUE(model->backgroundBlurRect().isEmpty());

    // The surface can have a new effect object once the old one is gone.
    effect = ext_background_effect_manager_v1_get_background_effect(manager, surface);
    ASSERT_GE(roundtrip(), 0);
    ext_background_effect_surface_v1_destroy(effect);
    wl_surface_destroy(surface);
    wl_buffer_destroy(buffer);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_TRUE(compositor.surfaces().empty());
}

TEST_F(BackgroundEffectProtocolTest, TheBlurStaysWithinTheSurface)
{
    auto *surface = wl_compositor_create_surface(clientCompositor);
    auto *effect = ext_background_effect_manager_v1_get_background_effect(manager, surface);
    wl_region *everything = region({{{-50, -50, 10000, 10000}}});
    ext_background_effect_surface_v1_set_blur_region(effect, everything);
    wl_region_destroy(everything);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    ASSERT_EQ(compositor.surfaces().size(), 1u);
    auto *model = compositor.surfaces().front();
    // No content yet, so nothing to blur behind.
    EXPECT_TRUE(model->backgroundBlurRect().isEmpty());

    wl_buffer *buffer = attach(surface, 200, 100);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_EQ(model->backgroundBlurRect(), base::Rect(0, 0, 200, 100));

    // It follows the content as it changes size, without a new region.
    wl_buffer *smaller = attach(surface, 120, 80);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_EQ(model->backgroundBlurRect(), base::Rect(0, 0, 120, 80));

    // A shaped region is cut to the content too.
    wl_region *two = region({{{0, 0, 10, 10}}, {{100, 0, 500, 10}}});
    ext_background_effect_surface_v1_set_blur_region(effect, two);
    wl_region_destroy(two);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_EQ(model->backgroundBlurRect(), base::Rect(0, 0, 120, 10));
    const ui::RectF shape = model->backgroundBlurShape().boundingRect();
    EXPECT_EQ(ui::toBase(shape).toEnclosingRect(), base::Rect(0, 0, 120, 10));

    // A region wholly outside the content blurs nothing, though its bounds
    // cross the content.
    wl_region *outside = region({{{-20, 0, 10, 50}}, {{130, 0, 10, 50}}});
    ext_background_effect_surface_v1_set_blur_region(effect, outside);
    wl_region_destroy(outside);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_TRUE(model->backgroundBlurRect().isEmpty());
    EXPECT_TRUE(model->backgroundBlurShape().isEmpty());

    // The same region reaches into larger content.
    wl_buffer *larger = attach(surface, 200, 100);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    EXPECT_EQ(model->backgroundBlurRect(), base::Rect(130, 0, 10, 50));

    ext_background_effect_surface_v1_destroy(effect);
    wl_surface_destroy(surface);
    wl_buffer_destroy(buffer);
    wl_buffer_destroy(smaller);
    wl_buffer_destroy(larger);
    ASSERT_GE(roundtrip(), 0);
}

TEST_F(BackgroundEffectProtocolTest, ARegionOfManyRectanglesBlursBehindItsBounds)
{
    auto *surface = wl_compositor_create_surface(clientCompositor);
    auto *effect = ext_background_effect_manager_v1_get_background_effect(manager, surface);
    wl_buffer *buffer = attach(surface, 1000, 10);
    wl_region *many = wl_compositor_create_region(clientCompositor);
    for (int i = 0; i < 300; ++i)
        wl_region_add(many, i * 3, 0, 1, 10);
    ext_background_effect_surface_v1_set_blur_region(effect, many);
    wl_region_destroy(many);
    wl_surface_commit(surface);
    ASSERT_GE(roundtrip(), 0);
    auto *model = compositor.surfaces().front();
    EXPECT_EQ(model->backgroundBlurRect(), base::Rect(0, 0, 898, 10));
    EXPECT_TRUE(model->backgroundBlurShape().isEmpty());

    ext_background_effect_surface_v1_destroy(effect);
    wl_surface_destroy(surface);
    wl_buffer_destroy(buffer);
    ASSERT_GE(roundtrip(), 0);
}

TEST_F(BackgroundEffectProtocolTest, ASecondEffectObjectIsAnError)
{
    auto *surface = wl_compositor_create_surface(clientCompositor);
    ext_background_effect_manager_v1_get_background_effect(manager, surface);
    ext_background_effect_manager_v1_get_background_effect(manager, surface);
    roundtrip();
    EXPECT_EQ(wl_display_get_error(client), EPROTO);
    const wl_interface *interface = nullptr;
    EXPECT_EQ(wl_display_get_protocol_error(client, &interface, nullptr),
              uint32_t(EXT_BACKGROUND_EFFECT_MANAGER_V1_ERROR_BACKGROUND_EFFECT_EXISTS));
    EXPECT_EQ(interface, &ext_background_effect_manager_v1_interface);
}

TEST_F(BackgroundEffectProtocolTest, UsingTheEffectAfterTheSurfaceIsGoneIsAnError)
{
    auto *surface = wl_compositor_create_surface(clientCompositor);
    auto *effect = ext_background_effect_manager_v1_get_background_effect(manager, surface);
    ASSERT_GE(roundtrip(), 0);
    wl_surface_destroy(surface);
    ASSERT_GE(roundtrip(), 0);
    ext_background_effect_surface_v1_set_blur_region(effect, nullptr);
    roundtrip();
    EXPECT_EQ(wl_display_get_error(client), EPROTO);
    const wl_interface *interface = nullptr;
    EXPECT_EQ(wl_display_get_protocol_error(client, &interface, nullptr),
              uint32_t(EXT_BACKGROUND_EFFECT_SURFACE_V1_ERROR_SURFACE_DESTROYED));
    EXPECT_EQ(interface, &ext_background_effect_surface_v1_interface);
}

} // namespace
