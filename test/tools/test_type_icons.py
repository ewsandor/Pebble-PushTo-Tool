"""The object type icons: the SVG lint, the committed PDCs and their resource registration."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import build_type_icons as icons  # noqa: E402

PLATFORMS = {18: ["basalt", "chalk", "diorite", "flint"], 25: ["emery", "gabbro"],
             50: ["emery"]}


class TypeIconTests(unittest.TestCase):
    def test_committed_images_match_the_sources(self):
        images = icons.build()
        self.assertEqual(sorted(images), sorted(p.name for p in icons.OUTPUT.glob("*.pdc")),
                         "run tools/build_type_icons.py")
        for name, data in images.items():
            self.assertEqual((icons.OUTPUT / name).read_bytes(), data,
                             f"{name} is stale: run tools/build_type_icons.py")

    def test_every_source_is_used(self):
        self.assertEqual(sorted(f"{n}_{s}.svg" for n in icons.NAMES for s in icons.SIZES),
                         sorted(p.name for p in icons.SOURCE.glob("*.svg")))

    def test_resources_are_registered_in_icon_order(self):
        media = json.loads((ROOT / "package.json").read_text())["pebble"]["resources"]["media"]
        for size, platforms in PLATFORMS.items():
            entries = [m for m in media if m["name"].startswith("TYPE_") and
                       m["name"].endswith(f"_{size}")]
            self.assertEqual([m["name"] for m in entries],
                             [f"TYPE_{n.upper()}_{size}" for n in icons.NAMES])
            for name, entry in zip(icons.NAMES, entries):
                self.assertEqual(entry["type"], "raw")
                self.assertEqual(entry["file"], f"icons/types/{name}_{size}.pdc")
                self.assertEqual(entry["targetPlatforms"], platforms)

    def lint(self, shape, size=18):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory, f"icon_{size}.svg")
            source.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" '
                              f'viewBox="0 0 {size} {size}">{shape}</svg>')
            return icons.parse(source, size)

    def test_blank_sides_are_cut_off(self):
        data = icons.pdc([(0, 0xFF, 0xC0, 2, [(4.0, 2.0), (10.0, 8.0)])], 18)
        self.assertEqual(struct.unpack_from("<hh", data, 10), (8, 18))  # ink spans x 3-11
        self.assertEqual(struct.unpack_from("<h", data, 25), (4,))  # first x: (4 - 3 - 0.5) * 8

    def test_lint(self):
        line = '<polyline points="{}" fill="none" stroke="#000000" stroke-width="{}"/>'
        self.assertEqual(len(self.lint(line.format("2,2 8,5", 2))), 1)
        for points, width, message in (("2,2 7,4", 2, "angle"), ("2,2 2.25,9", 2, "grid"),
                                       ("0,2 9,2", 2, "out of bounds"),
                                       ("2,2 9,2", 3, "stroke width")):
            with self.assertRaisesRegex(ValueError, message):
                self.lint(line.format(points, width))
        with self.assertRaisesRegex(ValueError, "unsupported element"):
            self.lint('<circle cx="9" cy="9" r="3"/>')


if __name__ == "__main__":
    unittest.main()
