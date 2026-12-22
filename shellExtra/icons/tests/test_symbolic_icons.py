import re
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
SYMBOLIC = ROOT / "src" / "actions" / "symbolic"
WINDOW_ICONS = (
    "window-close-symbolic.svg",
    "window-maximize-symbolic.svg",
    "window-minimize-symbolic.svg",
    "window-restore-symbolic.svg",
)


def coordinates(d):
    """Every absolute coordinate pair a path command consumes."""
    tokens = re.findall(r"[MLCHVZ]|-?\d+(?:\.\d+)?", d)
    command = None
    index = 0
    while index < len(tokens):
        token = tokens[index]
        if token in "MLCHVZ":
            command = token
            index += 1
            continue
        if command in ("M", "L"):
            yield float(tokens[index]), float(tokens[index + 1])
            index += 2
        elif command == "C":
            for offset in range(0, 6, 2):
                yield float(tokens[index + offset]), float(tokens[index + offset + 1])
            index += 6
        elif command == "H":
            yield float(token), None
            index += 1
        elif command == "V":
            yield None, float(token)
            index += 1
        else:
            raise AssertionError(f"unexpected {command} in {d}")


class WindowControlIcons(unittest.TestCase):
    # GTK 4.22's built-in SVG loader ignores <g transform> when it parses
    # symbolic icons, so coordinates must already live in the 16px viewBox.
    def test_paths_stay_inside_the_viewbox_without_transforms(self):
        for name in WINDOW_ICONS:
            svg = (SYMBOLIC / name).read_text()
            self.assertIn('viewBox="0 0 16 16"', svg, name)
            self.assertNotIn("transform", svg, name)
            paths = re.findall(r'd="([^"]+)"', svg)
            self.assertTrue(paths, name)
            for path in paths:
                for x, y in coordinates(path):
                    if x is not None:
                        self.assertGreaterEqual(x, 0, name)
                        self.assertLessEqual(x, 16, name)
                    if y is not None:
                        self.assertGreaterEqual(y, 0, name)
                        self.assertLessEqual(y, 16, name)


if __name__ == "__main__":
    unittest.main()
