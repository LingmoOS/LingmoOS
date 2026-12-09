#!/usr/bin/env python3
import importlib.util
import tempfile
from importlib.machinery import SourceFileLoader
from pathlib import Path

root = Path(__file__).resolve().parent.parent
loader = SourceFileLoader(
    "lingmo_initial_setup_finalize", str(root / "data" / "lingmo-initial-setup-finalize")
)
spec = importlib.util.spec_from_loader(loader.name, loader)
finalize = importlib.util.module_from_spec(spec)
loader.exec_module(finalize)

assert finalize.valid_username("lingmo")
assert finalize.valid_username("a-b_c9")
assert not finalize.valid_username("")
assert not finalize.valid_username("Lingmo")
assert not finalize.valid_username("9lingmo")
assert not finalize.valid_username("lingmo!")
assert not finalize.valid_username("a" * 33)

assert finalize.valid_hostname("lingmo-pc")
assert finalize.valid_hostname("a")
assert not finalize.valid_hostname("-lingmo")
assert not finalize.valid_hostname("lingmo.")
assert not finalize.valid_hostname("a" * 64)

assert finalize.valid_password("a")
assert finalize.valid_password("x" * 64)
assert not finalize.valid_password("")
assert not finalize.valid_password("x" * 65)
assert not finalize.valid_password("a\nb")

assert finalize.valid_full_name("Lingmo User")
assert finalize.valid_full_name("")
assert not finalize.valid_full_name("a:b")

with tempfile.TemporaryDirectory() as directory:
    finalize.REQUEST = Path(directory) / "request.conf"
    finalize.REQUEST.write_text(
        "[Account]\n"
        "Username=lingmo\n"
        "FullName=Lingmo User\n"
        "PasswordHex={}\n"
        "[System]\n"
        "Hostname=lingmo-pc\n"
        "DarkMode=true\n".format("  pa ss ".encode("utf-8").hex()),
        encoding="utf-8",
    )
    request = finalize.read_request()
    assert request["username"] == "lingmo"
    assert request["full_name"] == "Lingmo User"
    assert request["password"] == "  pa ss "
    assert request["hostname"] == "lingmo-pc"
    assert request["dark_mode"] is True

print("OOBE finalize test passed")
