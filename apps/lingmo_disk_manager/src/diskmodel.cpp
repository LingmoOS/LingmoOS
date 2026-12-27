// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "diskmodel.h"

#include "lingmo/files/volume_manager.h"

#include <fstream>
#include <pwd.h>
#include <sstream>
#include <sys/statvfs.h>
#include <sys/stat.h>

namespace disk {

namespace {

// A mountinfo line's fields, split on spaces; the mount point is field 5 and
// the source field 10, with octal escapes decoded.
std::vector<std::string> split(const std::string& line)
{
    std::vector<std::string> fields;
    std::istringstream input(line);
    std::string field;
    while (input >> field)
        fields.push_back(field);
    return fields;
}

std::string unescape(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 3 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '7') {
            int value = 0;
            for (int k = 0; k < 3; ++k)
                value = value * 8 + (text[i + 1 + k] - '0');
            out.push_back(char(value));
            i += 3;
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

// The user who owns the first mount point, as the disk's "Owner" row shows it.
// The root filesystem and the other system mounts belong to root; a user
// mount belongs to whoever owns its directory.
std::string ownerOf(const std::vector<Mount>& mounts)
{
    for (const Mount& mount : mounts) {
        struct stat info;
        if (::stat(mount.path.c_str(), &info) != 0)
            continue;
        if (info.st_uid == 0)
            return "root";
        if (const struct passwd* user = ::getpwuid(info.st_uid))
            return user->pw_name;
        return std::to_string(info.st_uid);
    }
    return {};
}

} // namespace

std::vector<Mount> DiskModel::readMounts(const std::vector<std::string>& mountPoints)
{
    std::vector<Mount> result;
    for (const std::string& point : mountPoints) {
        Mount mount;
        mount.path = point;
        struct statvfs stats;
        if (::statvfs(point.c_str(), &stats) == 0) {
            const unsigned long blockSize = stats.f_frsize ? stats.f_frsize : stats.f_bsize;
            mount.size = uint64_t(stats.f_blocks) * blockSize;
            mount.available = uint64_t(stats.f_bavail) * blockSize;
            const uint64_t free = uint64_t(stats.f_bfree) * blockSize;
            mount.used = mount.size > free ? mount.size - free : 0;
        }
        result.push_back(std::move(mount));
    }
    return result;
}

DiskModel::DiskModel(Lingmo::Files::VolumeManager& volumes)
    : m_volumes(volumes)
{
    m_subscriptions.push_back(volumes.volumeAdded.connect([this](const std::string&) { rebuild(); }));
    m_subscriptions.push_back(volumes.volumeRemoved.connect([this](const std::string&) { rebuild(); }));
    m_subscriptions.push_back(volumes.volumeChanged.connect([this](const std::string&) { rebuild(); }));
    m_subscriptions.push_back(volumes.operationFinished.connect(
        [this](const std::string&, const std::string&, const std::string&) { rebuild(); }));
    m_subscriptions.push_back(volumes.operationFailed.connect(
        [this](const std::string&, const std::string&, const std::string& message) {
            operationFailed.emit({}, message);
        }));
    m_subscriptions.push_back(volumes.passphraseRejected.connect(
        [this](const std::string&) { passphraseRejected.emit({}); }));
    rebuild();
}

DiskModel::~DiskModel() = default;

const Disk* DiskModel::disk(const std::string& id) const
{
    for (const Disk& disk : m_disks) {
        if (disk.id == id)
            return &disk;
    }
    return nullptr;
}

void DiskModel::mount(const std::string& id)
{
    m_volumes.mount(id);
}

void DiskModel::unmount(const std::string& id)
{
    m_volumes.unmount(id);
}

void DiskModel::eject(const std::string& id)
{
    m_volumes.eject(id);
}

void DiskModel::unlock(const std::string& id, const std::string& passphrase)
{
    m_volumes.unlock(id, passphrase);
}

void DiskModel::rebuild()
{
    m_disks.clear();
    for (const Lingmo::Files::Volume& volume : m_volumes.volumes()) {
        Disk disk;
        disk.id = volume.id;
        disk.drive = volume.drive;
        disk.name = volume.name;
        disk.device = volume.device;
        disk.icon = volume.icon;
        disk.idType = volume.idType;
        disk.idUuid = volume.idUuid;
        disk.connectionBus = volume.connectionBus;
        disk.mountPoints = volume.mountPoints;
        disk.size = volume.size;
        disk.filesystem = volume.filesystem;
        disk.system = volume.system;
        disk.encrypted = volume.encrypted;
        disk.optical = volume.optical;
        disk.removable = volume.removable;
        disk.ejectable = volume.ejectable;
        disk.canPowerOff = volume.canPowerOff;
        disk.mounts = readMounts(disk.mountPoints);
        disk.owner = ownerOf(disk.mounts);
        m_disks.push_back(std::move(disk));
    }
    changed.emit();
}

} // namespace disk
