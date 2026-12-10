// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "editengine.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <algorithm>
#include <cctype>
#include <cmath>

namespace Photos {
namespace {
void fail(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
}
}

bool saveEditedCopy(const std::string& source, const std::string& target, const EditParams& params, std::string* error)
{
    GError* loadError = nullptr;
    GdkPixbuf* loaded = gdk_pixbuf_new_from_file(source.c_str(), &loadError);
    if (!loaded) {
        fail(error, loadError && loadError->message ? loadError->message : "Unable to decode image");
        if (loadError)
            g_error_free(loadError);
        return false;
    }

    // Crop first so the colour pass only visits the pixels that are kept.
    GdkPixbuf* working = loaded;
    const double cropW = std::clamp(params.cropW, 0.0, 1.0);
    const double cropH = std::clamp(params.cropH, 0.0, 1.0);
    const double cropX = std::clamp(params.cropX, 0.0, 1.0);
    const double cropY = std::clamp(params.cropY, 0.0, 1.0);
    if (cropW > .001 && cropH > .001 &&
        (cropX > .0005 || cropY > .0005 || cropW < .999 || cropH < .999)) {
        const int fullWidth = gdk_pixbuf_get_width(loaded);
        const int fullHeight = gdk_pixbuf_get_height(loaded);
        const int x = std::clamp(int(std::lround(cropX * fullWidth)), 0, fullWidth - 1);
        const int y = std::clamp(int(std::lround(cropY * fullHeight)), 0, fullHeight - 1);
        const int w = std::clamp(int(std::lround(cropW * fullWidth)), 1, fullWidth - x);
        const int h = std::clamp(int(std::lround(cropH * fullHeight)), 1, fullHeight - y);
        GdkPixbuf* sub = gdk_pixbuf_new_subpixbuf(loaded, x, y, w, h);
        if (!sub) {
            fail(error, "Unable to crop image");
            g_object_unref(loaded);
            return false;
        }
        g_object_unref(loaded); // the sub pixbuf keeps its pixels alive
        working = sub;
    }

    const int width = gdk_pixbuf_get_width(working);
    const int height = gdk_pixbuf_get_height(working);
    const int channels = gdk_pixbuf_get_n_channels(working);
    const int rowStride = gdk_pixbuf_get_rowstride(working);
    guchar* pixels = gdk_pixbuf_get_pixels(working);
    const double contrast = 1.0 + params.contrast;
    const double saturation = 1.0 + params.saturation;
    for (int y = 0; y < height; ++y) {
        guchar* row = pixels + y * rowStride;
        for (int x = 0; x < width; ++x) {
            guchar* pixel = row + x * channels;
            double r = pixel[0] / 255.0;
            double g = pixel[1] / 255.0;
            double b = pixel[2] / 255.0;
            const double luminance = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            r = luminance + (r - luminance) * saturation;
            g = luminance + (g - luminance) * saturation;
            b = luminance + (b - luminance) * saturation;
            r = (r - .5) * contrast + .5 + params.brightness * .35 + params.temperature * .10;
            g = (g - .5) * contrast + .5 + params.brightness * .35;
            b = (b - .5) * contrast + .5 + params.brightness * .35 - params.temperature * .10;
            pixel[0] = static_cast<guchar>(std::clamp(r, 0.0, 1.0) * 255.0 + .5);
            pixel[1] = static_cast<guchar>(std::clamp(g, 0.0, 1.0) * 255.0 + .5);
            pixel[2] = static_cast<guchar>(std::clamp(b, 0.0, 1.0) * 255.0 + .5);
        }
    }

    GdkPixbuf* transformed = working;
    const int normalizedRotation = ((params.rotation % 4) + 4) % 4;
    if (normalizedRotation != 0) {
        transformed = gdk_pixbuf_rotate_simple(working, static_cast<GdkPixbufRotation>(normalizedRotation * 90));
        g_object_unref(working);
        if (!transformed) {
            fail(error, "Unable to rotate image");
            return false;
        }
    }
    if (params.flipped) {
        GdkPixbuf* flipped = gdk_pixbuf_flip(transformed, TRUE);
        g_object_unref(transformed);
        if (!flipped) {
            fail(error, "Unable to flip image");
            return false;
        }
        transformed = flipped;
    }

    const auto extension = target.find_last_of('.');
    std::string format = extension == std::string::npos ? "png" : target.substr(extension + 1);
    std::transform(format.begin(), format.end(), format.begin(), [](unsigned char value) { return char(std::tolower(value)); });
    if (format == "jpg")
        format = "jpeg";
    if (format != "png" && format != "jpeg" && format != "webp")
        format = "png";
    GError* saveError = nullptr;
    const bool saved = gdk_pixbuf_save(transformed, target.c_str(), format.c_str(), &saveError, "quality", "95", nullptr);
    if (!saved)
        fail(error, saveError && saveError->message ? saveError->message : "Unable to save edited copy");
    if (saveError)
        g_error_free(saveError);
    g_object_unref(transformed);
    return saved;
}

} // namespace Photos
