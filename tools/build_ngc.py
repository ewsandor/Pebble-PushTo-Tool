#!/usr/bin/env python3
"""Write resources/generated/ngc.json, the NGC/IC data src/pkjs/ngc.js looks objects up in.

catalogs/openngc.csv (tools/fetch_catalogs.py) supplies every object. An object that is also in
RASC Finest NGC or Caldwell takes that catalog's position, magnitude, type, name and hide_type,
so it is the same in every list.

Format: {"types": [name, ...], "names": {"NGC 891": "..."}, "ngc": "...", "ic": "..."}. "ngc"
and "ic" hold one fixed-width record per number, starting at 1, all in base 36: right ascension
(4 digits, millidegrees), declination + 90 degrees (4, millidegrees), 100 * magnitude + 1000 (3;
"zzz" if unknown) and the type index, plus 16 if the type label is not shown (1). A number with
no object is all "-".
"""
import argparse
import csv
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_catalogs  # noqa: E402
import fetch_catalogs  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
# Later files win; RASC Finest NGC and Caldwell agree on the objects they share.
OVERRIDES = ("caldwell.csv", "rasc_finest_ngc.csv")
RECORD_SIZE = 12
MAGNITUDE_OFFSET = 1000
TYPE_HIDDEN_BIT = 16
DIGITS = "0123456789abcdefghijklmnopqrstuvwxyz"


def base36(value, width):
    if not 0 <= value < 36 ** width:
        raise ValueError(f"{value} does not fit {width} base-36 digits")
    text = ""
    for _ in range(width):
        value, digit = divmod(value, 36)
        text = DIGITS[digit] + text
    return text


def _rows(path):
    with path.open(encoding="utf-8-sig", newline="") as source:
        return list(csv.DictReader(line for line in source if not line.startswith("#")))


def objects(source, overrides):
    """{id: row} for every NGC/IC object, duplicates and the other catalogs applied."""
    data, same_as = {}, {}
    for row in _rows(source):
        if row["same_as"]:
            same_as[row["id"]] = row["same_as"]
        else:
            row["hide_type"] = "1" if fetch_catalogs.type_hidden(
                row["id"], row["name"], row["type"]) else ""
            data[row["id"]] = row
    curated = {}
    for path in overrides:
        curated.update({row["id"]: row for row in _rows(path)
                        if row["id"] in data or row["id"] in same_as})
    # A curated duplicate (Caldwell's NGC 6885) also describes the object it repeats.
    for identifier, row in list(curated.items()):
        curated.setdefault(same_as.get(identifier, identifier), row)
    data.update(curated)
    for identifier, target in same_as.items():
        data.setdefault(identifier, data[target])
    return data


def encode(data):
    types = sorted({row["type"] for row in data.values()},
                   key=build_catalogs.OBJECT_TYPES.__getitem__)
    names = {}
    result = {"types": types, "names": names}
    for prefix, count in fetch_catalogs.NGC_IC_LIMITS.items():
        records = []
        for number in range(1, count + 1):
            identifier = f"{prefix} {number}"
            row = data.get(identifier)
            if row is None:
                records.append("-" * RECORD_SIZE)
                continue
            name = row["name"].strip()
            if name:
                if len(name.encode("utf-8")) > 63 or name.casefold() in build_catalogs._LABEL_NAMES:
                    raise ValueError(f"{identifier}: unusable name {name!r}")
                names[identifier] = name
            kind = types.index(row["type"]) + (TYPE_HIDDEN_BIT if row["hide_type"] else 0)
            magnitude = "zzz" if not row["mag"] else base36(
                round(float(row["mag"]) * 100) + MAGNITUDE_OFFSET, 3)
            records.append(base36(round(float(row["ra_deg"]) * 1000) % 360000, 4) +
                           base36(round(float(row["dec_deg"]) * 1000) + 90000, 4) +
                           magnitude + base36(kind, 1))
        result[prefix.lower()] = "".join(records)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT / "catalogs/openngc.csv")
    parser.add_argument("--output", type=Path, default=ROOT / "resources/generated/ngc.json")
    args = parser.parse_args()
    data = encode(objects(args.source, [ROOT / "catalogs" / name for name in OVERRIDES]))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(data, ensure_ascii=False, separators=(",", ":")) + "\n",
                           encoding="utf-8")
    print(f"Built NGC/IC data ({args.output.stat().st_size} bytes): {args.output}")


if __name__ == "__main__":
    main()
