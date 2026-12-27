// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Headless preview: renders the disk manager with a mock disk list and writes
// PNGs. UDisks2 needs the system bus, which is absent headless, so the test
// injects a plausible set of disks to show the card layout.

#include "diskmanagerwindow.h"

#include "ui/application.h"
#include "ui/test_input.h"
#include "ui/theme.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

static std::vector<disk::Disk> mockDisks()
{
    // The internal drive, as the Finder's Disk Utility shows it: a 512 GB NVMe
    // formatted ext4, holding the root filesystem.
    disk::Disk system;
    system.id = "/org/freedesktop/UDisks2/block_devices/nvme0n1p2";
    system.name = "Lingmo";
    system.device = "nvme0n1p2";
    system.icon = "drive-harddisk";
    system.system = true;
    system.filesystem = true;
    system.idType = "ext4";
    system.idUuid = "0b3f8d2a-5c41-4e77-9a1b-2f6d8c3e5a70";
    system.connectionBus = "nvme";
    system.owner = "root";
    system.size = 549294104903ULL;
    disk::Mount sysMount;
    sysMount.path = "/";
    sysMount.size = 549294104903ULL;
    sysMount.used = 120688581017ULL;
    sysMount.available = 391271520665ULL;
    system.mounts.push_back(sysMount);
    system.mountPoints.push_back("/");

    // A loaded encrypted image, listed under Disk Images.
    disk::Disk image;
    image.id = "/org/freedesktop/UDisks2/block_devices/loop0";
    image.name = "534.77 MB Encrypted";
    image.device = "/dev/loop0";
    image.icon = "drive-harddisk";
    image.encrypted = true;
    image.removable = true;
    image.idType = "crypto_LUKS";
    image.connectionBus = "usb";
    image.size = 560718725ULL;

    // A mounted disk image with a plain MBR layout.
    disk::Disk mbr;
    mbr.id = "/org/freedesktop/UDisks2/block_devices/loop1";
    mbr.name = "MBRDISK";
    mbr.device = "/dev/loop1";
    mbr.icon = "drive-harddisk";
    mbr.filesystem = true;
    mbr.removable = true;
    mbr.idType = "vfat";
    mbr.idUuid = "1A2B-3C4D";
    mbr.connectionBus = "usb";
    mbr.size = 8388608000ULL;
    disk::Mount mbrMount;
    mbrMount.path = "/media/lingmo/MBRDISK";
    mbrMount.size = 8388608000ULL;
    mbrMount.used = 125829120ULL;
    mbrMount.available = 8262778880ULL;
    mbr.mounts.push_back(mbrMount);
    mbr.mountPoints.push_back("/media/lingmo/MBRDISK");

    return {system, image, mbr};
}

int main(int argc, char** argv)
{
    if (argc < 2)
        return 1;
    const std::string outDir = argv[1];
    std::filesystem::create_directories(outDir);

    Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());

    disk::DiskManagerWindow window;
    window.setDisksForTesting(mockDisks());
    window.window().setScale(1.0);
    window.show();

    auto& w = window.window();
    for (int i = 0; i < 4; ++i)
        w.grab();
    if (!w.grab().savePng(outDir + "/disk-manager-light.png"))
        return 2;

    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::dark());
    disk::DiskManagerWindow dark;
    dark.setDisksForTesting(mockDisks());
    dark.window().setScale(1.0);
    dark.show();
    auto& dw = dark.window();
    for (int i = 0; i < 4; ++i)
        dw.grab();
    if (!dw.grab().savePng(outDir + "/disk-manager-dark.png"))
        return 3;

    return 0;
}
