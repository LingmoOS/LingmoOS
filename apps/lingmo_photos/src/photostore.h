// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Photos {

struct Photo {
    int64_t id = 0;
    std::string path;
    std::string name;
    std::string folder;
    std::string captured;
    std::string format;
    int width = 0;
    int height = 0;
    int64_t bytes = 0;
    bool favorite = false;
    bool trashed = false;
    // File modification time, in seconds since the epoch; guards incremental scans.
    int64_t modified = 0;
};
struct Album { int64_t id = 0; std::string name; bool favorite = false; };
// What an indexed file looked like when it was scanned last.
struct FileFingerprint { int64_t bytes = 0; int64_t modified = 0; };

class PhotoStore {
public:
    explicit PhotoStore(std::string path = {});
    ~PhotoStore();
    PhotoStore(const PhotoStore&) = delete;
    PhotoStore& operator=(const PhotoStore&) = delete;

    void upsert(const Photo& photo);
    // Moves an indexed file to a new path, keeping its id, favorites and
    // album membership. False when the new path collides with another row.
    bool renamePhoto(int64_t id, const std::string& path, int64_t bytes, int64_t modified);
    std::optional<Photo> photoByPath(const std::string& path) const;
    // Indexed files and their last known size and modification time.
    std::unordered_map<std::string, FileFingerprint> fingerprints() const;
    // Drops rows under the roots whose file is no longer there.
    void prune(const std::vector<std::string>& roots, const std::unordered_set<std::string>& keep);
    // Drops every row under a removed root.
    void removeUnder(const std::string& root);
    std::vector<Photo> photos(bool favorites = false, bool trash = false) const;
    std::vector<Photo> search(const std::string& query) const;
    void setFavorite(int64_t id, bool favorite);
    void setTrashed(int64_t id, bool trashed);
    void purge(int64_t id);
    std::vector<Photo> folder(const std::string& path) const;
    std::vector<Album> albums() const;
    int64_t createAlbum(const std::string& name);
    void renameAlbum(int64_t id, const std::string& name);
    void deleteAlbum(int64_t id);
    std::vector<Photo> albumPhotos(int64_t id) const;
    void addToAlbum(int64_t albumId, int64_t photoId);
    void removeFromAlbum(int64_t albumId, int64_t photoId);
    size_t count(bool trash = false) const;

private:
    struct Private;
    Private* m_private;
};

} // namespace Photos
