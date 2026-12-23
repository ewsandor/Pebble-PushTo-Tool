#!/usr/bin/env python3
"""Compile registered, attributed CSV catalogs into the watch resource."""

import argparse
import csv
import io
import json
import math
import re
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PACK_VERSION = 3
PACK_HEADER = struct.Struct("<4sBBH")
# offset, length, provider, flags, catalog ID
DIRECTORY_ENTRY = struct.Struct("<IIBBH")
# count, record size, records offset, strings offset, title, short title,
# hidden type mask, default_object (0)
CATALOG_HEADER = struct.Struct("<HHIIHHHH")
FIXED_RECORD = struct.Struct("<iihhhBBHH")
# kind, index, ID offset, name offset, object type
BODY_RECORD = struct.Struct("<BBHHB9x")
UNKNOWN_MAGNITUDE = -32768
# FixedRecord.flags bit 0: do not print the type label for this record (CSV `hide_type` = 1).
TYPE_HIDDEN = 0x01
PROVIDERS = {"fixed": 0, "solar_system": 1, "favorites": 3}
# A favorite is a 24-bit reference (catalog ID, object index): the index has 9 bits.
MAX_OBJECTS = 512
BODY_KINDS = {"sun": 0, "moon": 1, "planet": 2, "pluto": 3, "minor": 4}
CATALOG_FLAGS = {"bypass_filters": 0x01, "fast_mover": 0x02}
HIDDEN_BY_DEFAULT = 0x04
DEFAULT_VISIBILITY = ("shown", "hidden")
CATALOG_SLUG = re.compile(r"[a-z][a-z0-9_]{0,31}")
# Built-in catalog IDs are 1 to 0x7FFF; 0x8000 and up are left for catalogs made on the phone.
MAX_BUILTIN_ID = 0x7FFF
OBJECT_TYPES = {
    "star": 0,
    "galaxy": 1,
    "open_cluster": 2,
    "globular_cluster": 3,
    "nebula": 4,
    "planetary_nebula": 5,
    "constellation": 6,
    "other": 7,
    "double_star": 8,
    "asterism": 9,
    "planet": 10,
    "dwarf_planet": 11,
    "asteroid": 12,
    "moon": 13,
    "variable_star": 14,
    "multiple_star": 15,
}
# Label the watch shows for each type (src/c/services/l10n.c has the same strings). A common
# name equal to a label is rejected: a missing name is stored blank.
OBJECT_TYPE_LABELS = {
    "star": "Star",
    "galaxy": "Galaxy",
    "open_cluster": "Open cluster",
    "globular_cluster": "Globular cluster",
    "nebula": "Nebula",
    "planetary_nebula": "Planetary nebula",
    "constellation": "Constellation",
    "other": "Deep-sky object",
    "double_star": "Double star",
    "asterism": "Asterism",
    "planet": "Planet",
    "dwarf_planet": "Dwarf planet",
    "asteroid": "Asteroid",
    "moon": "Moon",
    "variable_star": "Variable star",
    "multiple_star": "Multiple star",
}
_LABEL_NAMES = {label.casefold() for label in OBJECT_TYPE_LABELS.values()}


def _number(value, label, minimum, maximum, default=None):
    if not value and default is not None:
        return default
    try:
        number = float(value)
    except ValueError as exc:
        raise ValueError(f"{label} must be a number") from exc
    if not math.isfinite(number) or not minimum <= number <= maximum:
        raise ValueError(f"{label} must be between {minimum} and {maximum}")
    return number


def catalog_id(slug):
    """Permanent catalog ID: 32-bit FNV-1a of the slug, xor-folded to 15 bits.

    Never change this: the watch keys saved selections by these IDs.
    """
    value = 0x811C9DC5
    for byte in slug.encode("ascii"):
        value = ((value ^ byte) * 0x01000193) & 0xFFFFFFFF
    return (value ^ (value >> 15) ^ (value >> 30)) & MAX_BUILTIN_ID


def _catalog_flags(path, value):
    flags = 0
    for name in filter(None, re.split(r"[\s,]+", value or "")):
        if name not in CATALOG_FLAGS:
            raise ValueError(f"{path}: unknown catalog flag {name!r}")
        flags |= CATALOG_FLAGS[name]
    return flags


def _hidden_types(path, value):
    mask = 0
    for name in filter(None, re.split(r"[\s,]+", value or "")):
        if name not in OBJECT_TYPES:
            raise ValueError(f"{path}: unknown object type {name!r} in hide_types")
        mask |= 1 << OBJECT_TYPES[name]
    return mask


def _default_hidden(path, value):
    value = value or "shown"
    if value not in DEFAULT_VISIBILITY:
        raise ValueError(f"{path}: unknown default {value!r}; use shown or hidden")
    return value == "hidden"


def _read_catalog(path):
    metadata = {}
    data = []
    with path.open(encoding="utf-8-sig", newline="") as source:
        for line in source:
            if line.startswith("#"):
                key, separator, value = line[1:].partition(":")
                if not separator or not value.strip():
                    raise ValueError(f"{path}: invalid metadata line {line.strip()!r}")
                key = key.strip()
                if key in metadata:
                    raise ValueError(f"{path}: duplicate metadata {key!r}")
                metadata[key] = value.strip()
            else:
                data.append(line)
    for key in ("id", "title", "short_title", "provider", "source", "license"):
        if not metadata.get(key):
            raise ValueError(f"{path}: missing {key} metadata")
    if not CATALOG_SLUG.fullmatch(metadata["id"]):
        raise ValueError(f"{path}: catalog id must be 1 to 32 of a-z, 0-9 and _, "
                         "starting with a letter")
    if not catalog_id(metadata["id"]):
        raise ValueError(f"{path}: catalog id {metadata['id']!r} hashes to 0; choose another")
    if metadata["provider"] not in PROVIDERS:
        raise ValueError(f"{path}: unknown provider {metadata['provider']!r}")
    for key, limit in (("title", 39), ("short_title", 23), ("source", 127)):
        if len(metadata[key].encode("utf-8")) > limit:
            raise ValueError(f"{path}: {key} exceeds {limit} UTF-8 bytes")
    if metadata["provider"] == "favorites":
        # The list lives on the phone and the watch: the catalog has a title and no records.
        if "".join(data).strip():
            raise ValueError(f"{path}: a favorites catalog has no records")
        return metadata, []
    reader = csv.DictReader(io.StringIO("".join(data)))
    if not reader.fieldnames or len(set(reader.fieldnames)) != len(reader.fieldnames):
        raise ValueError(f"{path}: missing or duplicate CSV columns")
    rows = list(reader)
    if not rows or len(rows) > MAX_OBJECTS:
        raise ValueError(f"{path}: catalog must contain 1 to {MAX_OBJECTS} objects "
                         "(a favorite refers to an object by a 9-bit index)")
    return metadata, rows


def _compile_catalog(path):
    metadata, rows = _read_catalog(path)
    strings = bytearray(b"\0")
    string_offsets = {"": 0}

    def intern(value):
        value = (value or "").strip()
        if "\0" in value:
            raise ValueError(f"{path}: NUL in a string")
        if value not in string_offsets:
            encoded = value.encode("utf-8") + b"\0"
            if len(strings) + len(encoded) > 65535:
                raise ValueError(f"{path}: string table exceeds 65535 bytes")
            string_offsets[value] = len(strings)
            strings.extend(encoded)
        return string_offsets[value]

    flags = _catalog_flags(path, metadata.get("flags"))
    hidden_types = _hidden_types(path, metadata.get("hide_types"))
    if _default_hidden(path, metadata.get("default")):
        flags |= HIDDEN_BY_DEFAULT
    title = intern(metadata["title"])
    short_title = intern(metadata["short_title"])
    provider = metadata["provider"]
    record_format = {"fixed": FIXED_RECORD, "solar_system": BODY_RECORD}.get(provider)
    records = bytearray()
    seen = set()
    for row_number, row in enumerate(rows, start=1):
        if None in row or any(value is None for value in row.values()):
            raise ValueError(f"{path}: malformed row {row_number}")
        object_id = row.get("id", "").strip()
        name = row.get("name", "").strip()
        if len(object_id.encode("utf-8")) > 31 or len(name.encode("utf-8")) > 63:
            raise ValueError(f"{path}: ID or name exceeds watch buffer in row {row_number}")
        if name.casefold() in _LABEL_NAMES:
            raise ValueError(f"{path}: name {name!r} in row {row_number} is an object "
                             "type label; leave a missing common name blank")
        identity = object_id or name
        if not identity or identity.casefold() in seen:
            raise ValueError(f"{path}: missing or duplicate object ID/name {identity!r}")
        seen.add(identity.casefold())
        id_offset, name_offset = intern(object_id), intern(name)
        if provider == "fixed":
            ra = _number(row.get("ra_deg", ""), "ra_deg", 0, 360)
            if ra == 360:
                raise ValueError(f"{path}: right ascension must be less than 360")
            dec = _number(row.get("dec_deg", ""), "dec_deg", -90, 90)
            pm_ra = _number(row.get("pm_ra_mas_yr", ""), "pm_ra_mas_yr",
                            -32768, 32767, 0)
            pm_dec = _number(row.get("pm_dec_mas_yr", ""), "pm_dec_mas_yr",
                             -32768, 32767, 0)
            mag = _number(row.get("mag", ""), "mag", -327.67, 327.67,
                          UNKNOWN_MAGNITUDE / 100)
            object_type = row.get("type", "").strip()
            if object_type not in OBJECT_TYPES:
                raise ValueError(f"{path}: unknown object type {object_type!r}")
            hide_type = row.get("hide_type", "").strip()
            if hide_type not in ("", "1"):
                raise ValueError(f"{path}: hide_type must be 1 or blank in row {row_number}")
            if hide_type == "1" and not name:
                raise ValueError(f"{path}: row {row_number} hides its type but has no name")
            records.extend(record_format.pack(
                round(ra * 3600000), round(dec * 3600000),
                round(pm_ra), round(pm_dec), round(mag * 100),
                OBJECT_TYPES[object_type], TYPE_HIDDEN if hide_type == "1" else 0,
                id_offset, name_offset))
        else:
            kind = row.get("kind", "").strip()
            if kind not in BODY_KINDS:
                raise ValueError(f"{path}: unknown body kind {kind!r}")
            index = _number(row.get("index", ""), "index", 0, 255)
            if not index.is_integer():
                raise ValueError(f"{path}: body index must be an integer")
            object_type = row.get("type", "").strip()
            if object_type not in OBJECT_TYPES:
                raise ValueError(f"{path}: unknown object type {object_type!r}")
            records.extend(record_format.pack(
                BODY_KINDS[kind], int(index), id_offset, name_offset,
                OBJECT_TYPES[object_type]))
    records_offset = CATALOG_HEADER.size
    strings_offset = records_offset + len(records)
    # A favorites catalog has no records: the watch takes its count from the list (record size 0).
    header = CATALOG_HEADER.pack(
        len(rows), record_format.size if rows else 0, records_offset, strings_offset,
        title, short_title, hidden_types, 0)
    return {"provider": PROVIDERS[provider], "flags": flags, "slug": metadata["id"],
            "id": catalog_id(metadata["id"]), "blob": header + records + strings}


def _write_credits(metadata, json_path, markdown_path):
    if json_path:
        credits = [{"id": catalog_id(item["id"]), "title": item["title"],
                    "short_title": item["short_title"],
                    "default_shown": not _default_hidden(item["id"], item.get("default")),
                    "source": item["source"], "license": item["license"]}
                   for item in metadata]
        Path(json_path).parent.mkdir(parents=True, exist_ok=True)
        Path(json_path).write_text(json.dumps(credits, ensure_ascii=False, indent=2) + "\n",
                                   encoding="utf-8")
    if markdown_path:
        def cell(text):
            return text.replace("|", r"\|")

        rows = "\n".join(
            f"| {cell(item['title'])} | {cell(item['source'])} | {cell(item['license'])} |"
            for item in metadata
        )
        document = """\
# Credits and source terms

Generated by `tools/build_catalogs.py` from the catalog headers. Edit the headers,
not this file, to update catalog credits.

Catalog data are included for personal and scientific use only. Review each
source's terms before any other use. The project's MIT code license does not
apply to third-party data.

## Registered catalogs

| Catalog | Source | Stated terms |
|---|---|---|
""" + rows + """

## Other sources and acknowledgements

- Jean Meeus, *Astronomical Algorithms*, 2nd edition (1998); lunar theory
  ELP-2000/82 by Chapront-Touze and Chapront; Pluto series after Goffin,
  Meeus and Steyaert.
- D. A. Vallado, P. Crawford, R. Hujsak and T. S. Kelso, *Revisiting Spacetrack
  Report #3*, AIAA 2006-6753 (the SGP4 satellite propagator). The SGP4
  verification vectors in `test/astro/data` (`SGP4-VER.TLE`, `tcppver.out`) come
  from that publication's code distribution, via
  [python-sgp4](https://github.com/brandon-rhodes/python-sgp4).
- [OpenNGC](https://github.com/mattiaverga/OpenNGC) v20260501, Mattia Verga and
  contributors (CC-BY-SA-4.0): the complete NGC/IC catalog bundled in the phone app
  (`catalogs/openngc.csv`, reduced from `NGC.csv`; objects also in RASC Finest NGC or Caldwell
  use those catalogs' data).
- CelesTrak (celestrak.org), Dr. T. S. Kelso: GP orbital data in OMM form, from the US
  Space Force 18th Space Defense Squadron. The phone downloads it only when satellites are
  turned on; it is not bundled. The sample element sets in `test/astro/data/satellites` come
  from the same source.
- P. Bretagnon and G. Francou, VSOP87, Astronomy & Astrophysics 202 (1988),
  309; IMCCE / Paris Observatory, distributed by CDS/VizieR VI/81.
- NASA/JPL Solar System Dynamics: Horizons and Small-Body Database. The
  retrieval date for the bundled orbital elements was not recorded. Horizons trajectories of
  the ISS and Hubble (TLE-based) are the reference for the satellite accuracy model; they are
  in `test/astro/data/satellites`.
- D. Hoffleit and W. H. Warren Jr., Yale Bright Star Catalogue, 5th revised
  edition (1991), via NASA HEASARC; IAU Working Group on Star Names.
- A. Hirshfeld and R. W. Sinnott, *Sky Catalogue 2000.0* (1985), via NASA
  HEASARC Messier; NGC 2000.0, Sky Publishing.
- IAU constellation boundaries, E. Delporte (1930), digitized by A. C.
  Davenhall and S. K. Leggett (1989), CDS/VizieR VI/49; constellation names
  from Astropy.
- IERS Bulletin C; F. Espenak and J. Meeus, NASA/TP-2006-214141 (delta T).
- Lunar and Pluto coefficient tables adapted from Sonia Keys' Meeus
  implementation; see [its MIT license](LICENSES/soniakeys-meeus.txt).
- Status icons from Pebble/Rebble
  [iconography](https://github.com/pebble-dev/iconography), resized and
  recolored; see [Apache-2.0 terms](LICENSES/pebble-iconography.txt).
- Settings page generated by [Clay for Pebble](https://github.com/pebble-dev/clay)
  (`@rebble/clay`); see [its MIT license](LICENSES/rebble-clay.txt).
- `astro_sqrt` and `astro_atan2` are ports of fdlibm (Sun Microsystems, 1993);
  see [its notice](LICENSES/fdlibm.txt).
- Weather is supplied at runtime by the user's Pebble weather plugin.
See the [design](docs/design/13-dependencies-data-sources-and-attribution.md)
for further source references.
"""
        Path(markdown_path).write_text(document, encoding="utf-8")


def build(registry_path, output_path, json_path=None, markdown_path=None):
    registry_path = Path(registry_path)
    registry = json.loads(registry_path.read_text(encoding="utf-8"))
    names = registry.get("catalogs")
    if not isinstance(names, list) or not 1 <= len(names) <= 255:
        raise ValueError("registry must contain 1 to 255 catalogs")
    if any(not isinstance(name, str) or Path(name).name != name for name in names):
        raise ValueError("registry entries must be unique local CSV filenames")
    if len(set(names)) != len(names):
        raise ValueError("registry entries must be unique local CSV filenames")
    catalogs = [_compile_catalog(registry_path.parent / name) for name in names]
    owners = {}
    for name, catalog in zip(names, catalogs):
        other = owners.setdefault(catalog["id"], (name, catalog["slug"]))
        if other != (name, catalog["slug"]):
            relation = "duplicate catalog id" if other[1] == catalog["slug"] else \
                "catalog id hash collision"
            raise ValueError(f"{name}: {relation} with {other[0]} "
                             f"({catalog['slug']!r}, {other[1]!r}); choose another id")
    # The watch finds the Favorites catalog by its provider and cycles to it last.
    favorites = [i for i, catalog in enumerate(catalogs) if catalog["provider"] == PROVIDERS["favorites"]]
    if favorites and favorites != [len(catalogs) - 1]:
        raise ValueError("the favorites catalog must be the only one and the last in the registry")
    offset = PACK_HEADER.size + DIRECTORY_ENTRY.size * len(catalogs)
    entries = bytearray()
    blobs = bytearray()
    for catalog in catalogs:
        blob = catalog["blob"]
        entries.extend(DIRECTORY_ENTRY.pack(offset, len(blob), catalog["provider"],
                                            catalog["flags"], catalog["id"]))
        blobs.extend(blob)
        offset += len(blob)
    output_path = Path(output_path)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(PACK_HEADER.pack(b"ASCP", PACK_VERSION, len(catalogs), 0) +
                            entries + blobs)
    if json_path or markdown_path:
        metadata = [_read_catalog(registry_path.parent / name)[0] for name in names]
        _write_credits(metadata, json_path, markdown_path)
    return len(catalogs), offset


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--registry", type=Path, default=ROOT / "catalogs/catalogs.json")
    parser.add_argument("--output", type=Path, default=ROOT / "resources/catalogs.bin")
    parser.add_argument("--credits-json", type=Path)
    parser.add_argument("--credits-md", type=Path)
    args = parser.parse_args()
    try:
        count, size = build(args.registry, args.output, args.credits_json, args.credits_md)
    except (OSError, ValueError, json.JSONDecodeError, struct.error) as exc:
        parser.exit(1, f"catalog build failed: {exc}\n")
    print(f"Built {count} catalogs ({size} bytes): {args.output}")


if __name__ == "__main__":
    main()
