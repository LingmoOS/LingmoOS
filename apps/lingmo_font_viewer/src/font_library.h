// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The font library: the system's installed fonts, enumerated through
// fontconfig as families with their faces. The manager's sidebar filters the
// families and its middle column groups them; the preview panel shows the
// selected face. Kept UI-free so it can be enumerated on a worker thread and
// unit tested.

#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace font {

// One face of an installed family.
struct LibraryFace
{
    std::string family;   // the family name
    std::string style;    // the style / subfamily name
    std::string path;     // the file the face lives in
    long index = 0;       // the face's place in a collection
    bool user = false;    // installed for the current user
    bool external = false; // opened from a path that fontconfig does not know
    bool monospaced = false;
    bool variable = false;
    bool hasCjk = false;
    int weight = 400;     // CSS weight, from fontconfig's
};

// The sidebar's destinations.
enum class Category {
    All,
    Computer,
    User,
    Favorites,
    Chinese,
    Monospaced,
    Variable,
};

// A family in the middle column, with the indices of its faces in the
// library vector.
struct FamilyGroup
{
    std::string family;
    std::vector<size_t> faces;
};

// The installed faces, ordered by family and then style.
std::vector<LibraryFace> installedFaces();

// A face fontconfig does not list, such as a file opened from disk.
std::optional<LibraryFace> faceFromFile(const std::string& path);

// Unique families that have at least one face in `category`. Favorites come
// from the persisted set.
int familyCount(const std::vector<LibraryFace>& faces, Category category, const std::set<std::string>& favorites);

// The families in `category` whose name or a face's style contains `query`,
// case-insensitively. An empty query matches every family in the category.
std::vector<FamilyGroup> groupFamilies(const std::vector<LibraryFace>& faces, Category category,
                                       const std::set<std::string>& favorites, const std::string& query);

// The style as the manager shows it ("Regular" in English, "常规体" in
// Chinese), leaving names it does not know as fontconfig gives them.
std::string displayStyle(const std::string& style);

} // namespace font
