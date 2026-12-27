// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Headless checks of the library's categories, grouping and search, on faces
// made up here so the results do not depend on the fonts installed.

#include "font_file.h"
#include "font_install.h"
#include "font_library.h"

#include <fontconfig/fontconfig.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace font;

static int failures = 0;

static void expect(bool condition, const char* what)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}

// A font the system provides, so the install and file checks do not depend on
// a test fixture.
static std::string systemFontPath(const char* family)
{
    FcPattern* pattern = FcPatternCreate();
    FcPatternAddString(pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>(family));
    FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
    FcDefaultSubstitute(pattern);
    FcResult result;
    FcPattern* match = FcFontMatch(nullptr, pattern, &result);
    FcChar8* file = nullptr;
    std::string path;
    if (match && FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch && file)
        path = reinterpret_cast<const char*>(file);
    if (match)
        FcPatternDestroy(match);
    FcPatternDestroy(pattern);
    return path;
}

static void writeText(const std::filesystem::path& path, const char* text)
{
    std::ofstream file(path, std::ios::binary);
    file << text;
}

int main()
{
    std::vector<LibraryFace> faces;

    LibraryFace regular;
    regular.family = "Alpha Sans";
    regular.style = "Regular";
    regular.path = "/home/user/.local/share/fonts/AlphaSans.ttf";
    regular.user = true;
    regular.monospaced = true;
    regular.weight = 400;
    faces.push_back(regular);

    LibraryFace bold;
    bold.family = "Alpha Sans";
    bold.style = "Bold";
    bold.path = "/usr/share/fonts/AlphaSans-Bold.ttf";
    bold.weight = 700;
    faces.push_back(bold);

    LibraryFace cjk;
    cjk.family = "Beta CJK";
    cjk.style = "Medium";
    cjk.path = "/usr/share/fonts/BetaCJK.ttf";
    cjk.hasCjk = true;
    cjk.weight = 500;
    faces.push_back(cjk);

    LibraryFace variable;
    variable.family = "Gamma";
    variable.style = "Regular";
    variable.path = "/tmp/Gamma.ttf";
    variable.external = true;
    variable.variable = true;
    faces.push_back(variable);

    std::set<std::string> favorites{"Beta CJK"};

    expect(familyCount(faces, Category::All, favorites) == 3, "all families");
    expect(familyCount(faces, Category::Computer, favorites) == 2, "installed for all users");
    expect(familyCount(faces, Category::User, favorites) == 1, "installed for the user");
    expect(familyCount(faces, Category::Favorites, favorites) == 1, "favorites");
    expect(familyCount(faces, Category::Chinese, favorites) == 1, "Chinese families");
    expect(familyCount(faces, Category::Monospaced, favorites) == 1, "monospaced families");
    expect(familyCount(faces, Category::Variable, favorites) == 1, "variable families");

    auto all = groupFamilies(faces, Category::All, favorites, {});
    expect(all.size() == 3, "all groups");
    expect(!all.empty() && all.front().family == "Alpha Sans", "groups are sorted by family");
    expect(all.size() > 1 && all[1].family == "Beta CJK", "second family");
    expect(!all.empty() && all.front().faces.size() == 2, "both faces in a family");

    auto external = groupFamilies(faces, Category::All, favorites, "gamma");
    expect(external.size() == 1, "search finds an external face");
    expect(!external.empty() && external.front().faces.size() == 1, "search keeps the matching face");

    auto styleSearch = groupFamilies(faces, Category::All, favorites, "bold");
    expect(styleSearch.size() == 1, "search matches a style");
    expect(!styleSearch.empty() && styleSearch.front().faces.size() == 1, "only the matching style");

    auto none = groupFamilies(faces, Category::Computer, favorites, "alpha bold");
    expect(none.empty(), "a family and a style must both match the same face");

    auto computer = groupFamilies(faces, Category::Computer, favorites, {});
    expect(computer.size() == 2, "computer excludes the user and external fonts");
    for (const FamilyGroup& group : computer)
        expect(group.family != "Gamma", "external face not in the computer category");

    expect(!displayStyle("Regular").empty(), "a known style has a label");
    expect(displayStyle("Custom Wide Style") == "Custom Wide Style", "unknown styles pass through");

    // The font file backend reads a real face and draws its glyphs.
    const std::string sansPath = systemFontPath("sans-serif");
    const std::string otherPath = systemFontPath("monospace");
    if (!sansPath.empty()) {
        auto file = FontFile::open(sansPath);
        expect(file.has_value(), "a system font opens");
        expect(file && !file->info().family.empty(), "its family is read");
        if (file) {
            auto raster = file->rasterize("Ag", 32);
            expect(raster.has_value(), "a sample line rasterises");
            if (raster) {
                expect(raster->width > 0 && raster->height > 0, "the raster has a size");
                bool inked = false;
                for (uint8_t pixel : raster->pixels)
                    inked = inked || pixel > 0;
                expect(inked, "the raster has glyph pixels");
            }
        }
        expect(!FontFile::open("/dev/null").has_value(), "a non-font file does not open");
    }

    // The install path copies a real font, is idempotent, rejects files that
    // are not fonts, and never deletes a system font.
    const std::filesystem::path temporary =
        std::filesystem::temp_directory_path() / "lingmo-font-viewer-install-test";
    std::filesystem::remove_all(temporary);
    std::filesystem::create_directories(temporary);
    setenv("XDG_DATA_HOME", temporary.c_str(), 1);

    const std::filesystem::path source = temporary / "Sample.ttf";
    if (!sansPath.empty()) {
        std::filesystem::copy_file(sansPath, source, std::filesystem::copy_options::overwrite_existing);
        std::string installError;
        const InstallResult firstInstall = installForUser(source.string(), &installError);
        if (firstInstall != InstallResult::Installed)
            std::fprintf(stderr, "install error: %s\n", installError.c_str());
        expect(firstInstall == InstallResult::Installed, "install copies the font");
        expect(std::filesystem::exists(temporary / "fonts" / "Sample.ttf"),
               "the font lands in the user directory");
        expect(installForUser(source.string()) == InstallResult::AlreadyInstalled,
               "installing the same font again is harmless");

        if (!otherPath.empty() && otherPath != sansPath) {
            // A different font with the same file name must not overwrite the
            // one already installed.
            const std::filesystem::path otherDir = temporary / "other";
            std::filesystem::create_directories(otherDir);
            const std::filesystem::path other = otherDir / "Sample.ttf";
            std::filesystem::copy_file(otherPath, other, std::filesystem::copy_options::overwrite_existing);
            std::string secondError;
            const InstallResult secondInstall = installForUser(other.string(), &secondError);
            if (secondInstall != InstallResult::Installed)
                std::fprintf(stderr, "second install error: %s\n", secondError.c_str());
            expect(secondInstall == InstallResult::Installed,
                   "a second font with the same name installs beside the first");
            expect(std::filesystem::exists(temporary / "fonts" / "Sample-1.ttf"),
                   "the second font gets a free name");
        }

        expect(removeUserFont((temporary / "fonts" / "Sample.ttf").string()), "a user font is removed");
        expect(!std::filesystem::exists(temporary / "fonts" / "Sample.ttf"),
               "the removed file is gone");
        expect(!removeUserFont(sansPath), "a system font cannot be removed");
    }

    const std::filesystem::path invalid = temporary / "Invalid.ttf";
    writeText(invalid, "not a real font");
    expect(installForUser(invalid.string()) == InstallResult::Failed, "a file that is not a font is refused");
    expect(!std::filesystem::exists(temporary / "fonts" / "Invalid.ttf"),
           "a refused file is not copied");

    std::filesystem::remove_all(temporary);

    if (failures)
        return 1;
    std::puts("font library tests passed");
    return 0;
}
