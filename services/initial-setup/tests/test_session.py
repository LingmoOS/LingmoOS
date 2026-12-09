#!/usr/bin/env python3
import configparser
from pathlib import Path

root = Path(__file__).resolve().parent.parent


def desktop(path: Path) -> configparser.ConfigParser:
    parser = configparser.ConfigParser(interpolation=None)
    parser.optionxform = str
    parser.read(path)
    return parser


session = desktop(root / "data/lingmo-initial-setup.desktop")["Desktop Entry"]
assert "LINGMO_INITIAL_SETUP=1" in session["Exec"]
assert "lingmo-wayland-session" in session["Exec"]
assert session["TryExec"].endswith("lingmo-wayland-session")

autostart = desktop(root / "data/lingmo-initial-setup-app.desktop")["Desktop Entry"]
assert autostart["Exec"].endswith("/lingmo-initial-setup")
assert autostart["NoDisplay"] == "true"
assert "Lingmo" in autostart["OnlyShowIn"]

control = (root / "debian/control").read_text().splitlines()
start = next(index for index, line in enumerate(control) if line.startswith("Depends:"))
depends = control[start]
for line in control[start + 1:]:
    if not line.startswith(" "):
        break
    depends += line
assert "lingmo-core" in depends and "lingmo-aurora" in depends

print("OOBE session test passed")
