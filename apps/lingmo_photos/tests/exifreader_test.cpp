// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "exifreader.h"
#include <gtest/gtest.h>

TEST(ExifReaderTest, RejectsEmptyInput) {
    EXPECT_FALSE(Photos::parseMetadataJson("").has_value());
    EXPECT_FALSE(Photos::parseMetadataJson("{}").has_value());
}

TEST(ExifReaderTest, ParsesCameraLensAndShot) {
    const auto meta = Photos::parseMetadataJson(
        R"({"Make":"Apple","Model":"iPhone 15","LensModel":"24mm f/1.8",)"
        R"("FNumber":1.8,"ExposureTime":0.004,"ISOSpeedRatings":100,)"
        R"("FocalLength":5.7,"Flash":16,"Orientation":1,)"
        R"("DateTimeOriginal":"2026:04:12 18:32:15"})");
    ASSERT_TRUE(meta.has_value());
    ASSERT_TRUE(meta->camera.has_value());
    EXPECT_EQ(*meta->camera, "Apple iPhone 15");
    ASSERT_TRUE(meta->lens.has_value());
    EXPECT_EQ(*meta->lens, "24mm f/1.8");
    ASSERT_TRUE(meta->aperture.has_value());
    EXPECT_DOUBLE_EQ(*meta->aperture, 1.8);
    ASSERT_TRUE(meta->shutterSpeed.has_value());
    EXPECT_DOUBLE_EQ(*meta->shutterSpeed, 0.004);
    ASSERT_TRUE(meta->iso.has_value());
    EXPECT_EQ(*meta->iso, 100);
    ASSERT_TRUE(meta->focalLength.has_value());
    EXPECT_DOUBLE_EQ(*meta->focalLength, 5.7);
    ASSERT_TRUE(meta->flash.has_value());
    EXPECT_EQ(*meta->flash, "Off");
    ASSERT_TRUE(meta->orientation.has_value());
    EXPECT_EQ(*meta->orientation, 1);
    ASSERT_TRUE(meta->timestamp.has_value());
    EXPECT_EQ(*meta->timestamp, "2026:04:12 18:32:15");
}

TEST(ExifReaderTest, ParsesRationalValues) {
    const auto meta = Photos::parseMetadataJson(
        R"({"FNumber":"18/10","ExposureTime":"1/250","FocalLength":"57/10"})");
    ASSERT_TRUE(meta.has_value());
    ASSERT_TRUE(meta->aperture.has_value());
    EXPECT_DOUBLE_EQ(*meta->aperture, 1.8);
    ASSERT_TRUE(meta->shutterSpeed.has_value());
    EXPECT_DOUBLE_EQ(*meta->shutterSpeed, 0.004);
    ASSERT_TRUE(meta->focalLength.has_value());
    EXPECT_DOUBLE_EQ(*meta->focalLength, 5.7);
}

TEST(ExifReaderTest, ParsesGpsCoordinates) {
    const auto meta = Photos::parseMetadataJson(
        R"({"GPSLatitude":"25, 43, 12.0","GPSLatitudeRef":"N",)"
        R"("GPSLongitude":"80, 12, 36.0","GPSLongitudeRef":"W"})");
    ASSERT_TRUE(meta.has_value());
    ASSERT_TRUE(meta->gpsLatitude.has_value());
    EXPECT_NEAR(*meta->gpsLatitude, 25.72, 0.001);
    ASSERT_TRUE(meta->gpsLongitude.has_value());
    EXPECT_NEAR(*meta->gpsLongitude, -80.21, 0.001);
}

TEST(ExifReaderTest, MapsFlashValues) {
    const auto on = Photos::parseMetadataJson(R"({"Flash":1})");
    ASSERT_TRUE(on.has_value());
    EXPECT_EQ(on->flash.value_or(""), "On");

    const auto autoFlash = Photos::parseMetadataJson(R"({"Flash":24})");
    ASSERT_TRUE(autoFlash.has_value());
    EXPECT_EQ(autoFlash->flash.value_or(""), "Auto");

    const auto off = Photos::parseMetadataJson(R"({"Flash":0})");
    ASSERT_TRUE(off.has_value());
    EXPECT_EQ(off->flash.value_or(""), "Off");
}
