// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "etcfilestore.h"

#include "base/file.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace {

std::string encodeMetadata(uint64_t mode, uint64_t owner, uint64_t group,
                           const std::string &path)
{
    std::string data;
    auto append = [&data](uint64_t value) {
        for (unsigned int shift = 0; shift < 64; shift += 8)
            data.push_back(char((value >> shift) & 0xff));
    };
    append(mode);
    append(owner);
    append(group);
    append(path.size());
    data += path;
    return data;
}

class EtcFileStoreTest : public testing::Test
{
protected:
    void SetUp() override
    {
        std::string pattern = (std::filesystem::temp_directory_path() / "lingmo-registry-test-XXXXXX").string();
        char *created = ::mkdtemp(pattern.data());
        ASSERT_NE(created, nullptr);
        root = created;
        etc = root / "etc";
        transactions = root / "transactions";
        std::filesystem::create_directories(etc);
        store = std::make_unique<EtcFileStore>(etc.string(), transactions.string());
    }

    void write(const std::filesystem::path &path, const std::string &contents)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary);
        ASSERT_TRUE(output);
        output.write(contents.data(), std::streamsize(contents.size()));
        ASSERT_TRUE(output);
    }

    void TearDown() override
    {
        if (!root.empty())
            std::filesystem::remove_all(root);
    }

    std::filesystem::path root;
    std::filesystem::path etc;
    std::filesystem::path transactions;
    std::unique_ptr<EtcFileStore> store;
};

TEST_F(EtcFileStoreTest, ListsNestedAndHiddenRegularFiles)
{
    write(etc / "main.conf", "one");
    write(etc / "nested" / ".hidden", "two");

    const auto files = store->listFiles();

    ASSERT_TRUE(files) << files.error.message;
    EXPECT_EQ(*files.value, (std::vector<std::string>{"main.conf", "nested/.hidden"}));
}

TEST_F(EtcFileStoreTest, RejectsSymlinksOutsideEtcRoot)
{
    write(root / "outside.conf", "outside");
    write(etc / "kept.conf", "inside");
    std::filesystem::create_symlink("../outside.conf", etc / "escape.conf");

    const auto listed = store->listFiles();
    ASSERT_TRUE(listed) << listed.error.message;
    EXPECT_EQ(*listed.value, (std::vector<std::string>{"kept.conf"}));

    const auto readResult = store->readFile("escape.conf");
    EXPECT_FALSE(readResult);
    EXPECT_EQ(readResult.error.name, "org.lingmo.Registry.Error.InvalidPath");

    const auto written = store->writeFile(
            "escape.conf", std::filesystem::canonical(root / "outside.conf").string(),
            std::vector<uint8_t>{'o', 'u', 't', 's', 'i', 'd', 'e'},
            std::vector<uint8_t>{'c', 'h', 'a', 'n', 'g', 'e', 'd'});
    EXPECT_FALSE(written);
    EXPECT_EQ(written.error.name, "org.lingmo.Registry.Error.InvalidPath");
    EXPECT_EQ(*Lingmo::Base::file::read((root / "outside.conf").string()), "outside");
}

TEST_F(EtcFileStoreTest, SkipsDirectorySymlinksWhenListing)
{
    write(etc / "conf.d" / "service.conf", "inside");
    std::filesystem::create_symlink("conf.d", etc / "alias.d");

    const auto listed = store->listFiles();
    ASSERT_TRUE(listed) << listed.error.message;
    EXPECT_EQ(*listed.value, (std::vector<std::string>{"conf.d/service.conf"}));
}

TEST_F(EtcFileStoreTest, RejectsRollbackMetadataOutsideEtcRoot)
{
    write(etc / "service.conf", "before");
    write(root / "outside.conf", "after");
    const auto snapshot = store->readFile("service.conf");
    ASSERT_TRUE(snapshot);
    const auto transaction = store->writeFile(
            "service.conf", snapshot.value->resolvedPath,
            snapshot.value->contents, {'a', 'f', 't', 'e', 'r'});
    ASSERT_TRUE(transaction) << transaction.error.message;

    const std::string metadata = encodeMetadata(
            0644, ::getuid(), ::getgid(),
            std::filesystem::canonical(root / "outside.conf").string());
    std::ofstream output(transactions / *transaction.value / "metadata",
                         std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(output);
    output.write(metadata.data(), std::streamsize(metadata.size()));
    output.close();
    ASSERT_TRUE(output);

    const auto restored = store->rollback(*transaction.value);
    EXPECT_FALSE(restored);
    EXPECT_EQ(restored.error.name, "org.lingmo.Registry.Error.InvalidTransaction");
    EXPECT_EQ(*Lingmo::Base::file::read((root / "outside.conf").string()), "after");
    EXPECT_EQ(*Lingmo::Base::file::read((etc / "service.conf").string()), "after");
}

TEST_F(EtcFileStoreTest, RetainsRecentTransactionSnapshots)
{
    write(etc / "service.conf", "start");
    std::string lastTransaction;
    for (int i = 0; i < 36; ++i) {
        const auto snapshot = store->readFile("service.conf");
        ASSERT_TRUE(snapshot);
        const std::string value = "value-" + std::to_string(i);
        const auto transaction = store->writeFile(
                "service.conf", snapshot.value->resolvedPath, snapshot.value->contents,
                std::vector<uint8_t>(value.begin(), value.end()));
        ASSERT_TRUE(transaction) << transaction.error.message;
        lastTransaction = *transaction.value;
    }

    EXPECT_TRUE(std::filesystem::exists(transactions / lastTransaction));
    size_t count = 0;
    for (const auto &entry : std::filesystem::directory_iterator(transactions)) {
        if (entry.is_directory() && entry.path().filename().string().starts_with("txn-"))
            ++count;
    }
    EXPECT_EQ(count, 32u);
}

TEST_F(EtcFileStoreTest, ReadsBinaryContentsAndResolvesLinks)
{
    const std::string bytes{"a\0b", 3};
    write(etc / "real.conf", bytes);
    std::filesystem::create_symlink("real.conf", etc / "alias.conf");

    const auto file = store->readFile("alias.conf");

    ASSERT_TRUE(file) << file.error.message;
    EXPECT_EQ(file.value->contents, (std::vector<uint8_t>{'a', 0, 'b'}));
    EXPECT_EQ(file.value->resolvedPath, std::filesystem::canonical(etc / "real.conf").string());
    const auto transaction = store->writeFile(
            "alias.conf", file.value->resolvedPath,
            file.value->contents, {'n', 'e', 'w'});
    ASSERT_TRUE(transaction) << transaction.error.message;
    EXPECT_EQ(*Lingmo::Base::file::read((etc / "real.conf").string()), "new");
}

TEST_F(EtcFileStoreTest, PreservesFileModeWhenReplacingContents)
{
    write(etc / "service.conf", "before");
    ASSERT_EQ(::chmod((etc / "service.conf").c_str(), 0640), 0);
    const auto snapshot = store->readFile("service.conf");
    ASSERT_TRUE(snapshot);

    const auto transaction = store->writeFile(
            "service.conf", snapshot.value->resolvedPath,
            snapshot.value->contents, {'a', 'f', 't', 'e', 'r'});

    ASSERT_TRUE(transaction) << transaction.error.message;
    struct stat status {};
    ASSERT_EQ(::stat((etc / "service.conf").c_str(), &status), 0);
    EXPECT_EQ(status.st_mode & 0777, 0640);
}

TEST_F(EtcFileStoreTest, PreservesNonRootOwnershipWhenRunningAsRoot)
{
    if (::geteuid() != 0)
        GTEST_SKIP();
    write(etc / "service.conf", "before");
    ASSERT_EQ(::chown((etc / "service.conf").c_str(), 65534, 65534), 0);
    const auto snapshot = store->readFile("service.conf");
    ASSERT_TRUE(snapshot);

    const auto transaction = store->writeFile(
            "service.conf", snapshot.value->resolvedPath,
            snapshot.value->contents, {'a', 'f', 't', 'e', 'r'});

    ASSERT_TRUE(transaction) << transaction.error.message;
    struct stat status {};
    ASSERT_EQ(::stat((etc / "service.conf").c_str(), &status), 0);
    EXPECT_EQ(status.st_uid, 65534);
    EXPECT_EQ(status.st_gid, 65534);
}

TEST_F(EtcFileStoreTest, PreservesExtendedAttributes)
{
    write(etc / "service.conf", "before");
    const std::string path = (etc / "service.conf").string();
    constexpr char key[] = "user.lingmo-registry-test";
    constexpr char value[] = "metadata";
    if (::setxattr(path.c_str(), key, value, sizeof(value), 0) != 0)
        GTEST_SKIP() << "The test filesystem does not support user xattrs";

    const auto snapshot = store->readFile("service.conf");
    ASSERT_TRUE(snapshot);
    const auto transaction = store->writeFile(
            "service.conf", snapshot.value->resolvedPath,
            snapshot.value->contents, {'a', 'f', 't', 'e', 'r'});
    ASSERT_TRUE(transaction) << transaction.error.message;

    char actual[sizeof(value)] = {};
    ASSERT_EQ(::getxattr(path.c_str(), key, actual, sizeof(actual)), ssize_t(sizeof(value)));
    EXPECT_STREQ(actual, value);
}

TEST_F(EtcFileStoreTest, WritesOnlyWhenReadSnapshotStillMatchesAndCanRollback)
{
    write(etc / "service.conf", "before");
    const auto snapshot = store->readFile("service.conf");
    ASSERT_TRUE(snapshot) << snapshot.error.message;

    const auto transaction = store->writeFile(
            "service.conf", snapshot.value->resolvedPath,
            snapshot.value->contents, {'a', 'f', 't', 'e', 'r'});
    ASSERT_TRUE(transaction) << transaction.error.message;
    EXPECT_EQ(*Lingmo::Base::file::read((etc / "service.conf").string()), "after");

    EtcFileStore restarted(etc.string(), transactions.string());
    const auto restored = restarted.rollback(*transaction.value);
    ASSERT_TRUE(restored) << restored.error.message;
    EXPECT_EQ(*Lingmo::Base::file::read((etc / "service.conf").string()), "before");
    EXPECT_FALSE(std::filesystem::exists(transactions / *transaction.value));
}

TEST_F(EtcFileStoreTest, RejectsTraversalAndConcurrentChanges)
{
    write(etc / "service.conf", "before");
    const auto snapshot = store->readFile("service.conf");
    ASSERT_TRUE(snapshot);

    EXPECT_FALSE(store->readFile("../outside"));
    write(etc / "service.conf", "concurrent");
    const auto result = store->writeFile(
            "service.conf", snapshot.value->resolvedPath,
            snapshot.value->contents, {'n', 'e', 'w'});

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error.name, "org.lingmo.Registry.Error.Conflict");
    EXPECT_EQ(*Lingmo::Base::file::read((etc / "service.conf").string()), "concurrent");
}

TEST_F(EtcFileStoreTest, RefusesRollbackAfterLaterEdit)
{
    write(etc / "service.conf", "before");
    const auto snapshot = store->readFile("service.conf");
    ASSERT_TRUE(snapshot);
    const auto transaction = store->writeFile(
            "service.conf", snapshot.value->resolvedPath,
            snapshot.value->contents, {'a', 'f', 't', 'e', 'r'});
    ASSERT_TRUE(transaction);

    write(etc / "service.conf", "later");
    const auto result = store->rollback(*transaction.value);

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error.name, "org.lingmo.Registry.Error.Conflict");
    EXPECT_EQ(*Lingmo::Base::file::read((etc / "service.conf").string()), "later");
}

TEST_F(EtcFileStoreTest, RejectsInvalidTransactionIdentifiers)
{
    const auto result = store->rollback("../outside");

    EXPECT_FALSE(result);
    EXPECT_EQ(result.error.name, "org.lingmo.Registry.Error.InvalidTransaction");
}

} // namespace
