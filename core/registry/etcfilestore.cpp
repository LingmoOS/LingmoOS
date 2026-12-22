// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "etcfilestore.h"

#include "base/file.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace {

template<typename T>
auto failure(const char *name, std::string message) -> EtcFileStore::Result<T>
{
    return {{}, {name, std::move(message)}};
}

template<typename T>
auto success(T value) -> EtcFileStore::Result<T>
{
    return {std::move(value), {}};
}

std::string systemError(const char *operation, const std::string &path)
{
    return std::string(operation) + " " + path + ": " + std::strerror(errno);
}

bool pathWithinRoot(const std::filesystem::path &root, const std::filesystem::path &path)
{
    auto rootPart = root.begin();
    auto pathPart = path.begin();
    for (; rootPart != root.end(); ++rootPart, ++pathPart) {
        if (pathPart == path.end() || *rootPart != *pathPart)
            return false;
    }
    return pathPart != path.end();
}

std::optional<std::filesystem::path> canonicalEtcRoot(const std::string &etcRoot, std::error_code &error)
{
    const auto root = std::filesystem::canonical(etcRoot, error);
    if (error)
        return std::nullopt;
    return root;
}

bool validRelativePath(const std::string &path)
{
    if (path.empty() || path.front() == '/' || path.find('\0') != std::string::npos)
        return false;

    const std::filesystem::path parsed(path);
    for (const auto &part : parsed) {
        if (part == "." || part == "..")
            return false;
    }
    return true;
}

std::optional<std::vector<uint8_t>> readBytes(const std::string &path)
{
    const auto contents = Lingmo::Base::file::read(path);
    if (!contents)
        return std::nullopt;
    return std::vector<uint8_t>(contents->begin(), contents->end());
}

bool readDescriptor(int fd, std::vector<uint8_t> &contents)
{
    std::array<uint8_t, 64 * 1024> buffer{};
    off_t offset = 0;
    for (;;) {
        const ssize_t count = ::pread(fd, buffer.data(), buffer.size(), offset);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            return false;
        if (count == 0)
            return true;
        contents.insert(contents.end(), buffer.begin(), buffer.begin() + count);
        offset += count;
    }
}

bool writePrivateFile(const std::string &path, const std::vector<uint8_t> &contents)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return false;

    size_t written = 0;
    while (written < contents.size()) {
        const ssize_t count = ::write(fd, contents.data() + written, contents.size() - written);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0) {
            const int error = count == 0 ? EIO : errno;
            ::close(fd);
            errno = error;
            return false;
        }
        written += size_t(count);
    }

    const int syncResult = ::fsync(fd);
    const int syncError = errno;
    const int closeResult = ::close(fd);
    const int closeError = errno;
    if (syncResult != 0) {
        errno = syncError;
        return false;
    }
    if (closeResult != 0) {
        errno = closeError;
        return false;
    }
    errno = 0;
    return true;
}

bool writePrivateFile(const std::string &path, const std::string &contents)
{
    return writePrivateFile(path, std::vector<uint8_t>(contents.begin(), contents.end()));
}

void appendUint64(std::string &data, uint64_t value)
{
    for (unsigned int shift = 0; shift < 64; shift += 8)
        data.push_back(char((value >> shift) & 0xff));
}

bool readUint64(const std::string &data, size_t &offset, uint64_t &value)
{
    if (data.size() - offset < 8)
        return false;
    value = 0;
    for (unsigned int shift = 0; shift < 64; shift += 8)
        value |= uint64_t(uint8_t(data[offset++])) << shift;
    return true;
}

std::string metadata(uint64_t mode, uint64_t owner, uint64_t group, const std::string &path)
{
    std::string data;
    appendUint64(data, mode);
    appendUint64(data, owner);
    appendUint64(data, group);
    appendUint64(data, path.size());
    data += path;
    return data;
}

bool parseMetadata(const std::string &data, uint64_t &mode, uint64_t &owner, uint64_t &group,
                   std::string &path)
{
    size_t offset = 0;
    uint64_t pathLength = 0;
    if (!readUint64(data, offset, mode) || !readUint64(data, offset, owner) ||
        !readUint64(data, offset, group) || !readUint64(data, offset, pathLength) ||
        pathLength != data.size() - offset)
        return false;
    path.assign(data.data() + offset, size_t(pathLength));
    return !path.empty();
}

bool copyExtendedAttributes(int source, int destination)
{
    const ssize_t namesSize = ::flistxattr(source, nullptr, 0);
    if (namesSize < 0)
        return errno == ENOTSUP || errno == EOPNOTSUPP;
    if (namesSize == 0)
        return true;

    std::vector<char> names(static_cast<size_t>(namesSize));
    const ssize_t actualSize = ::flistxattr(source, names.data(), names.size());
    if (actualSize < 0 || actualSize != namesSize)
        return false;

    size_t offset = 0;
    while (offset < names.size()) {
        const char *name = names.data() + offset;
        const size_t nameSize = std::strlen(name);
        if (nameSize == 0 || nameSize >= names.size() - offset)
            return false;
        const ssize_t valueSize = ::fgetxattr(source, name, nullptr, 0);
        if (valueSize < 0)
            return false;
        std::vector<char> value(static_cast<size_t>(valueSize));
        if (valueSize > 0 && ::fgetxattr(source, name, value.data(), value.size()) != valueSize)
            return false;
        if (::fsetxattr(destination, name, value.data(), value.size(), 0) != 0)
            return false;
        offset += nameSize + 1;
    }
    return true;
}

bool atomicReplace(const std::string &path, const std::vector<uint8_t> &expectedContents,
                   const std::vector<uint8_t> &contents,
                   uint64_t owner, uint64_t group, uint64_t mode)
{
    const int sourceFd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (sourceFd < 0)
        return false;
    struct stat target {};
    if (::fstat(sourceFd, &target) != 0) {
        const int error = errno;
        ::close(sourceFd);
        errno = error;
        return false;
    }
    if (!S_ISREG(target.st_mode)) {
        ::close(sourceFd);
        errno = EINVAL;
        return false;
    }
    if (target.st_uid != owner || target.st_gid != group || (target.st_mode & 07777) != mode) {
        ::close(sourceFd);
        errno = EAGAIN;
        return false;
    }
    std::vector<uint8_t> sourceContents;
    if (!readDescriptor(sourceFd, sourceContents)) {
        const int error = errno;
        ::close(sourceFd);
        errno = error;
        return false;
    }
    if (sourceContents != expectedContents) {
        ::close(sourceFd);
        errno = EAGAIN;
        return false;
    }

    std::string temporary = path + ".lingmo-registry-XXXXXX";
    const int fd = ::mkostemp(temporary.data(), O_CLOEXEC);
    if (fd < 0) {
        const int error = errno;
        ::close(sourceFd);
        errno = error;
        return false;
    }

    bool ok = true;
    int failureError = 0;
    auto fail = [&](int error) {
        if (ok) {
            ok = false;
            failureError = error ? error : EIO;
        }
    };

    struct stat temporaryStatus {};
    if (::fstat(fd, &temporaryStatus) != 0)
        fail(errno);
    if (ok && (temporaryStatus.st_uid != owner || temporaryStatus.st_gid != group) &&
        ::fchown(fd, uid_t(owner), gid_t(group)) != 0)
        fail(errno);
    if (ok && ::fchmod(fd, mode_t(mode)) != 0)
        fail(errno);

    size_t written = 0;
    while (ok && written < contents.size()) {
        const ssize_t count = ::write(fd, contents.data() + written, contents.size() - written);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0) {
            fail(count == 0 ? EIO : errno);
            break;
        }
        written += size_t(count);
    }
    if (ok && !copyExtendedAttributes(sourceFd, fd))
        fail(errno);
    if (ok && ::fsync(fd) != 0)
        fail(errno);
    if (::close(fd) != 0 && ok)
        fail(errno);

    if (ok) {
        const int checkFd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (checkFd < 0) {
            fail(errno);
        } else {
            std::vector<uint8_t> latestContents;
            if (!readDescriptor(checkFd, latestContents))
                fail(errno);
            else if (latestContents != expectedContents)
                fail(EAGAIN);
            ::close(checkFd);
        }
    }
    ::close(sourceFd);

    if (!ok) {
        const int error = failureError ? failureError : EIO;
        ::unlink(temporary.c_str());
        errno = error;
        return false;
    }
    if (::rename(temporary.c_str(), path.c_str()) != 0) {
        const int error = errno;
        ::unlink(temporary.c_str());
        errno = error;
        return false;
    }

    const std::filesystem::path parent = std::filesystem::path(path).parent_path();
    const int parentFd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parentFd >= 0) {
        int syncResult = 0;
        do {
            syncResult = ::fsync(parentFd);
        } while (syncResult != 0 && errno == EINTR);
        ::close(parentFd);
    }
    errno = 0;
    return true;
}

bool syncDirectory(const std::string &path)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return false;
    const int syncResult = ::fsync(fd);
    const int syncError = errno;
    const int closeResult = ::close(fd);
    const int closeError = errno;
    if (syncResult != 0) {
        errno = syncError;
        return false;
    }
    if (closeResult != 0) {
        errno = closeError;
        return false;
    }
    errno = 0;
    return true;
}

bool validTransactionId(const std::string &id)
{
    return id.starts_with("txn-") &&
           std::all_of(id.begin(), id.end(), [](unsigned char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '-';
           });
}

constexpr size_t kRetainedTransactions = 32;

void pruneTransactions(const std::string &root, const std::string &keepId)
{
    std::error_code error;
    using Snapshot = std::pair<std::filesystem::file_time_type, std::filesystem::path>;
    std::vector<Snapshot> snapshots;
    for (std::filesystem::directory_iterator it(root, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code entryError;
        if (!it->is_directory(entryError) || entryError)
            continue;
        const std::string name = it->path().filename().string();
        if (!validTransactionId(name))
            continue;
        const auto modified = std::filesystem::last_write_time(it->path(), entryError);
        if (!entryError)
            snapshots.emplace_back(modified, it->path());
    }
    if (error || snapshots.size() <= kRetainedTransactions)
        return;
    std::sort(snapshots.begin(), snapshots.end(), [](const Snapshot &left, const Snapshot &right) {
        return left.first != right.first ? left.first < right.first : left.second < right.second;
    });
    const size_t removeCount = snapshots.size() - kRetainedTransactions;
    size_t removed = 0;
    for (const Snapshot &snapshot : snapshots) {
        if (removed >= removeCount)
            break;
        if (snapshot.second.filename().string() == keepId)
            continue;
        std::error_code cleanupError;
        std::filesystem::remove_all(snapshot.second, cleanupError);
        ++removed;
    }
}

} // namespace

EtcFileStore::EtcFileStore(std::string etcRoot, std::string transactionRoot)
    : m_etcRoot(std::move(etcRoot))
    , m_transactionRoot(std::move(transactionRoot))
{
}

auto EtcFileStore::listFiles() const -> Result<std::vector<std::string>>
{
    std::error_code error;
    std::vector<std::string> paths;
    for (std::filesystem::recursive_directory_iterator it(m_etcRoot, error), end; it != end; it.increment(error)) {
        if (error)
            return failure<std::vector<std::string>>("org.lingmo.Registry.Error.IO", error.message());
        std::error_code statusError;
        const auto status = it->symlink_status(statusError);
        if (statusError)
            return failure<std::vector<std::string>>("org.lingmo.Registry.Error.IO", statusError.message());
        if (std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status)) {
            const std::string relative = it->path().lexically_relative(m_etcRoot).generic_string();
            if (resolveFile(relative))
                paths.push_back(relative);
        }
    }
    if (error)
        return failure<std::vector<std::string>>("org.lingmo.Registry.Error.IO", error.message());
    std::sort(paths.begin(), paths.end());
    return success(std::move(paths));
}

auto EtcFileStore::resolveFile(const std::string &path) const -> Result<std::string>
{
    if (!validRelativePath(path))
        return failure<std::string>("org.lingmo.Registry.Error.InvalidPath", "Expected a relative path under /etc");

    std::error_code rootError;
    const auto etcRoot = canonicalEtcRoot(m_etcRoot, rootError);
    if (!etcRoot)
        return failure<std::string>("org.lingmo.Registry.Error.IO", rootError.message());

    std::error_code error;
    const std::filesystem::path resolved = std::filesystem::canonical(
            *etcRoot / std::filesystem::path(path), error);
    if (error)
        return failure<std::string>("org.lingmo.Registry.Error.IO", error.message());
    if (!pathWithinRoot(*etcRoot, resolved))
        return failure<std::string>("org.lingmo.Registry.Error.InvalidPath",
                                    "The path resolves outside /etc");

    struct stat status {};
    if (::stat(resolved.c_str(), &status) != 0)
        return failure<std::string>("org.lingmo.Registry.Error.IO", systemError("Cannot inspect", resolved.string()));
    if (!S_ISREG(status.st_mode))
        return failure<std::string>("org.lingmo.Registry.Error.InvalidFile", "The target is not a regular file");
    return success(resolved.string());
}

auto EtcFileStore::readFile(const std::string &path) const -> Result<File>
{
    const auto resolved = resolveFile(path);
    if (!resolved)
        return failure<File>(resolved.error.name.c_str(), resolved.error.message);
    const auto contents = readBytes(*resolved.value);
    if (!contents)
        return failure<File>("org.lingmo.Registry.Error.IO", systemError("Cannot read", *resolved.value));
    return success(File{*contents, *resolved.value});
}

auto EtcFileStore::writeFile(const std::string &path, const std::string &resolvedPath,
                             const std::vector<uint8_t> &expectedContents,
                             const std::vector<uint8_t> &contents) -> Result<std::string>
{
    const auto resolved = resolveFile(path);
    if (!resolved)
        return failure<std::string>(resolved.error.name.c_str(), resolved.error.message);
    if (*resolved.value != resolvedPath)
        return failure<std::string>("org.lingmo.Registry.Error.Conflict",
                                    "The file target changed after it was read");

    struct stat status {};
    if (::stat(resolvedPath.c_str(), &status) != 0)
        return failure<std::string>("org.lingmo.Registry.Error.IO", systemError("Cannot inspect", resolvedPath));
    const auto current = readBytes(resolvedPath);
    if (!current)
        return failure<std::string>("org.lingmo.Registry.Error.IO", systemError("Cannot read", resolvedPath));
    if (*current != expectedContents)
        return failure<std::string>("org.lingmo.Registry.Error.Conflict",
                                    "The file changed after it was read");

    std::error_code fsError;
    std::filesystem::create_directories(m_transactionRoot, fsError);
    if (fsError)
        return failure<std::string>("org.lingmo.Registry.Error.IO", fsError.message());
    if (::chmod(m_transactionRoot.c_str(), 0700) != 0)
        return failure<std::string>("org.lingmo.Registry.Error.IO",
                                    systemError("Cannot protect transaction directory", m_transactionRoot));

    Lingmo::Base::file::TemporaryDirectory transaction(m_transactionRoot, "txn-");
    if (!transaction.isValid())
        return failure<std::string>("org.lingmo.Registry.Error.IO",
                                    systemError("Cannot create transaction in", m_transactionRoot));

    const std::string transactionPath = transaction.path();
    const std::string transactionId = std::filesystem::path(transactionPath).filename().string();
    const std::string manifest = metadata(status.st_mode & 07777, status.st_uid, status.st_gid, resolvedPath);
    if (!writePrivateFile(transactionPath + "/metadata", manifest) ||
        !writePrivateFile(transactionPath + "/original", *current) ||
        !writePrivateFile(transactionPath + "/applied", contents) ||
        !syncDirectory(transactionPath) || !syncDirectory(m_transactionRoot)) {
        return failure<std::string>("org.lingmo.Registry.Error.IO",
                                    systemError("Cannot save transaction in", transactionPath));
    }

    transaction.setAutoRemove(false);
    if (!atomicReplace(resolvedPath, expectedContents, contents,
                       status.st_uid, status.st_gid, status.st_mode & 07777)) {
        if (errno == EAGAIN) {
            std::error_code cleanupError;
            std::filesystem::remove_all(transactionPath, cleanupError);
            std::string message = "The file changed while the update was being committed";
            if (cleanupError)
                message += "; cannot remove unused transaction " + transactionId + ": " +
                           cleanupError.message();
            return failure<std::string>("org.lingmo.Registry.Error.Conflict", std::move(message));
        }
        return failure<std::string>(
                "org.lingmo.Registry.Error.IO",
                systemError("Cannot replace", resolvedPath) + "; recovery transaction: " + transactionId);
    }
    pruneTransactions(m_transactionRoot, transactionId);
    return success(transactionId);
}

auto EtcFileStore::rollback(const std::string &transactionId) -> Result<bool>
{
    if (!validTransactionId(transactionId))
        return failure<bool>("org.lingmo.Registry.Error.InvalidTransaction", "Invalid transaction identifier");

    const std::string directory = m_transactionRoot + '/' + transactionId;
    const auto metadataBytes = Lingmo::Base::file::read(directory + "/metadata");
    const auto original = readBytes(directory + "/original");
    const auto applied = readBytes(directory + "/applied");
    if (!metadataBytes || !original || !applied)
        return failure<bool>("org.lingmo.Registry.Error.IO", "Cannot read transaction data");

    uint64_t mode = 0;
    uint64_t owner = 0;
    uint64_t group = 0;
    std::string path;
    if (!parseMetadata(*metadataBytes, mode, owner, group, path))
        return failure<bool>("org.lingmo.Registry.Error.InvalidTransaction", "Invalid transaction metadata");

    std::error_code rootError;
    const auto etcRoot = canonicalEtcRoot(m_etcRoot, rootError);
    if (!etcRoot)
        return failure<bool>("org.lingmo.Registry.Error.IO", rootError.message());
    std::error_code pathError;
    const auto resolvedTarget = std::filesystem::canonical(path, pathError);
    if (pathError)
        return failure<bool>("org.lingmo.Registry.Error.IO", pathError.message());
    if (resolvedTarget.string() != path || !pathWithinRoot(*etcRoot, resolvedTarget))
        return failure<bool>("org.lingmo.Registry.Error.InvalidTransaction",
                             "Transaction target is outside /etc");

    const auto current = readBytes(path);
    if (!current)
        return failure<bool>("org.lingmo.Registry.Error.IO", systemError("Cannot read", path));
    if (*current != *applied)
        return failure<bool>("org.lingmo.Registry.Error.Conflict",
                             "The file changed after the transaction; refusing to overwrite it");
    if (!atomicReplace(path, *applied, *original, owner, group, mode)) {
        if (errno == EAGAIN)
            return failure<bool>("org.lingmo.Registry.Error.Conflict",
                                 "The file changed while rollback was being committed");
        return failure<bool>("org.lingmo.Registry.Error.IO", systemError("Cannot restore", path));
    }
    std::error_code cleanupError;
    std::filesystem::remove_all(directory, cleanupError);
    return success(true);
}
