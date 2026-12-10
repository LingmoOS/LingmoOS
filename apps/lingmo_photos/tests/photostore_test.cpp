#include "photostore.h"
#include "editengine.h"
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtest/gtest.h>
#include <filesystem>
TEST(PhotoStoreTest, PersistsAndFiltersPhotos) { const auto path = std::filesystem::temp_directory_path() / "lingmo-photos-test.db"; Photos::PhotoStore store(path.string()); Photos::Photo photo; photo.path = "/tmp/photo.jpg"; photo.name = "photo.jpg"; photo.folder = "/tmp"; photo.captured = "2026-11-21"; photo.format = ".jpg"; store.upsert(photo); EXPECT_EQ(store.count(), 1u); EXPECT_EQ(store.search("photo").size(), 1u); const auto stored = store.photoByPath(photo.path); ASSERT_TRUE(stored); EXPECT_EQ(stored->name, photo.name); store.setFavorite(1, true); EXPECT_EQ(store.photos(true).size(), 1u); }

TEST(PhotoStoreTest, ManagesAlbumsAndMembership) {
    const auto path = std::filesystem::temp_directory_path() / "lingmo-photos-albums-test.db";
    std::filesystem::remove(path);
    Photos::PhotoStore store(path.string());
    Photos::Photo photo;
    photo.path = "/tmp/album-photo.jpg";
    photo.name = "album-photo.jpg";
    photo.folder = "/tmp";
    photo.captured = "2026-11-21";
    photo.format = ".jpg";
    store.upsert(photo);
    const auto id = store.createAlbum("Trips");
    ASSERT_GT(id, 0);
    store.addToAlbum(id, 1);
    store.addToAlbum(id, 1);
    ASSERT_EQ(store.albumPhotos(id).size(), 1u);
    store.removeFromAlbum(id, 1);
    EXPECT_TRUE(store.albumPhotos(id).empty());
    store.addToAlbum(id, 1);
    store.renameAlbum(id, "Edited Trips");
    ASSERT_EQ(store.albums().front().name, "Edited Trips");
    store.deleteAlbum(id);
    EXPECT_TRUE(store.albums().empty());
    const auto replacement = store.createAlbum("Replacement");
    ASSERT_GT(replacement, 0);
    EXPECT_TRUE(store.albumPhotos(replacement).empty());
}

TEST(PhotoStoreTest, TracksFingerprintsAndPrunes) {
    const auto path = std::filesystem::temp_directory_path() / "lingmo-photos-fingerprint-test.db";
    std::filesystem::remove(path);
    Photos::PhotoStore store(path.string());
    Photos::Photo photo;
    photo.path = "/tmp/library/a.jpg";
    photo.name = "a.jpg";
    photo.folder = "/tmp/library";
    photo.captured = "2026-12-01";
    photo.format = ".jpg";
    photo.bytes = 42;
    photo.modified = 1234;
    store.upsert(photo);
    const auto prints = store.fingerprints();
    ASSERT_EQ(prints.size(), 1u);
    ASSERT_TRUE(prints.contains(photo.path));
    EXPECT_EQ(prints.at(photo.path).bytes, 42);
    EXPECT_EQ(prints.at(photo.path).modified, 1234);
    // A file still on disk survives; the missing one is pruned.
    store.prune({"/tmp/library"}, {photo.path});
    EXPECT_EQ(store.count(), 1u);
    store.prune({"/tmp/library"}, {});
    EXPECT_EQ(store.count(), 0u);
    // Removing a root drops everything indexed under it.
    store.upsert(photo);
    store.removeUnder("/tmp/library");
    EXPECT_EQ(store.count(), 0u);
    EXPECT_TRUE(store.fingerprints().empty());
}

TEST(PhotoStoreTest, RenamesKeepingIdentityAndAlbums) {
    const auto path = std::filesystem::temp_directory_path() / "lingmo-photos-rename-test.db";
    std::filesystem::remove(path);
    Photos::PhotoStore store(path.string());
    Photos::Photo photo;
    photo.path = "/tmp/library/a.jpg";
    photo.name = "a.jpg";
    photo.folder = "/tmp/library";
    photo.captured = "2026-12-01";
    photo.format = ".jpg";
    store.upsert(photo);
    const auto stored = store.photoByPath(photo.path);
    ASSERT_TRUE(stored);
    const int64_t id = stored->id;
    const auto album = store.createAlbum("Trips");
    store.addToAlbum(album, id);
    ASSERT_TRUE(store.renamePhoto(id, "/tmp/library/b.jpg", 128, 9999));
    const auto renamed = store.photoByPath("/tmp/library/b.jpg");
    ASSERT_TRUE(renamed);
    EXPECT_EQ(renamed->id, id);
    EXPECT_EQ(renamed->name, "b.jpg");
    EXPECT_EQ(renamed->folder, "/tmp/library");
    EXPECT_EQ(renamed->bytes, 128);
    EXPECT_FALSE(store.photoByPath("/tmp/library/a.jpg").has_value());
    ASSERT_EQ(store.albumPhotos(album).size(), 1u);
    EXPECT_EQ(store.albumPhotos(album).front().path, "/tmp/library/b.jpg");
    // A path already indexed cannot be taken over.
    Photos::Photo other = photo;
    other.path = "/tmp/library/c.jpg";
    other.name = "c.jpg";
    store.upsert(other);
    EXPECT_FALSE(store.renamePhoto(id, other.path, 1, 1));
    EXPECT_EQ(store.photoByPath("/tmp/library/b.jpg")->id, id);
}

TEST(PhotoStoreTest, SavesEditedCopy) {
    const auto source = std::filesystem::temp_directory_path() / "lingmo-photos-edit-source.png";
    const auto target = std::filesystem::temp_directory_path() / "lingmo-photos-edit-copy.png";
    GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, false, 8, 4, 2);
    ASSERT_NE(pixbuf, nullptr);
    gdk_pixbuf_fill(pixbuf, 0x204060ff);
    GError* saveError = nullptr;
    ASSERT_TRUE(gdk_pixbuf_save(pixbuf, source.c_str(), "png", &saveError, nullptr));
    if (saveError)
        g_error_free(saveError);
    g_object_unref(pixbuf);
    Photos::EditParams params;
    params.brightness = .25;
    params.rotation = 1;
    std::string error;
    ASSERT_TRUE(Photos::saveEditedCopy(source.string(), target.string(), params, &error)) << error;
    GError* loadError = nullptr;
    GdkPixbuf* copy = gdk_pixbuf_new_from_file(target.c_str(), &loadError);
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(gdk_pixbuf_get_width(copy), 2);
    EXPECT_EQ(gdk_pixbuf_get_height(copy), 4);
    if (loadError)
        g_error_free(loadError);
    g_object_unref(copy);
}

TEST(PhotoStoreTest, FlipsEditedCopy) {
    const auto source = std::filesystem::temp_directory_path() / "lingmo-photos-flip-source.png";
    const auto target = std::filesystem::temp_directory_path() / "lingmo-photos-flip-copy.png";
    GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, false, 8, 2, 1);
    ASSERT_NE(pixbuf, nullptr);
    guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);
    pixels[0] = 255; pixels[1] = 0; pixels[2] = 0;
    pixels[3] = 0; pixels[4] = 0; pixels[5] = 255;
    GError* saveError = nullptr;
    ASSERT_TRUE(gdk_pixbuf_save(pixbuf, source.c_str(), "png", &saveError, nullptr));
    if (saveError)
        g_error_free(saveError);
    g_object_unref(pixbuf);

    Photos::EditParams params;
    params.flipped = true;
    std::string error;
    ASSERT_TRUE(Photos::saveEditedCopy(source.string(), target.string(), params, &error)) << error;
    GError* loadError = nullptr;
    GdkPixbuf* copy = gdk_pixbuf_new_from_file(target.c_str(), &loadError);
    ASSERT_NE(copy, nullptr);
    const guchar* flipped = gdk_pixbuf_read_pixels(copy);
    EXPECT_EQ(flipped[0], 0);
    EXPECT_EQ(flipped[2], 255);
    EXPECT_EQ(flipped[3], 255);
    EXPECT_EQ(flipped[5], 0);
    if (loadError)
        g_error_free(loadError);
    g_object_unref(copy);
}
