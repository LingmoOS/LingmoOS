// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "editengine.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {

std::string writeTestImage(int width, int height)
{
    GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, width, height);
    gdk_pixbuf_fill(pixbuf, 0x336699ff);
    const auto path = (std::filesystem::temp_directory_path() / "lingmo-photos-edit-source.png").string();
    GError* error = nullptr;
    const bool saved = gdk_pixbuf_save(pixbuf, path.c_str(), "png", &error, nullptr);
    if (error)
        g_error_free(error);
    g_object_unref(pixbuf);
    return saved ? path : std::string();
}

} // namespace

TEST(EditEngineTest, CropKeepsOnlyTheRequestedRegion)
{
    const std::string source = writeTestImage(100, 80);
    ASSERT_FALSE(source.empty());
    const auto target = (std::filesystem::temp_directory_path() / "lingmo-photos-edit-cropped.png").string();

    Photos::EditParams params;
    params.cropX = .25;
    params.cropY = .25;
    params.cropW = .5;
    params.cropH = .5;
    std::string error;
    ASSERT_TRUE(Photos::saveEditedCopy(source, target, params, &error)) << error;

    GError* loadError = nullptr;
    GdkPixbuf* result = gdk_pixbuf_new_from_file(target.c_str(), &loadError);
    if (loadError)
        g_error_free(loadError);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(gdk_pixbuf_get_width(result), 50);
    EXPECT_EQ(gdk_pixbuf_get_height(result), 40);
    g_object_unref(result);

    std::error_code ignored;
    std::filesystem::remove(source, ignored);
    std::filesystem::remove(target, ignored);
}

TEST(EditEngineTest, RotationSwapsTheDimensions)
{
    const std::string source = writeTestImage(100, 80);
    ASSERT_FALSE(source.empty());
    const auto target = (std::filesystem::temp_directory_path() / "lingmo-photos-edit-rotated.png").string();

    Photos::EditParams params;
    params.rotation = 1;
    std::string error;
    ASSERT_TRUE(Photos::saveEditedCopy(source, target, params, &error)) << error;

    GError* loadError = nullptr;
    GdkPixbuf* result = gdk_pixbuf_new_from_file(target.c_str(), &loadError);
    if (loadError)
        g_error_free(loadError);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(gdk_pixbuf_get_width(result), 80);
    EXPECT_EQ(gdk_pixbuf_get_height(result), 100);
    g_object_unref(result);

    std::error_code ignored;
    std::filesystem::remove(source, ignored);
    std::filesystem::remove(target, ignored);
}
