# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

import configparser
import tempfile
from pathlib import Path

import libcalamares

from src.modules.displaymanager import main


with tempfile.TemporaryDirectory(prefix="calamares-lingmodm") as directory:
    root = Path(directory)
    (root / "etc").mkdir()
    (root / "etc/lingmo-dm.conf").write_text(
        "[Autologin]\nUser=live\nSession=lingmo-wayland\n"
        "[Other]\nLiteral=%(unchanged)s\n",
        encoding="utf-8",
    )
    stale_state = root / "etc/lingmo-initial-setup-account.conf"
    stale_state.write_text("[Account]\nUser=live\n", encoding="utf-8")

    manager = main.DMlingmodm(str(root))
    manager.set_autologin(None, False, None)

    config = configparser.ConfigParser(interpolation=None)
    config.read(root / "etc/lingmo-dm.conf", encoding="utf-8")
    assert config["Autologin"]["User"] == "lingmo-initial-setup"
    assert config["Autologin"]["Session"] == "lingmo-initial-setup"
    assert config["Other"]["Literal"] == "%(unchanged)s"
    assert not stale_state.exists()

    # Repeating the module keeps the same setup target.
    manager.set_autologin(None, False, None)
    config.read(root / "etc/lingmo-dm.conf", encoding="utf-8")
    assert config["Autologin"]["User"] == "lingmo-initial-setup"

print("lingmo-dm initial setup configuration test passed")
