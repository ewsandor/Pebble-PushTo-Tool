import importlib.util
import json
import re
import struct
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("build_catalogs", ROOT / "tools/build_catalogs.py")
builder = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(builder)

HEADER = """\
# id: test
# title: Test catalog
# short_title: Test
# provider: fixed
# source: Test source
# license: CC0-1.0
id,name,ra_deg,dec_deg,pm_ra_mas_yr,pm_dec_mas_yr,mag,type
"""


class CatalogBuilderTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        (self.root / "catalogs.json").write_text(
            json.dumps({"catalogs": ["test.csv"]}), encoding="utf-8")
        self.catalog = self.root / "test.csv"

    def build(self, content):
        self.catalog.write_text(content, encoding="utf-8")
        output = self.root / "pack.bin"
        builder.build(self.root / "catalogs.json", output)
        return output.read_bytes()

    def test_round_trip_offsets_and_unknown_magnitude(self):
        pack = self.build(HEADER + "A,Alpha,12.5,-30,4,-5,,star\n")
        self.assertEqual(struct.unpack_from("<4sBBH", pack), (b"ASCP", 3, 1, 0))
        offset, length, provider, flags, catalog_id = struct.unpack_from("<IIBBH", pack, 8)
        self.assertEqual((provider, flags, catalog_id), (0, 0, builder.catalog_id("test")))
        self.assertEqual(offset + length, len(pack))
        count, size, records, strings, title, _, hidden, reserved = struct.unpack_from(
            "<HHIIHHHH", pack, offset)
        self.assertEqual((count, size), (1, 20))
        self.assertEqual((records, hidden, reserved), (20, 0, 0))
        record = struct.unpack_from("<iihhhBBHH", pack, offset + records)
        self.assertEqual(record[:7], (45000000, -108000000, 4, -5, -32768, 0, 0))
        table = pack[offset + strings:offset + length]
        self.assertEqual(table[title:].split(b"\0", 1)[0], b"Test catalog")
        self.assertEqual(table[record[7]:].split(b"\0", 1)[0], b"A")
        self.assertEqual(table[record[8]:].split(b"\0", 1)[0], b"Alpha")
        self.assertNotIn(b"Test source", table)

    def test_object_limit_is_512_for_the_favorite_reference(self):
        row = "S{},,{},0,,,,star\n"
        self.build(HEADER + "".join(row.format(n, n % 360) for n in range(512)))
        with self.assertRaisesRegex(ValueError, "1 to 512 objects"):
            self.build(HEADER + "".join(row.format(n, n % 360) for n in range(513)))

    def test_favorites_catalog_has_no_records(self):
        text = HEADER.replace("provider: fixed", "provider: favorites").replace(
            "# provider", "# flags: bypass_filters\n# provider")
        text = text.rsplit("id,name", 1)[0]
        pack = self.build(text)
        offset, length, provider, flags, catalog_id = struct.unpack_from("<IIBBH", pack, 8)
        self.assertEqual((provider, flags), (3, 0x01))
        count, size, records, strings, title, short, hidden, _ = struct.unpack_from(
            "<HHIIHHHH", pack, offset)
        self.assertEqual((count, size, records, strings), (0, 0, 20, 20))
        self.assertEqual(offset + length, len(pack))
        table = pack[offset + strings:offset + length]
        self.assertEqual(table[title:].split(b"\0", 1)[0], b"Test catalog")
        # Records are accepted only without a favorites provider, and the reverse.
        with self.assertRaisesRegex(ValueError, "no records"):
            self.build(text + "A,Alpha,12.5,-30,4,-5,,star\n")
        with self.assertRaisesRegex(ValueError, "1 to 512 objects"):
            self.build(HEADER)

    def test_favorites_must_be_the_last_catalog(self):
        favorites = HEADER.replace("# id: test", "# id: favs").replace(
            "provider: fixed", "provider: favorites").rsplit("id,name", 1)[0]
        (self.root / "favs.csv").write_text(favorites, encoding="utf-8")
        self.catalog.write_text(HEADER + "A,,1,0,,,,star\n", encoding="utf-8")
        for names in (["favs.csv", "test.csv"], ["favs.csv", "favs.csv"]):
            (self.root / "catalogs.json").write_text(
                json.dumps({"catalogs": names}), encoding="utf-8")
            with self.assertRaises(ValueError):
                builder.build(self.root / "catalogs.json", self.root / "pack.bin")
        (self.root / "catalogs.json").write_text(
            json.dumps({"catalogs": ["test.csv", "favs.csv"]}), encoding="utf-8")
        builder.build(self.root / "catalogs.json", self.root / "pack.bin")

    def test_type_codes_are_stable_and_fit_the_mask(self):
        self.assertEqual(builder.CATALOG_HEADER.size, 20)
        self.assertEqual(builder.BODY_RECORD.size, 16)
        self.assertEqual(sorted(builder.OBJECT_TYPES.values()), list(range(16)))
        self.assertEqual({name: builder.OBJECT_TYPES[name] for name in (
            "star", "galaxy", "open_cluster", "globular_cluster", "nebula",
            "planetary_nebula", "constellation", "other", "double_star", "asterism")},
            dict(zip(("star", "galaxy", "open_cluster", "globular_cluster", "nebula",
                      "planetary_nebula", "constellation", "other", "double_star",
                      "asterism"), range(10))))
        self.assertEqual([builder.OBJECT_TYPES[n] for n in (
            "planet", "dwarf_planet", "asteroid", "moon", "variable_star",
            "multiple_star")], list(range(10, 16)))
        self.assertEqual(set(builder.OBJECT_TYPE_LABELS), set(builder.OBJECT_TYPES))

    def test_hide_types_sets_the_header_mask(self):
        def mask(header_line):
            text = HEADER.replace("# license", header_line + "# license")
            pack = self.build(text + "A,Alpha,1,0,,,,star\n")
            offset = struct.unpack_from("<IIBBH", pack, 8)[0]
            return struct.unpack_from("<HHIIHHHH", pack, offset)[6]

        self.assertEqual(mask(""), 0)
        self.assertEqual(mask("# hide_types: star\n"), 1)
        self.assertEqual(mask("# hide_types: planet, moon, star\n"),
                         (1 << 10) | (1 << 13) | 1)
        self.assertEqual(mask("# hide_types: multiple_star double_star\n"),
                         (1 << 15) | (1 << 8))
        with self.assertRaisesRegex(ValueError, "unknown object type 'comet'"):
            mask("# hide_types: star, comet\n")

    def test_hide_type_column_sets_the_record_flag(self):
        text = HEADER.rstrip("\n") + ",hide_type\n"
        pack = self.build(text + "A,Andromeda Galaxy,1,0,,,,galaxy,1\nB,Other,2,0,,,,galaxy,\n"
                          "C,,3,0,,,,galaxy,\n")
        offset = struct.unpack_from("<IIBBH", pack, 8)[0]
        records = struct.unpack_from("<HHIIHHHH", pack, offset)[2]
        flags = [struct.unpack_from("<iihhhBBHH", pack, offset + records + 20 * i)[6]
                 for i in range(3)]
        self.assertEqual(flags, [builder.TYPE_HIDDEN, 0, 0])
        self.assertEqual(builder.TYPE_HIDDEN, 1)
        # An absent column leaves every flag clear.
        pack = self.build(HEADER + "A,Andromeda Galaxy,1,0,,,,galaxy\n")
        self.assertEqual(struct.unpack_from("<iihhhBBHH", pack, offset + records)[6], 0)
        for bad in ("2", "0", "yes"):
            with self.assertRaisesRegex(ValueError, "hide_type must be 1 or blank"):
                self.build(text + f"A,Andromeda Galaxy,1,0,,,,galaxy,{bad}\n")
        with self.assertRaisesRegex(ValueError, "hides its type but has no name"):
            self.build(text + "A,,1,0,,,,galaxy,1\n")

    def test_rejects_a_name_equal_to_a_type_label(self):
        with self.assertRaisesRegex(ValueError, "type label"):
            self.build(HEADER + "A,globular CLUSTER,1,0,,,,globular_cluster\n")
        self.build(HEADER + "A,,1,0,,,,globular_cluster\n")
        with self.assertRaisesRegex(ValueError, "type label"):
            self.build("\n".join(("# id: bodies", "# title: Bodies", "# short_title: Bodies",
                                   "# provider: solar_system", "# source: Test",
                                   "# license: CC0-1.0", "id,name,kind,index,type",
                                   ",Moon,moon,0,moon", "")))

    def test_solar_system_records_carry_the_type(self):
        body = "\n".join(("# id: bodies", "# title: Bodies", "# short_title: Bodies",
                          "# provider: solar_system", "# source: Test", "# license: CC0-1.0",
                          "id,name,kind,index,type", "Moon,,moon,0,moon",
                          "Ceres,,minor,2,dwarf_planet", ""))
        pack = self.build(body)
        offset = struct.unpack_from("<IIBBH", pack, 8)[0]
        header = struct.unpack_from("<HHIIHHHH", pack, offset)
        self.assertEqual(header[:2], (2, 16))
        records = [struct.unpack_from("<BBHHB9x", pack, offset + header[2] + 16 * i)
                   for i in range(2)]
        self.assertEqual([(r[0], r[1], r[4]) for r in records], [(1, 0, 13), (4, 2, 11)])
        with self.assertRaisesRegex(ValueError, "unknown object type"):
            self.build(body.replace("moon\n", "satellite\n"))
        with self.assertRaisesRegex(ValueError, "unknown object type"):
            self.build("\n".join(body.split("\n")[:6] + ["id,name,kind,index", "Moon,,moon,0", ""]))

    def test_rejects_invalid_coordinates_and_duplicates(self):
        with self.assertRaisesRegex(ValueError, "ra_deg"):
            self.build(HEADER + "A,,361,0,,,,star\n")
        with self.assertRaisesRegex(ValueError, "duplicate"):
            self.build(HEADER + "A,,1,0,,,,star\na,,2,0,,,,star\n")

    def test_requires_source_and_rejects_path_traversal(self):
        with self.assertRaisesRegex(ValueError, "missing source"):
            self.build(HEADER.replace("# source: Test source\n", "") +
                       "A,,1,0,,,,star\n")
        (self.root / "catalogs.json").write_text(
            json.dumps({"catalogs": ["../outside.csv"]}), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "local CSV"):
            builder.build(self.root / "catalogs.json", self.root / "pack.bin")

    def test_registered_source_metadata_is_used_for_credits(self):
        self.catalog.write_text(HEADER + "A,,1,0,,,,star\n", encoding="utf-8")
        companion = self.root / "generated" / "credits.json"
        document = self.root / "CREDITS.md"
        builder.build(self.root / "catalogs.json", self.root / "pack.bin",
                      companion, document)
        self.assertEqual(json.loads(companion.read_text(encoding="utf-8")), [{
            "id": builder.catalog_id("test"), "title": "Test catalog", "short_title": "Test",
            "default_shown": True, "source": "Test source", "license": "CC0-1.0"
        }])
        self.assertIn("| Test catalog | Test source | CC0-1.0 |",
                      document.read_text(encoding="utf-8"))

    def test_rejects_strings_that_do_not_fit_watch_buffers(self):
        with self.assertRaisesRegex(ValueError, "ID or name exceeds"):
            self.build(HEADER + ("A" * 32) + ",,1,0,,,,star\n")
        with self.assertRaisesRegex(ValueError, "source exceeds"):
            self.build(HEADER.replace("Test source", "x" * 128) +
                       "A,,1,0,,,,star\n")


class CatalogIdTests(unittest.TestCase):
    """Catalog IDs key saved selections on the watch, so they must never change."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)

    def write(self, name, slug, flags=None):
        header = HEADER.replace("# id: test", f"# id: {slug}")
        if flags is not None:
            header = f"# flags: {flags}\n" + header
        (self.root / name).write_text(header + "A,,1,0,,,,star\n", encoding="utf-8")

    def build(self, *names):
        (self.root / "catalogs.json").write_text(
            json.dumps({"catalogs": list(names)}), encoding="utf-8")
        pack = self.root / "pack.bin"
        builder.build(self.root / "catalogs.json", pack)
        data = pack.read_bytes()
        return [struct.unpack_from("<IIBBH", data, 8 + 12 * i)[3:]
                for i in range(data[5])]

    def test_id_algorithm_is_frozen(self):
        # FNV-1a 32-bit, folded to 15 bits. Changing it would orphan every saved selection.
        self.assertEqual(builder.catalog_id("messier"), 0x26C5)
        self.assertEqual(builder.catalog_id("a"), 0x6137)

    def test_ids_follow_catalogs_when_registry_is_reordered(self):
        self.write("one.csv", "one")
        self.write("two.csv", "two", "bypass_filters, fast_mover")
        forward = self.build("one.csv", "two.csv")
        self.assertEqual(forward, [(0, builder.catalog_id("one")),
                                   (0x03, builder.catalog_id("two"))])
        self.assertEqual(self.build("two.csv", "one.csv"), forward[::-1])

    def test_flags_are_parsed_and_validated(self):
        self.write("one.csv", "one", "bypass_filters")
        self.assertEqual(self.build("one.csv"), [(0x01, builder.catalog_id("one"))])
        self.write("one.csv", "one", "fast_mover")
        self.assertEqual(self.build("one.csv")[0][0], 0x02)
        self.write("one.csv", "one", "bypass_filters sparkly")
        with self.assertRaisesRegex(ValueError, "unknown catalog flag 'sparkly'"):
            self.build("one.csv")

    def test_default_header_sets_hidden_by_default_flag(self):
        def build(value):
            header = HEADER.replace("# provider", f"# default: {value}\n# provider") \
                if value else HEADER
            (self.root / "one.csv").write_text(header + "A,,1,0,,,,star\n", encoding="utf-8")
            return self.build("one.csv")[0][0]

        self.assertEqual(build(None), 0)
        self.assertEqual(build("shown"), 0)
        self.assertEqual(build("hidden"), 0x04)
        # Combines with the other flags and is not set by them.
        (self.root / "one.csv").write_text(
            "# flags: bypass_filters\n# default: hidden\n" + HEADER + "A,,1,0,,,,star\n",
            encoding="utf-8")
        self.assertEqual(self.build("one.csv")[0][0], 0x05)
        with self.assertRaisesRegex(ValueError, "unknown default 'sometimes'"):
            build("sometimes")
        with self.assertRaisesRegex(ValueError, "duplicate metadata 'default'"):
            (self.root / "one.csv").write_text(
                "# default: hidden\n# default: shown\n" + HEADER + "A,,1,0,,,,star\n",
                encoding="utf-8")
            self.build("one.csv")

    def test_credits_list_ids_titles_and_defaults_in_pack_order(self):
        for name, slug, default in (("one.csv", "one", "hidden"), ("two.csv", "two", "shown")):
            header = HEADER.replace("# id: test", f"# id: {slug}") \
                           .replace("# provider", f"# default: {default}\n# provider")
            (self.root / name).write_text(header + "A,,1,0,,,,star\n", encoding="utf-8")
        (self.root / "catalogs.json").write_text(
            json.dumps({"catalogs": ["two.csv", "one.csv"]}), encoding="utf-8")
        credits = self.root / "credits.json"
        builder.build(self.root / "catalogs.json", self.root / "pack.bin", credits)
        entries = json.loads(credits.read_text(encoding="utf-8"))
        self.assertEqual([(e["id"], e["default_shown"]) for e in entries],
                         [(builder.catalog_id("two"), True), (builder.catalog_id("one"), False)])
        self.assertEqual(entries[0]["short_title"], "Test")

    def test_registered_defaults(self):
        registry = json.loads((ROOT / "catalogs/catalogs.json").read_text(encoding="utf-8"))
        hidden = {builder._read_catalog(ROOT / "catalogs" / name)[0]["id"]
                  for name in registry["catalogs"]
                  if builder._read_catalog(ROOT / "catalogs" / name)[0].get("default") == "hidden"}
        self.assertEqual(hidden, {"rasc_finest_ngc", "caldwell", "constellations"})

    def test_registered_favorites_catalog_is_last_and_references_fit(self):
        registry = json.loads((ROOT / "catalogs/catalogs.json").read_text(encoding="utf-8"))
        names = registry["catalogs"]
        self.assertEqual(names[-1], "favorites.csv")
        metadata = builder._read_catalog(ROOT / "catalogs" / "favorites.csv")[0]
        self.assertEqual((metadata["id"], metadata["provider"], metadata["flags"],
                          metadata.get("default")),
                         ("favorites", "favorites", "bypass_filters", "shown"))
        self.assertEqual([n for n in names if builder._read_catalog(
            ROOT / "catalogs" / n)[0]["provider"] == "favorites"], ["favorites.csv"])
        for name in names[:-1]:
            self.assertLessEqual(len(builder._read_catalog(ROOT / "catalogs" / name)[1]), 512)
        # A reference is catalog_id | index << 15 in 24 bits.
        self.assertLess(builder.MAX_BUILTIN_ID, 1 << 15)
        self.assertEqual(builder.MAX_OBJECTS, 1 << 9)

    def test_rejects_missing_invalid_and_duplicate_ids(self):
        (self.root / "none.csv").write_text(
            HEADER.replace("# id: test\n", "") + "A,,1,0,,,,star\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "missing id"):
            self.build("none.csv")
        for slug in ("Messier", "1st", "with-dash", "x" * 33):
            self.write("bad.csv", slug)
            with self.assertRaisesRegex(ValueError, "catalog id must be"):
                self.build("bad.csv")
        self.write("one.csv", "same")
        self.write("two.csv", "same")
        with self.assertRaisesRegex(ValueError, "two.csv: duplicate catalog id with one.csv"):
            self.build("one.csv", "two.csv")

    def test_rejects_hash_collisions(self):
        seen = {}
        for number in range(10000):
            slug = f"c{number}"
            other = seen.setdefault(builder.catalog_id(slug), slug)
            if other != slug:
                break
        self.write("one.csv", other)
        self.write("two.csv", slug)
        with self.assertRaisesRegex(ValueError, "hash collision"):
            self.build("one.csv", "two.csv")

    def test_registered_catalogs_have_ids_and_watch_legacy_table_matches(self):
        registry = json.loads((ROOT / "catalogs/catalogs.json").read_text(encoding="utf-8"))
        slugs = {name: builder._read_catalog(ROOT / "catalogs" / name)[0]["id"]
                 for name in registry["catalogs"]}
        # Migration maps pack format 1 positions (v0.6.1 registry order) to these IDs.
        legacy = ["sol_system", "brightest_stars", "messier", "rasc_finest_ngc",
                  "constellations"]
        self.assertTrue(set(legacy) <= set(slugs.values()))
        source = (ROOT / "src/c/services/selection.c").read_text(encoding="utf-8")
        table = re.search(r"s_legacy_ids\[\] = \{(.*?)\};", source, re.S).group(1)
        entries = re.findall(r"(0x[0-9a-fA-F]+),\s*// (\w+)", table)
        self.assertEqual([slug for _, slug in entries], legacy)
        self.assertEqual([int(value, 16) for value, _ in entries],
                         [builder.catalog_id(slug) for slug in legacy])
        # The phone keeps the same five catalogs shown when it upgrades legacy settings.
        script = (ROOT / "src/pkjs/index.js").read_text(encoding="utf-8")
        table = re.search(r"LEGACY_CATALOG_IDS = \[(.*?)\];", script, re.S).group(1)
        entries = re.findall(r"(0x[0-9a-fA-F]+),?\s*// (\w+)", table)
        self.assertEqual([slug for _, slug in entries], legacy)
        self.assertEqual([int(value, 16) for value, _ in entries],
                         [builder.catalog_id(slug) for slug in legacy])
        script = (ROOT / "src/pkjs/favorites.js").read_text(encoding="utf-8")
        self.assertEqual(int(re.search(r"var CATALOG_ID = (\d+);", script).group(1)),
                         builder.catalog_id("favorites"))


if __name__ == "__main__":
    unittest.main()
