# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

import tempfile
from pathlib import Path

import libcalamares
import libcalamares.utils

from src.modules.networkcfg import main


with tempfile.TemporaryDirectory(prefix="calamares-networkcfg") as directory:
    connection = Path(directory) / "live-wifi.nmconnection"
    original = (
        "[connection]\n"
        "id=Live Wi-Fi\n"
        "permissions=user:live:;\n"
        "\n"
        "[ipv4]\n"
        "method=auto\n"
    )

    # First-boot setup creates the account later, so no Live-only permission
    # may survive when the installer has no target username.
    connection.write_text(original, encoding="utf-8")
    main.replace_username(connection, "live", None)
    unrestricted = connection.read_text(encoding="utf-8")
    assert "permissions=" not in unrestricted
    assert "id=Live Wi-Fi" in unrestricted
    assert "method=auto" in unrestricted

    # Detection of the Live user is not reliable under every privilege-
    # escalation mechanism, so an unknown Live user must not retain it either.
    connection.write_text(original, encoding="utf-8")
    main.replace_username(connection, None, None)
    unrestricted = connection.read_text(encoding="utf-8")
    assert "permissions=" not in unrestricted
    assert "id=Live Wi-Fi" in unrestricted
    assert "method=auto" in unrestricted

    # The original users-module path still transfers ownership when a target
    # account does exist.
    connection.write_text(original, encoding="utf-8")
    main.replace_username(connection, "live", "lingmo")
    transferred = connection.read_text(encoding="utf-8")
    assert "permissions=user:lingmo:;" in transferred
    assert "user:live" not in transferred

print("networkcfg Live permission test passed")
