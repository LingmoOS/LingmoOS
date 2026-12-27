// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The disk manager's model: the drives and volumes UDisks2 reports through
// Lingmo::Files::VolumeManager, with their mount points and used/free space
// read from /proc/self/mountinfo. Kept free of the UI so it can be unit tested.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/signal.h"

namespace Lingmo::Files {
class VolumeManager;
struct Volume;
}

namespace disk {

namespace base = Lingmo::base;

// One mount of a filesystem, with its capacity and use.
struct Mount
{
    std::string path;        // the mount point
    uint64_t size = 0;       // bytes, 0 when unknown
    uint64_t used = 0;       // bytes
    uint64_t available = 0;  // bytes
};

// A disk as the UI shows it: a drive holding one or more volumes.
struct Disk
{
    std::string id;         // the volume's UDisks object path
    std::string drive;      // the drive's object path
    std::string name;       // the volume label or device name
    std::string device;     // /dev/sdX1
    std::string icon;       // theme icon name
    std::string idType;     // the filesystem UDisks2 names, such as "ext4"
    std::string idUuid;     // the filesystem's UUID
    std::string connectionBus; // the drive's bus: "nvme", "sata", "usb"
    std::string owner;      // the user owning the mount point, typically "root"
    std::vector<std::string> mountPoints;
    std::vector<Mount> mounts;
    uint64_t size = 0;
    bool filesystem = false;
    bool system = false;
    bool encrypted = false;
    bool optical = false;
    bool removable = false;
    bool ejectable = false;
    bool canPowerOff = false;

    bool locked() const { return encrypted && mounts.empty() && !filesystem; }
    bool mounted() const { return !mountPoints.empty(); }
};

// The drives, kept in step with VolumeManager's signals, plus the mount space
// read from mountinfo. A change to any volume or mount re-emits changed().
class DiskModel
{
public:
    explicit DiskModel(Lingmo::Files::VolumeManager& volumes);
    ~DiskModel();

    DiskModel(const DiskModel&) = delete;
    DiskModel& operator=(const DiskModel&) = delete;

    const std::vector<Disk>& disks() const { return m_disks; }
    const Disk* disk(const std::string& id) const;

    // Replaces the disk list outright (for the headless preview and tests,
    // where UDisks2's system bus is unavailable).
    void setDisksForTesting(std::vector<Disk> disks)
    {
        m_disks = std::move(disks);
        changed.emit();
    }

    void mount(const std::string& id);
    void unmount(const std::string& id);
    void eject(const std::string& id);
    void unlock(const std::string& id, const std::string& passphrase);

    base::Signal<> changed;
    base::Signal<const std::string&, const std::string&> operationFailed;
    base::Signal<const std::string&> passphraseRejected;

private:
    void rebuild();
    void refreshMounts();
    static std::vector<Mount> readMounts(const std::vector<std::string>& mountPoints);

    Lingmo::Files::VolumeManager& m_volumes;
    std::vector<Disk> m_disks;
    std::vector<base::Subscription> m_subscriptions;
};

} // namespace disk
