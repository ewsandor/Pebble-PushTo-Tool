import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "build_catalog_index", ROOT / "tools/build_catalog_index.py")
indexer = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(indexer)
CATALOGS = indexer.build_catalogs

HEADER = """\
# id: {slug}
# title: {title}
# short_title: Short
# provider: {provider}
# source: Test source
# license: CC0-1.0
"""
FIXED = "id,name,ra_deg,dec_deg,pm_ra_mas_yr,pm_dec_mas_yr,mag,type\n"


class CatalogIndexTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)

    def write(self, name, slug, title, rows, provider="fixed", columns=FIXED):
        text = HEADER.format(slug=slug, title=title, provider=provider) + columns + rows
        (self.root / name).write_text(text, encoding="utf-8")

    def registry(self, names):
        path = self.root / "catalogs.json"
        path.write_text(json.dumps({"catalogs": names}), encoding="utf-8")
        return path

    def test_pack_order_ids_and_objects(self):
        self.write("b.csv", "second", "Second", "B1,,1,0,,,,star\n")
        self.write("a.csv", "first", "First",
                   "M1,Crab Nebula,1,0,,,,nebula\n,Unnamed,2,0,,,,star\nM3,,3,0,,,,star\n")
        index = indexer.build(self.registry(["a.csv", "b.csv"]))
        self.assertEqual([c["slug"] for c in index["catalogs"]], ["first", "second"])
        first = index["catalogs"][0]
        self.assertEqual(first["id"], CATALOGS.catalog_id("first"))
        self.assertEqual(first["title"], "First")
        # Row order is the object index; a blank ID falls back to the name.
        self.assertEqual(first["objects"],
                         [["M1", "Crab Nebula"], ["Unnamed", "Unnamed"], ["M3", ""]])

    def test_solar_system_provider_columns(self):
        self.write("s.csv", "sol", "Sol", "Sun,,sun,0,star\nMars,,planet,3,planet\n",
                   provider="solar_system", columns="id,name,kind,index,type\n")
        index = indexer.build(self.registry(["s.csv"]))
        self.assertEqual(index["catalogs"][0]["objects"], [["Sun", ""], ["Mars", ""]])

    def test_favorites_catalog_is_skipped(self):
        self.write("a.csv", "first", "First", "M1,,1,0,,,,star\n")
        # No records and a provider the builder may not know yet: skipped before validation.
        (self.root / "favorites.csv").write_text(
            HEADER.format(slug="favorites", title="Favorites", provider="favorites") +
            "# flags: bypass_filters\nid,name\n", encoding="utf-8")
        index = indexer.build(self.registry(["a.csv", "favorites.csv"]))
        self.assertEqual([c["slug"] for c in index["catalogs"]], ["first"])

    def test_invalid_catalog_fails(self):
        (self.root / "bad.csv").write_text("# id: bad\n", encoding="utf-8")
        with self.assertRaises(ValueError):
            indexer.build(self.registry(["bad.csv"]))

    def test_script_writes_compact_json(self):
        self.write("a.csv", "first", "First", "M1,Name,1,0,,,,star\n")
        output = self.root / "out" / "catalog_index.json"
        subprocess.run([sys.executable, str(ROOT / "tools/build_catalog_index.py"),
                        "--registry", str(self.registry(["a.csv"])), "--output", str(output)],
                       check=True, capture_output=True)
        text = output.read_text(encoding="utf-8")
        self.assertNotIn("\n ", text)
        self.assertNotIn(", ", text)
        self.assertEqual(json.loads(text)["catalogs"][0]["objects"], [["M1", "Name"]])

    def test_real_registry_matches_the_pack(self):
        index = indexer.build(ROOT / "catalogs/catalogs.json")
        ids = [c["id"] for c in index["catalogs"]]
        self.assertEqual(len(set(ids)), len(ids))
        for catalog in index["catalogs"]:
            self.assertTrue(0 < catalog["id"] <= 0x7FFF)
            self.assertLessEqual(len(catalog["objects"]), 512, catalog["slug"])
            self.assertNotEqual(catalog["slug"], "favorites")


if __name__ == "__main__":
    unittest.main()
