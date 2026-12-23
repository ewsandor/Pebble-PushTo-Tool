#!/usr/bin/env python3
"""Lint the object type icons and convert them to Pebble Draw Command (PDC) images.

Sources are assets/icons/types/<name>_<size>.svg, written by hand for their pixel size; output
is resources/icons/types/<name>_<size>.pdc, which is committed. No third-party packages.

The SVGs use only <polyline> and <polygon>. An SVG coordinate is the pixel edge grid, and PDC
precise paths address pixel centers, so every coordinate is written 0.5 px lower.

Blank columns at the sides are cut off (the image is as wide as its drawing), so that the app
can put text the same distance from every icon. The height stays the size of the icon.
"""
import argparse
from math import ceil, floor, gcd
from pathlib import Path
import struct
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets" / "icons" / "types"
OUTPUT = ROOT / "resources" / "icons" / "types"

# The order of the resources in package.json, which src/c/ui/main_window.c indexes: the catalog
# object type codes 0-16 (DESIGN section 8.3), then the Sun and the planets, which have their own
# icons (no Earth).
NAMES = (
    "star", "galaxy", "open_cluster", "globular_cluster", "nebula", "planetary_nebula",
    "constellation", "other", "double_star", "asterism", "planet", "dwarf_planet", "asteroid",
    "moon", "variable_star", "multiple_star", "satellite",
    "sun", "mercury", "venus", "mars", "jupiter", "saturn", "uranus", "neptune")
# Size: the stroke width of its outlines. 1 px is also allowed, for thin lines and dots.
SIZES = {18: 2, 25: 2, 50: 3}

# The Pebble style guide's angles, as reduced (dx, dy): 0, 90, 45, 1:2 and 1:3 slopes.
ANGLES = {(0, 1), (1, 0), (1, 1), (1, 2), (2, 1), (1, 3), (3, 1)}
# GColor8 values.
COLORS = {"none": 0x00, "#000000": 0xC0, "#FFFFFF": 0xFF}
# PDC command type of a path with coordinates in 1/8 px.
PRECISE_PATH = 3


def parse(source, size):
    """The shapes of an SVG as (open, fill, stroke, width, points), linted."""
    def fail(message):
        raise ValueError(f"{source.name}: {message}")

    root = ET.parse(source).getroot()
    if root.get("viewBox") != f"0 0 {size} {size}":
        fail(f"viewBox must be 0 0 {size} {size}")
    shapes = []
    for element in root:
        tag = element.tag.rsplit("}", 1)[-1]
        if tag not in ("polyline", "polygon"):
            fail(f"unsupported element {tag}")
        if "transform" in element.attrib or "style" in element.attrib:
            fail("transform and style are not supported")
        is_open = tag == "polyline"
        fill = element.get("fill", "#000000")
        stroke = element.get("stroke", "none")
        if fill not in COLORS or stroke not in COLORS:
            fail("only black, white and none are supported")
        width = 0 if stroke == "none" else int(element.get("stroke-width", "1"))
        if width not in (0, 1, SIZES[size]):
            fail(f"stroke width {width} at {size} px")
        points = [tuple(map(float, point.split(",")))
                  for point in element.get("points", "").split()]
        if not points:
            fail(f"{tag} without points")
        margin = width / 2
        for point in points:
            for value in point:
                if value * 2 != int(value * 2):
                    fail(f"{value:g} is not on the half-pixel grid")
                if not margin <= value <= size - margin:
                    fail(f"{value:g} is out of bounds")
        ends = points[1:] + ([] if is_open else points[:1])
        for (ax, ay), (bx, by) in zip(points, ends):
            dx, dy = int(abs(bx - ax) * 2), int(abs(by - ay) * 2)
            divisor = gcd(dx, dy)
            if divisor and (dx // divisor, dy // divisor) not in ANGLES:
                fail(f"angle of the line from {ax:g},{ay:g} to {bx:g},{by:g}")
        shapes.append((is_open, COLORS[fill], COLORS[stroke], width, points))
    if not shapes:
        fail("no shapes")
    return shapes


def pdc(shapes, size):
    """A PDC image (version 1) of the parsed shapes."""
    left = floor(min(x - width / 2 for *_, width, points in shapes for x, _ in points))
    right = ceil(max(x + width / 2 for *_, width, points in shapes for x, _ in points))
    body = struct.pack("<BBhhH", 1, 0, right - left, size, len(shapes))
    for is_open, fill, stroke, width, points in shapes:
        body += struct.pack("<BBBBBHH", PRECISE_PATH, 0, stroke, width, fill, is_open,
                            len(points))
        for x, y in points:
            body += struct.pack("<hh", round((x - left - 0.5) * 8), round((y - 0.5) * 8))
    return b"PDCI" + struct.pack("<I", len(body)) + body


def build():
    """{file name: PDC bytes} for every icon and size."""
    return {f"{name}_{size}.pdc": pdc(parse(SOURCE / f"{name}_{size}.svg", size), size)
            for name in NAMES for size in SIZES}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    try:
        images = build()
    except ValueError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    args.output.mkdir(parents=True, exist_ok=True)
    for name, data in images.items():
        (args.output / name).write_bytes(data)
    print(f"{len(images)} icons, {sum(map(len, images.values()))} B")
    return 0


if __name__ == "__main__":
    sys.exit(main())
