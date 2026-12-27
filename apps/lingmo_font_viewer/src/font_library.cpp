// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "font_library.h"

#include "font_install.h"

#include "base/i18n.h"

#include <fontconfig/fontconfig.h>

#include <algorithm>
#include <cctype>
#include <cstring>

using Lingmo::I18n::tr;
using Lingmo::I18n::trNoop;

namespace font {

namespace {

std::string pathString(FcChar8* value)
{
    return value ? reinterpret_cast<const char*>(value) : std::string();
}

// fontconfig's weight (0..210) as a CSS weight.
int cssWeight(int weight)
{
    if (weight <= 45)
        return 200;
    if (weight <= 55)
        return 300;
    if (weight <= 75)
        return 350;
    if (weight <= 90)
        return 400;
    if (weight <= 110)
        return 500;
    if (weight <= 130)
        return 600;
    if (weight <= 160)
        return 700;
    if (weight <= 190)
        return 800;
    return 900;
}

bool isUnder(const std::string& path, const std::string& directory)
{
    if (directory.empty() || path.size() < directory.size())
        return false;
    if (path.compare(0, directory.size(), directory) != 0)
        return false;
    return path.size() == directory.size() || path[directory.size()] == '/';
}

// The fields the manager needs from a fontconfig pattern.
LibraryFace readFace(FcPattern* pattern)
{
    LibraryFace face;

    FcChar8* family = nullptr;
    if (FcPatternGetString(pattern, FC_FAMILY, 0, &family) == FcResultMatch)
        face.family = pathString(family);

    FcChar8* style = nullptr;
    if (FcPatternGetString(pattern, FC_STYLE, 0, &style) == FcResultMatch)
        face.style = pathString(style);

    FcChar8* file = nullptr;
    if (FcPatternGetString(pattern, FC_FILE, 0, &file) == FcResultMatch)
        face.path = pathString(file);

    int index = 0;
    if (FcPatternGetInteger(pattern, FC_INDEX, 0, &index) == FcResultMatch)
        face.index = index;

    int spacing = FC_PROPORTIONAL;
    if (FcPatternGetInteger(pattern, FC_SPACING, 0, &spacing) == FcResultMatch)
        face.monospaced = spacing != FC_PROPORTIONAL;

    int weight = FC_WEIGHT_REGULAR;
    if (FcPatternGetInteger(pattern, FC_WEIGHT, 0, &weight) != FcResultMatch)
        weight = FC_WEIGHT_REGULAR;
    face.weight = cssWeight(weight);

    FcBool variable = FcFalse;
    if (FcPatternGetBool(pattern, FC_VARIABLE, 0, &variable) == FcResultMatch)
        face.variable = variable == FcTrue;

    FcCharSet* charset = nullptr;
    if (FcPatternGetCharSet(pattern, FC_CHARSET, 0, &charset) == FcResultMatch && charset)
        face.hasCjk = FcCharSetHasChar(charset, 0x4E2D) != FcFalse;

    face.user = isUnder(face.path, userFontDirectory());
    return face;
}

std::string lower(std::string text)
{
    for (char& c : text)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool contains(const std::string& text, const std::string& query)
{
    return lower(text).find(lower(query)) != std::string::npos;
}

bool matchesCategory(const LibraryFace& face, Category category, const std::set<std::string>& favorites)
{
    switch (category) {
    case Category::All:
        return true;
    case Category::Computer:
        return !face.user && !face.external;
    case Category::User:
        return face.user;
    case Category::Favorites:
        return favorites.contains(face.family);
    case Category::Chinese:
        return face.hasCjk;
    case Category::Monospaced:
        return face.monospaced;
    case Category::Variable:
        return face.variable;
    }
    return false;
}

} // namespace

std::vector<LibraryFace> installedFaces()
{
    std::vector<LibraryFace> faces;

    FcConfig* config = FcInitLoadConfigAndFonts();
    if (!config)
        return faces;

    FcPattern* pattern = FcPatternCreate();
    FcObjectSet* objects =
        FcObjectSetBuild(FC_FAMILY, FC_STYLE, FC_FILE, FC_INDEX, FC_SPACING, FC_WEIGHT, FC_VARIABLE, FC_CHARSET,
                         nullptr);
    FcFontSet* set = FcFontList(config, pattern, objects);

    if (set) {
        for (int i = 0; i < set->nfont; ++i) {
            LibraryFace face = readFace(set->fonts[i]);
            if (!face.family.empty())
                faces.push_back(std::move(face));
        }
        FcFontSetDestroy(set);
    }

    if (objects)
        FcObjectSetDestroy(objects);
    FcPatternDestroy(pattern);

    std::sort(faces.begin(), faces.end(), [](const LibraryFace& a, const LibraryFace& b) {
        const std::string familyA = lower(a.family);
        const std::string familyB = lower(b.family);
        if (familyA != familyB)
            return familyA < familyB;
        if (a.weight != b.weight)
            return a.weight < b.weight;
        return lower(a.style) < lower(b.style);
    });

    return faces;
}

std::optional<LibraryFace> faceFromFile(const std::string& path)
{
    FcPattern* pattern = FcFreeTypeQuery(reinterpret_cast<const FcChar8*>(path.c_str()), 0, nullptr, nullptr);
    if (!pattern)
        return std::nullopt;
    LibraryFace face = readFace(pattern);
    FcPatternDestroy(pattern);
    if (face.family.empty())
        return std::nullopt;
    face.external = true;
    // Make the uninstalled file available to this process's font matching, so
    // the preview can render it before it is installed.
    FcConfigAppFontAddFile(nullptr, reinterpret_cast<const FcChar8*>(path.c_str()));
    return face;
}

int familyCount(const std::vector<LibraryFace>& faces, Category category, const std::set<std::string>& favorites)
{
    std::set<std::string> families;
    for (const LibraryFace& face : faces) {
        if (matchesCategory(face, category, favorites))
            families.insert(face.family);
    }
    return int(families.size());
}

std::vector<FamilyGroup> groupFamilies(const std::vector<LibraryFace>& faces, Category category,
                                       const std::set<std::string>& favorites, const std::string& query)
{
    std::vector<FamilyGroup> groups;
    std::vector<size_t> indices;
    for (size_t i = 0; i < faces.size(); ++i) {
        if (matchesCategory(faces[i], category, favorites))
            indices.push_back(i);
    }
    std::sort(indices.begin(), indices.end(), [&faces](size_t a, size_t b) {
        const std::string familyA = lower(faces[a].family);
        const std::string familyB = lower(faces[b].family);
        if (familyA != familyB)
            return familyA < familyB;
        if (faces[a].weight != faces[b].weight)
            return faces[a].weight < faces[b].weight;
        return lower(faces[a].style) < lower(faces[b].style);
    });

    for (size_t index : indices) {
        const LibraryFace& face = faces[index];
        if (groups.empty() || groups.back().family != face.family) {
            FamilyGroup group;
            group.family = face.family;
            groups.push_back(std::move(group));
        }
        groups.back().faces.push_back(index);
    }

    // A style can arrive from several files (duplicated families in a package);
    // list it once.
    for (FamilyGroup& group : groups) {
        std::set<std::string> seen;
        std::vector<size_t> unique;
        for (size_t index : group.faces) {
            if (seen.insert(lower(faces[index].style)).second)
                unique.push_back(index);
        }
        group.faces = std::move(unique);
    }

    if (query.empty())
        return groups;

    std::vector<FamilyGroup> filtered;
    for (FamilyGroup& group : groups) {
        if (contains(group.family, query)) {
            filtered.push_back(std::move(group));
            continue;
        }
        std::vector<size_t> matching;
        for (size_t index : group.faces) {
            if (contains(faces[index].style, query) || contains(displayStyle(faces[index].style), query))
                matching.push_back(index);
        }
        if (!matching.empty()) {
            group.faces = std::move(matching);
            filtered.push_back(std::move(group));
        }
    }
    return filtered;
}

std::string displayStyle(const std::string& style)
{
    if (style.empty())
        return tr("Regular");

    struct Known
    {
        const char* name;
        const char* translated;
    };
    static const Known known[] = {
        {"Regular", trNoop("Regular")},     {"Normal", trNoop("Regular")},
        {"Book", trNoop("Book")},           {"Medium", trNoop("Medium")},
        {"Semibold", trNoop("Semibold")},   {"SemiBold", trNoop("Semibold")},
        {"Demibold", trNoop("Semibold")},   {"Bold", trNoop("Bold")},
        {"Light", trNoop("Light")},         {"Thin", trNoop("Thin")},
        {"ExtraLight", trNoop("ExtraLight")}, {"UltraLight", trNoop("ExtraLight")},
        {"Black", trNoop("Black")},         {"Heavy", trNoop("Heavy")},
        {"ExtraBold", trNoop("ExtraBold")}, {"UltraBold", trNoop("ExtraBold")},
        {"Italic", trNoop("Italic")},       {"Oblique", trNoop("Oblique")},
        {"Bold Italic", trNoop("Bold Italic")},
        {"Medium Italic", trNoop("Medium Italic")},
        {"Light Italic", trNoop("Light Italic")},
    };
    for (const Known& entry : known) {
        if (style == entry.name)
            return tr(entry.translated);
    }
    return style;
}

} // namespace font
