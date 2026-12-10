// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace Photos {

// Camera / lens / shot metadata extracted from EXIF or video container.
struct PhotoMetadata {
    std::optional<std::string> camera;          // e.g. "iPhone 15 Pro"
    std::optional<std::string> lens;             // e.g. "24mm f/1.8"
    std::optional<std::string> timestamp;        // original capture time "2026-04-12T18:32:15"
    std::optional<double>      aperture;         // f-number, e.g. 1.8
    std::optional<double>      shutterSpeed;     // seconds, e.g. 0.004
    std::optional<int>         iso;              // e.g. 100
    std::optional<double>      focalLength;      // mm, e.g. 5.7
    std::optional<std::string> flash;            // "On", "Off", "Auto"
    std::optional<double>      gpsLatitude;      // degrees
    std::optional<double>      gpsLongitude;     // degrees
    std::optional<std::string> gpsDatestamp;
    std::optional<int>         orientation;      // EXIF orientation tag (1-8)
    std::optional<std::string> make;
    std::optional<std::string> model;
    std::optional<std::string> software;
    std::optional<std::string> copyright;
    std::optional<std::string> artist;
    std::optional<std::string> title;
    std::optional<std::string> description;
};

// Reads metadata from any image Pillow can decode; returns std::nullopt
// when Pillow or Python is unavailable or the file cannot be opened.
std::optional<PhotoMetadata> readPhotoMetadata(const std::string& path);

// True when python3 with Pillow is present. The result is cached, so this is
// cheap to call before every read; the info panel uses it to tell "no EXIF in
// this file" apart from "metadata support is not installed".
bool isMetadataReaderAvailable();

// Synchronous subprocess call to a bundled python script using Pillow.
// Separated so tests can exercise the same code path.
std::optional<PhotoMetadata> parseMetadataJson(const std::string& json);

} // namespace Photos
