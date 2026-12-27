// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "font_install.h"

#include "base/i18n.h"

#include <fontconfig/fontconfig.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include <unistd.h>

namespace font {

namespace fs = std::filesystem;

using Lingmo::I18n::tr;

namespace {

// Whether a readable font can be parsed out of `path`.
bool isReadableFont(const std::string& path)
{
    FcPattern* pattern =
        FcFreeTypeQuery(reinterpret_cast<const FcChar8*>(path.c_str()), 0, nullptr, nullptr);
    if (!pattern)
        return false;
    FcChar8* family = nullptr;
    const bool hasFamily =
        FcPatternGetString(pattern, FC_FAMILY, 0, &family) == FcResultMatch && family && *family;
    FcPatternDestroy(pattern);
    return hasFamily;
}

bool sameContents(const fs::path& first, const fs::path& second)
{
    std::error_code error;
    const auto firstSize = fs::file_size(first, error);
    if (error)
        return false;
    const auto secondSize = fs::file_size(second, error);
    if (error || firstSize != secondSize)
        return false;

    std::ifstream a(first, std::ios::binary);
    std::ifstream b(second, std::ios::binary);
    if (!a || !b)
        return false;

    char bufferA[8192];
    char bufferB[8192];
    while (a && b) {
        a.read(bufferA, sizeof(bufferA));
        b.read(bufferB, sizeof(bufferB));
        const std::streamsize readA = a.gcount();
        if (readA != b.gcount() || std::memcmp(bufferA, bufferB, size_t(readA)) != 0)
            return false;
    }
    return a.eof() && b.eof();
}

// A free name beside `requested`, so a different font with the same file name
// does not overwrite the one already installed.
fs::path availableDestination(const fs::path& requested)
{
    if (!fs::exists(requested))
        return requested;
    const fs::path directory = requested.parent_path();
    const std::string stem = requested.stem().string();
    const std::string extension = requested.extension().string();
    for (int index = 1; index < 1000; ++index) {
        const fs::path candidate = directory / (stem + "-" + std::to_string(index) + extension);
        if (!fs::exists(candidate))
            return candidate;
    }
    return {};
}

bool isUnder(const std::string& path, const std::string& directory)
{
    if (directory.empty() || path.size() <= directory.size())
        return false;
    if (path.compare(0, directory.size(), directory) != 0)
        return false;
    return path[directory.size()] == '/';
}

} // namespace

std::string userFontDirectory()
{
    const char* data = std::getenv("XDG_DATA_HOME");
    std::string base = data && *data ? data : std::string(std::getenv("HOME") ? std::getenv("HOME") : "") + "/.local/share";
    return base + "/fonts";
}

InstallResult installForUser(const std::string& path, std::string* error)
{
    if (!isReadableFont(path)) {
        if (error)
            *error = tr("The file is not a font.");
        return InstallResult::Failed;
    }

    const std::string dir = userFontDirectory();
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        if (error)
            *error = tr("The fonts folder cannot be created.");
        return InstallResult::Failed;
    }

    const fs::path source(path);
    const fs::path requested = fs::path(dir) / source.filename();
    if (fs::exists(requested, ec) && !ec) {
        // A byte-identical copy is already there; a different font with the
        // same name gets a free name beside it.
        if (sameContents(source, requested))
            return InstallResult::AlreadyInstalled;
    }

    const fs::path destination = availableDestination(requested);
    if (destination.empty()) {
        if (error)
            *error = tr("The font could not be copied.");
        return InstallResult::Failed;
    }

    // Copy beside the destination and rename it into place, so an interrupted
    // copy leaves no half-installed font behind.
    const fs::path temporary = destination.string() + ".part." + std::to_string(::getpid());
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            if (error)
                *error = tr("The file cannot be read.");
            return InstallResult::Failed;
        }
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            if (error)
                *error = tr("The fonts folder cannot be written.");
            return InstallResult::Failed;
        }
        output << input.rdbuf();
        output.flush();
        // A stream-buffer copy does not set eofbit on the input, so the output
        // state is the one that reports a failed write.
        if (!output) {
            fs::remove(temporary, ec);
            if (error)
                *error = tr("The font could not be copied.");
            return InstallResult::Failed;
        }
    }

    fs::rename(temporary, destination, ec);
    if (ec) {
        fs::remove(temporary, ec);
        if (error)
            *error = tr("The font could not be copied.");
        return InstallResult::Failed;
    }

    // Refresh fontconfig so the new family is visible immediately.
    FcInitReinitialize();
    return InstallResult::Installed;
}

bool removeUserFont(const std::string& path, std::string* error)
{
    std::error_code ec;
    const fs::path canonicalPath = fs::weakly_canonical(path, ec);
    if (ec) {
        if (error)
            *error = tr("The font could not be removed.");
        return false;
    }
    const fs::path canonicalDir = fs::weakly_canonical(userFontDirectory(), ec);
    if (ec || !isUnder(canonicalPath.string(), canonicalDir.string())) {
        if (error)
            *error = tr("Only fonts installed for the user can be removed.");
        return false;
    }

    fs::remove(canonicalPath, ec);
    if (ec) {
        if (error)
            *error = tr("The font could not be removed.");
        return false;
    }
    FcInitReinitialize();
    return true;
}

} // namespace font
