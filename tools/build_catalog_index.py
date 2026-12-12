#!/usr/bin/env python3
"""Write resources/generated/catalog_index.json for the phone side of Favorites (#7).

The phone app (src/pkjs/favorites.js) stores a favorite as a catalog ID and an object ID and
sends the watch a reference made of the catalog ID and the object's position in its catalog. This
index tells it which object sits at each position, in the registry (pack) order that
tools/build_catalogs.py uses. The Favorites catalog itself (provider "favorites") has no objects
and is left out.

Format: {"catalogs": [{"id": <catalog ID>, "slug": "...", "title": "...",
                       "objects": [["M31", "Andromeda Galaxy"], ...]}]}
An object's ID is the CSV `id`, or its name when the ID is blank (as in the pack).
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_catalogs  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SKIPPED_PROVIDERS = ("favorites",)


def _provider(path):
    """The `# provider:` header of a catalog CSV, or None."""
    with path.open(encoding="utf-8-sig", newline="") as source:
        for line in source:
            if not line.startswith("#"):
                break
            key, _, value = line[1:].partition(":")
            if key.strip() == "provider":
                return value.strip()
    return None


def build(registry_path):
    registry_path = Path(registry_path)
    registry = json.loads(registry_path.read_text(encoding="utf-8"))
    catalogs = []
    for name in registry["catalogs"]:
        path = registry_path.parent / name
        if _provider(path) in SKIPPED_PROVIDERS:
            continue
        metadata, rows = build_catalogs._read_catalog(path)
        objects = []
        for row in rows:
            object_id = row.get("id", "").strip()
            objects.append([object_id or row.get("name", "").strip(), row.get("name", "").strip()])
        catalogs.append({"id": build_catalogs.catalog_id(metadata["id"]), "slug": metadata["id"],
                         "title": metadata["title"], "objects": objects})
    return {"catalogs": catalogs}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--registry", type=Path, default=ROOT / "catalogs/catalogs.json")
    parser.add_argument("--output", type=Path,
                        default=ROOT / "resources/generated/catalog_index.json")
    args = parser.parse_args()
    try:
        index = build(args.registry)
    except (OSError, ValueError, KeyError, json.JSONDecodeError) as exc:
        parser.exit(1, f"catalog index build failed: {exc}\n")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(index, ensure_ascii=False, separators=(",", ":")) + "\n"
    args.output.write_text(text, encoding="utf-8")
    print(f"Built catalog index of {len(index['catalogs'])} catalogs "
          f"({len(text.encode('utf-8'))} bytes): {args.output}")


if __name__ == "__main__":
    main()
