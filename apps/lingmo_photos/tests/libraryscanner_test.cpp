#include "libraryscanner.h"
#include "photostore.h"
#include <base/event_loop.h>
#include <base/file_watcher.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <thread>

namespace {
bool writePng(const std::filesystem::path& path, int width = 8, int height = 8)
{
    GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, false, 8, width, height);
    if (!pixbuf)
        return false;
    gdk_pixbuf_fill(pixbuf, 0x336699ff);
    GError* error = nullptr;
    const bool saved = gdk_pixbuf_save(pixbuf, path.c_str(), "png", &error, nullptr);
    if (error)
        g_error_free(error);
    g_object_unref(pixbuf);
    return saved;
}

// Runs the loop until `done` or the timeout; dispatch() never blocks.
void pump(Lingmo::base::EventLoop& loop, const std::function<bool()>& done,
          std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        loop.dispatch();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
} // namespace

TEST(LibraryScannerTest, IndexesIncrementallyAndWatchesChanges)
{
    using namespace std::chrono_literals;
    const auto dir = std::filesystem::temp_directory_path() / "lingmo-photos-scanner-test";
    const auto db = std::filesystem::temp_directory_path() / "lingmo-photos-scanner-test.db";
    std::filesystem::remove_all(dir);
    std::filesystem::remove(db);
    std::filesystem::create_directories(dir);
    ASSERT_TRUE(writePng(dir / "first.png"));

    Lingmo::base::EventLoop loop;
    Photos::PhotoStore store(db.string());
    Photos::LibraryScanner scanner(store);

    bool done = false;
    scanner.scan(dir.string(), [&done] { done = true; });
    pump(loop, [&done] { return done; }, 10s);
    ASSERT_TRUE(done);
    EXPECT_EQ(store.count(), 1u);
    const auto prints = store.fingerprints();
    ASSERT_EQ(prints.size(), 1u);
    EXPECT_GT(prints.begin()->second.modified, 0);

    // The second scan keeps the indexed file untouched, so nothing is imported.
    size_t imported = 999;
    bool rescanned = false;
    scanner.onFinished = [&imported](size_t count) { imported = count; };
    scanner.scan(dir.string(), [&rescanned] { rescanned = true; });
    pump(loop, [&rescanned] { return rescanned; }, 10s);
    ASSERT_TRUE(rescanned);
    EXPECT_EQ(imported, 0u);
    EXPECT_EQ(store.count(), 1u);

    // inotify reports the new file, which the next scan then indexes.
    std::atomic_bool seen{false};
    auto watch = Lingmo::base::FileWatch::directory(dir.string(), [&seen](const std::string& name) {
        if (name == "second.png")
            seen = true;
    }, &loop);
    ASSERT_TRUE(watch.isActive());
    ASSERT_TRUE(writePng(dir / "second.png", 6, 6));
    pump(loop, [&seen] { return seen.load(); }, 5s);
    EXPECT_TRUE(seen.load());

    bool indexed = false;
    scanner.scan(dir.string(), [&indexed] { indexed = true; });
    pump(loop, [&indexed] { return indexed; }, 10s);
    ASSERT_TRUE(indexed);
    EXPECT_EQ(store.count(), 2u);

    std::filesystem::remove_all(dir);
}
