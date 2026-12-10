// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "photostore.h"
#include <base/signal.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Photos {
class LibraryScanner {
public:
    explicit LibraryScanner(PhotoStore& store);
    ~LibraryScanner();

    // The folders indexed by the library, kept in photos-library.conf;
    // the user's Pictures folder when nothing was chosen yet.
    std::vector<std::string> roots() const { return m_roots; }
    // Adds an existing folder; false when it is missing or already indexed.
    bool addRoot(const std::string& path);
    // Drops a folder and its photos from the library.
    void removeRoot(const std::string& path);

    // Scans every library root, skipping files that did not change since the
    // last scan.
    void scanAll(std::function<void()> done = {});
    void scan(std::string root, std::function<void()> done = {});
    void scan(std::vector<std::string> roots, std::function<void()> done = {});
    void cancel();
    bool isScanning() const { return m_scanning.load(); }

    base::Signal<> changed;

    // Files examined out of the total, called on the UI loop; a zero total
    // means the folders are still being listed.
    std::function<void(size_t, size_t)> onProgress;
    // Files added or updated by the last scan, called on the UI loop.
    std::function<void(size_t)> onFinished;

private:
    void start(std::vector<std::string> roots, bool prune, std::function<void()> done);
    void persistRoots() const;
    PhotoStore& m_store;
    std::vector<std::string> m_roots;
    std::shared_ptr<std::atomic_bool> m_cancelled = std::make_shared<std::atomic_bool>(false);
    std::atomic_bool m_scanning{false};
};
} // namespace Photos
