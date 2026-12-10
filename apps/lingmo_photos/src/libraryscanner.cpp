// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "libraryscanner.h"
#include <base/event_loop.h>
#include <base/paths.h>
#include <base/settings.h>
#include <base/thread_pool.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_set>

namespace Photos {
namespace {
std::string captureDate(const std::filesystem::file_time_type& stamp)
{
    const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(stamp - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t value = std::chrono::system_clock::to_time_t(system);
    std::tm local{};
    localtime_r(&value, &local);
    std::ostringstream result;
    result << std::put_time(&local, "%Y-%m-%d");
    return result.str();
}
int64_t modifiedSeconds(const std::filesystem::file_time_type& stamp)
{
    const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(stamp - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(system.time_since_epoch()).count();
}
std::string normalizeRoot(std::string root)
{
    if (root.empty())
        return root;
    std::error_code error;
    const auto absolute = std::filesystem::absolute(root, error);
    if (!error)
        root = absolute.lexically_normal().string();
    while (root.size() > 1 && root.back() == '/')
        root.pop_back();
    return root;
}
std::vector<std::string> defaultRoots()
{
    std::vector<std::string> roots;
    const auto pictures = normalizeRoot(base::paths::userDirectory(base::paths::UserDirectory::Pictures));
    if (!pictures.empty())
        roots.push_back(pictures);
    return roots;
}
bool supported(const std::filesystem::path& path) {
    static const std::vector<std::string> formats = {".jpg", ".jpeg", ".png", ".webp", ".avif", ".gif", ".bmp", ".tif", ".tiff", ".heic", ".heif", ".svg"};
    const auto ext = path.extension().string();
    auto lower = ext;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char value) { return char(std::tolower(value)); });
    return std::find(formats.begin(), formats.end(), lower) != formats.end();
}
uint32_t little32(const std::array<unsigned char, 32>& bytes, size_t offset)
{
    return uint32_t(bytes[offset]) | (uint32_t(bytes[offset + 1]) << 8) | (uint32_t(bytes[offset + 2]) << 16) | (uint32_t(bytes[offset + 3]) << 24);
}
uint32_t big32(const std::array<unsigned char, 32>& bytes, size_t offset)
{
    return (uint32_t(bytes[offset]) << 24) | (uint32_t(bytes[offset + 1]) << 16) | (uint32_t(bytes[offset + 2]) << 8) | uint32_t(bytes[offset + 3]);
}
std::pair<int, int> dimensions(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    std::array<unsigned char, 32> header{};
    input.read(reinterpret_cast<char*>(header.data()), header.size());
    if (!input)
        return {};
    if (header[0] == 0x89 && header[1] == 'P' && header[2] == 'N' && header[3] == 'G')
        return {int(big32(header, 16)), int(big32(header, 20))};
    if ((header[0] == 'G' && header[1] == 'I' && header[2] == 'F') || (header[0] == 'B' && header[1] == 'M'))
        return header[0] == 'G' ? std::pair<int, int>{int(header[6] | (header[7] << 8)), int(header[8] | (header[9] << 8))} : std::pair<int, int>{int(little32(header, 18)), int(little32(header, 22))};
    if (header[0] == 'R' && header[1] == 'I' && header[2] == 'F' && header[8] == 'W' && header[9] == 'E' && header[10] == 'B' && header[11] == 'P' && header[12] == 'V' && header[13] == 'P' && header[14] == '8' && header[15] == 'X')
        return {1 + int(header[24] | (header[25] << 8) | (header[26] << 16)), 1 + int(header[27] | (header[28] << 8) | (header[29] << 16))};
    if (header[0] != 0xFF || header[1] != 0xD8)
        return {};
    input.clear(); input.seekg(2);
    while (input) {
        unsigned char markerStart = 0, marker = 0; input.read(reinterpret_cast<char*>(&markerStart), 1); if (!input) break; if (markerStart != 0xFF) continue; do input.read(reinterpret_cast<char*>(&marker), 1); while (input && marker == 0xFF); if (!input || marker == 0xD9 || marker == 0xDA) break; unsigned char lengthBytes[2]{}; input.read(reinterpret_cast<char*>(lengthBytes), 2); const uint16_t length = uint16_t(lengthBytes[0] << 8 | lengthBytes[1]); if (length < 2) break; if ((marker >= 0xC0 && marker <= 0xC3) || (marker >= 0xC5 && marker <= 0xC7) || (marker >= 0xC9 && marker <= 0xCB) || (marker >= 0xCD && marker <= 0xCF)) { unsigned char sof[5]{}; input.read(reinterpret_cast<char*>(sof), 5); return {int(sof[3] << 8 | sof[4]), int(sof[1] << 8 | sof[2])}; } input.seekg(length - 2, std::ios::cur);
    }
    return {};
}
} // namespace

LibraryScanner::LibraryScanner(PhotoStore& store)
    : m_store(store)
{
    base::Settings settings(base::paths::lingmoConfig("photos-library"));
    if (settings.contains("Library/roots"))
        m_roots = settings.stringListValue("Library/roots", {});
    else
        m_roots = defaultRoots();
    for (auto& root : m_roots)
        root = normalizeRoot(root);
    std::erase_if(m_roots, [](const std::string& root) { return root.empty(); });
}

LibraryScanner::~LibraryScanner() { cancel(); }

void LibraryScanner::persistRoots() const
{
    base::Settings settings(base::paths::lingmoConfig("photos-library"));
    settings.setValue("Library/roots", m_roots);
    settings.sync();
}

bool LibraryScanner::addRoot(const std::string& path)
{
    std::error_code error;
    if (!std::filesystem::is_directory(path, error))
        return false;
    const std::string root = normalizeRoot(path);
    if (root.empty() || std::find(m_roots.begin(), m_roots.end(), root) != m_roots.end())
        return false;
    m_roots.push_back(root);
    persistRoots();
    return true;
}

void LibraryScanner::removeRoot(const std::string& path)
{
    const std::string root = normalizeRoot(path);
    const auto found = std::find(m_roots.begin(), m_roots.end(), root);
    if (found == m_roots.end())
        return;
    m_roots.erase(found);
    persistRoots();
    m_store.removeUnder(root);
}

void LibraryScanner::cancel() { m_cancelled->store(true); }

void LibraryScanner::scanAll(std::function<void()> done) { scan(m_roots, std::move(done)); }

void LibraryScanner::scan(std::string root, std::function<void()> done)
{
    scan(std::vector<std::string>{std::move(root)}, std::move(done));
}

void LibraryScanner::scan(std::vector<std::string> roots, std::function<void()> done)
{
    start(std::move(roots), true, std::move(done));
}

void LibraryScanner::start(std::vector<std::string> roots, bool prune, std::function<void()> done)
{
    cancel();
    m_cancelled = std::make_shared<std::atomic_bool>(false);
    auto cancelled = m_cancelled;
    m_scanning.store(true);
    auto loop = base::EventLoop::current()->handle();
    std::vector<std::string> valid;
    for (auto& root : roots) {
        root = normalizeRoot(root);
        std::error_code error;
        if (!std::filesystem::is_directory(root, error))
            continue;
        if (std::find(valid.begin(), valid.end(), root) == valid.end())
            valid.push_back(std::move(root));
    }
    auto fingerprints = std::make_shared<std::unordered_map<std::string, FileFingerprint>>(m_store.fingerprints());
    auto progress = onProgress;
    auto finished = onFinished;
    base::ThreadPool::global().post([this, roots = std::move(valid), prune, done = std::move(done), cancelled, loop,
                                     fingerprints, progress, finished] {
        const auto report = [loop, progress](size_t scanned, size_t total) {
            if (!progress)
                return;
            loop.post([progress, scanned, total] { progress(scanned, total); });
        };
        report(0, 0);
        std::vector<std::string> files;
        try {
            for (const auto& root : roots) {
                for (const auto& entry : std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied)) {
                    if (cancelled->load())
                        return;
                    if (!entry.is_regular_file() || !supported(entry.path()))
                        continue;
                    files.push_back(entry.path().string());
                }
            }
        } catch (...) {
        }
        // Overlapping roots may list a file twice.
        std::unordered_set<std::string> seen;
        std::vector<std::string> ordered;
        ordered.reserve(files.size());
        for (auto& file : files)
            if (seen.insert(file).second)
                ordered.push_back(std::move(file));
        const size_t total = ordered.size();
        report(0, total);
        std::vector<Photo> found;
        size_t scanned = 0;
        size_t reported = 0;
        for (const auto& path : ordered) {
            if (cancelled->load())
                return;
            ++scanned;
            const std::filesystem::path file(path);
            std::error_code error;
            const auto bytes = std::filesystem::file_size(file, error);
            if (error)
                continue;
            const auto stamp = std::filesystem::last_write_time(file, error);
            if (error)
                continue;
            const int64_t modified = modifiedSeconds(stamp);
            const auto known = fingerprints->find(path);
            if (known != fingerprints->end() && known->second.bytes == int64_t(bytes) && known->second.modified == modified) {
                // Same file as last time: skip the metadata parse.
            } else {
                Photo photo;
                photo.path = path;
                photo.name = file.filename().string();
                photo.folder = file.parent_path().string();
                photo.format = file.extension().string();
                photo.bytes = static_cast<int64_t>(bytes);
                photo.modified = modified;
                const auto [width, height] = dimensions(file);
                photo.width = width;
                photo.height = height;
                photo.captured = captureDate(stamp);
                found.push_back(std::move(photo));
            }
            if (scanned - reported >= 25) {
                report(scanned, total);
                reported = scanned;
            }
        }
        report(total, total);
        loop.post([this, prune, roots, keep = std::move(seen), found = std::move(found), done = std::move(done), finished] {
            for (const auto& photo : found)
                m_store.upsert(photo);
            if (prune)
                m_store.prune(roots, keep);
            m_scanning.store(false);
            changed();
            if (finished)
                finished(found.size());
            if (done)
                done();
        });
    });
}
} // namespace Photos
