import base64
import csv
import math
import re
import struct
import tempfile
import unittest
import urllib.parse
from pathlib import Path
from unittest.mock import patch

from tools import build_catalogs, fetch_catalogs
from tools.fetch_catalogs import group_close_stars, parse_votable, polygon_center


class FetchCatalogTests(unittest.TestCase):
    def test_binary_votable_handles_strings_numbers_and_nulls(self):
        data = (struct.pack(">i", 4) + b"star" +
                struct.pack(">dfh", 12.5, float("nan"), 42))
        document = f"""<VOTABLE><RESOURCE><INFO name="QUERY_STATUS" value="OK"/>
        <TABLE><FIELD name="name" datatype="char" arraysize="*"/>
        <FIELD name="ra" datatype="double"/><FIELD name="mag" datatype="float"/>
        <FIELD name="hr" datatype="short"/><DATA><BINARY>
        <STREAM encoding="base64">{base64.b64encode(data).decode()}</STREAM>
        </BINARY></DATA></TABLE></RESOURCE></VOTABLE>"""
        self.assertEqual(parse_votable(document.encode()),
                         [{"name": "star", "ra": 12.5, "mag": None, "hr": 42}])

    def test_merges_close_stars_across_ra_wrap_using_flux(self):
        stars = [
            {"ra": 359.999, "dec": 0.0, "vmag": 1.0, "hr": 1,
             "pmra": 0.1, "pmdec": 0.0},
            {"ra": 0.001, "dec": 0.0, "vmag": 1.0, "hr": 2,
             "pmra": 0.3, "pmdec": 0.0},
            {"ra": 1.0, "dec": 0.0, "vmag": 2.0, "hr": 3,
             "pmra": None, "pmdec": None},
        ]
        merged = group_close_stars(stars)
        self.assertEqual(len(merged), 2)
        self.assertAlmostEqual(merged[0]["vmag"], 1 - 2.5 * math.log10(2))
        self.assertAlmostEqual(merged[0]["ra"], 359.999)
        self.assertAlmostEqual(merged[0]["pmra"], 0.1)

    def test_spherical_centroid_crosses_ra_zero(self):
        vertices = [(23.8, -10), (0.2, -10), (0.2, 10), (23.8, 10)]
        for boundary in (vertices, list(reversed(vertices))):
            ra, dec = polygon_center(boundary)
            self.assertLess(min(ra, 360 - ra), 1e-8)
            self.assertAlmostEqual(dec, 0.0, places=8)

    def test_generated_csv_is_accepted_by_pack_builder(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(fetch_catalogs, "CATALOG_DIR", Path(directory)):
                row = fetch_catalogs.fixed_row("M1", "Crab", 83.6, 22,
                                               object_type="nebula")
                fetch_catalogs.write_catalog("test.csv", "Test", "Test",
                                             "Test source", "CC0", [row])
            catalog = build_catalogs._compile_catalog(Path(directory) / "test.csv")
            self.assertEqual(catalog["provider"], 0)
            self.assertEqual(catalog["slug"], "test")
            self.assertGreater(len(catalog["blob"]), 20)

    def test_rasc_catalog_has_110_unique_objects(self):
        catalog = fetch_catalogs.CATALOG_DIR / "rasc_finest_ngc.csv"
        with catalog.open(encoding="utf-8-sig", newline="") as source:
            rows = list(csv.DictReader(line for line in source if not line.startswith("#")))
        identifiers = [row["id"] for row in rows]
        self.assertEqual(len(identifiers), 110)
        self.assertEqual(len(set(identifiers)), 110)
        self.assertTrue(all(identifier.startswith("NGC ") for identifier in identifiers))
        self.assertEqual(identifiers[0], "NGC 891")
        self.assertEqual(identifiers[-1], "NGC 6940")
        by_id = {row["id"]: row for row in rows}
        self.assertEqual(by_id["NGC 457"]["name"], "ET Cluster")
        self.assertEqual(by_id["NGC 2392"]["name"], "Clown Face")
        self.assertEqual(by_id["NGC 2683"]["name"], "UFO Galaxy")
        self.assertEqual(by_id["NGC 4244"]["name"], "Silver Needle Galaxy")
        self.assertEqual(by_id["NGC 4656"]["name"], "Hockey Stick Galaxy")
        self.assertEqual(by_id["NGC 4535"]["name"], "Lost Galaxy")
        self.assertEqual(by_id["NGC 7331"]["name"], "Deer Lick Group")
        self.assertEqual(by_id["NGC 4565"]["name"], "Needle Galaxy")
        self.assertTrue(any(not row["name"] and row["type"] == "open_cluster"
                            for row in rows))
        self.assertTrue(any(not row["name"] and row["type"] == "globular_cluster"
                            for row in rows))

    def test_missing_common_names_are_blank_not_type_labels(self):
        labels = {label.casefold() for label in build_catalogs.OBJECT_TYPE_LABELS.values()}
        for filename in ("messier.csv", "rasc_finest_ngc.csv", "caldwell.csv"):
            _, rows = read_catalog(filename)
            self.assertFalse([row for row in rows if row["name"].casefold() in labels],
                             filename)
        _, messier = read_catalog("messier.csv")
        by_id = {row["id"]: row for row in messier}
        for identifier in ("M2", "M40", "M73", "M92"):
            self.assertEqual(by_id[identifier]["name"], "")
        self.assertEqual(by_id["M13"]["name"], "Hercules Cluster")

    def test_type_line_hiding_rule(self):
        hidden = fetch_catalogs.type_hidden
        for identifier, name, kind in (
                ("M31", "Andromeda Galaxy", "galaxy"), ("M65", "Leo Triplet Galaxies", "galaxy"),
                ("M42", "Orion Nebula", "nebula"), ("NGC 1", "Big Planetary", "planetary_nebula"),
                ("M13", "Great Globular Cluster", "globular_cluster"),
                ("M24", "Sagittarius Star Cloud", "other")):
            self.assertTrue(hidden(identifier, name, kind), name)
        for identifier, name, kind in (
                ("M57", "Ring Nebula", "planetary_nebula"), ("M13", "Hercules Cluster", "globular_cluster"),
                ("M16", "Eagle Nebula", "open_cluster"), ("M45", "Pleiades", "open_cluster"),
                ("M99", "Coma Pinwheel", "galaxy"), ("NGC 5128", "Centaurus A", "galaxy"),
                ("M73", "Odd Asterism", "asterism"), ("M40", "Winnecke", "double_star"),
                ("M2", "", "globular_cluster"), ("M40", "  ", "double_star"), ("X", "", "other")):
            self.assertFalse(hidden(identifier, name, kind), name)
        with patch.dict(fetch_catalogs.TYPE_SHOWN_OVERRIDES, {"M31": True, "M45": False}):
            self.assertFalse(hidden("M31", "Andromeda Galaxy", "galaxy"))
            self.assertTrue(hidden("M45", "Pleiades", "open_cluster"))

    def test_hide_type_column_is_written_and_accepted(self):
        rows = [fetch_catalogs.fixed_row("M31", "Andromeda Galaxy", 10, 41, object_type="galaxy"),
                fetch_catalogs.fixed_row("M2", "", 323, -1, object_type="globular_cluster")]
        fetch_catalogs.apply_type_hiding(rows)
        self.assertEqual([row["hide_type"] for row in rows], ["1", ""])
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(fetch_catalogs, "CATALOG_DIR", Path(directory)):
                fetch_catalogs.write_catalog("test.csv", "Test", "Test", "Source", "CC0", rows)
            text = (Path(directory) / "test.csv").read_text(encoding="utf-8")
            self.assertIn(",type,hide_type\n", text)
            build_catalogs._compile_catalog(Path(directory) / "test.csv")

    def test_committed_catalogs_follow_the_type_line_rule(self):
        for filename in ("messier.csv", "rasc_finest_ngc.csv", "caldwell.csv"):
            _, rows = read_catalog(filename)
            for row in rows:
                expected = "1" if fetch_catalogs.type_hidden(
                    row["id"], row["name"], row["type"]) else ""
                self.assertEqual(row["hide_type"], expected, (filename, row["id"]))
                self.assertFalse(row["hide_type"] and not row["name"], row["id"])
        _, stars = read_catalog("brightest_stars.csv")
        self.assertNotIn("hide_type", stars[0])
        by_id = {row["id"]: row for row in read_catalog("messier.csv")[1]}
        self.assertEqual(by_id["M31"]["hide_type"], "1")
        self.assertEqual(by_id["M42"]["hide_type"], "1")
        for identifier in ("M57", "M13", "M45", "M16", "M92", "M40"):
            self.assertEqual(by_id[identifier]["hide_type"], "", identifier)

    def test_brightest_star_types_are_curated(self):
        types = fetch_catalogs.BRIGHT_STAR_TYPES
        self.assertEqual(len(types), 18)
        self.assertEqual({t for t in types.values()},
                         {"double_star", "multiple_star", "variable_star"})
        self.assertEqual(types["alf Gem"], "multiple_star")
        self.assertEqual(types["alf Ori"], "variable_star")
        text, rows = read_catalog("brightest_stars.csv")
        self.assertIn("# hide_types: star\n", text)
        by_id = {row["id"]: row["type"] for row in rows}
        for identifier in by_id:
            self.assertEqual(by_id[identifier], types.get(identifier, "star"))
        stars = [{"id": "x", "type": "star"}]
        with self.assertRaisesRegex(ValueError, "missing IDs"):
            fetch_catalogs.apply_bright_star_types(stars)

    def test_hide_types_header_is_written(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(fetch_catalogs, "CATALOG_DIR", Path(directory)):
                row = fetch_catalogs.fixed_row("And", "Andromeda", 10, 40,
                                               object_type="constellation")
                fetch_catalogs.write_catalog("test.csv", "Test", "Test", "Source", "CC0",
                                             [row], hide_types="constellation")
            self.assertIn("# hide_types: constellation\n",
                          (Path(directory) / "test.csv").read_text(encoding="utf-8"))

    def test_messier_names_and_types_cover_all_objects(self):
        self.assertEqual(len(fetch_catalogs.MESSIER_TYPES), 110)
        self.assertEqual(fetch_catalogs.MESSIER_NAMES[43], "Mairan's Nebula")
        self.assertEqual(fetch_catalogs.MESSIER_NAMES[45], "Pleiades")
        self.assertEqual(fetch_catalogs.MESSIER_NAMES[34], "Spiral Cluster")
        self.assertEqual(fetch_catalogs.MESSIER_NAMES[90], "Carabin Galaxy")
        self.assertEqual(fetch_catalogs.MESSIER_NAMES[41], "Little Beehive Cluster")
        self.assertEqual(fetch_catalogs.MESSIER_TYPES[40], "double_star")
        self.assertEqual(fetch_catalogs.MESSIER_TYPES[73], "asterism")
        catalog = fetch_catalogs.CATALOG_DIR / "messier.csv"
        with catalog.open(encoding="utf-8-sig", newline="") as source:
            rows = list(csv.DictReader(line for line in source if not line.startswith("#")))
        self.assertEqual(len(rows), 110)
        names = {row["id"]: row["name"] for row in rows}
        self.assertEqual(names["M43"], "Mairan's Nebula")
        self.assertEqual(names["M45"], "Pleiades")
        self.assertEqual(names["M2"], "")
        self.assertEqual(names["M34"], "Spiral Cluster")
        self.assertEqual(names["M90"], "Carabin Galaxy")
        self.assertEqual(names["M87"], "Virgo Galaxy")


def read_catalog(name):
    path = fetch_catalogs.CATALOG_DIR / name
    text = path.read_text(encoding="utf-8")
    rows = list(csv.DictReader(line for line in text.splitlines()
                               if not line.startswith("#")))
    return text, rows


def fake_openngc():
    """OpenNGC NGC.csv and addendum.csv text that agrees with the CALDWELL table."""
    header = "Name;RA;Dec;Identifiers;Common names;V-Mag"
    ngc, addendum = [header], [header]
    for number, identifier in fetch_catalogs.CALDWELL.items():
        if number in fetch_catalogs.CALDWELL_SPECIAL:
            addendum.append(f"C{number:03d};01:00:00.0;+10:00:00;;Special {number};5.5")
            continue
        # OpenNGC's own tags for the two deliberate departures.
        identifier = fetch_catalogs.OPENNGC_DEPARTURES.get(number, identifier)
        kind, digits = identifier.split()
        ngc.append(f"{kind}{int(digits):04d};01:00:00.0;+10:00:00;UGC 12,C {number:03d};"
                   f"First {number},Second;")
    return "\n".join(ngc), "\n".join(addendum)


def fake_wikipedia(names=None):
    """Wikitext list table in the article's layout that agrees with the CALDWELL table."""
    names = names or {}
    lines = ['{| class="wikitable sortable" style="width:80%;"', "|-", "!Caldwell number",
             "![[New General Catalogue|NGC number]]", "!Common name"]
    for number, identifier in fetch_catalogs.CALDWELL.items():
        if number == 14:
            designation = "[[NGC 869]] & [[NGC 884]]"
        elif number == 99:
            designation = "-"
        elif identifier.startswith(("NGC", "IC")):
            designation = f"[[{identifier}]]"
        else:
            designation = f"[[{identifier}]]"
        name = names.get(number, f"''[[Wiki {number}]]''")
        lines += ["|- style=\"background:#eeeeff;\"", "| {{hs|%03d}}C%d" % (number, number),
                  "| " + designation, "| " + name, "| image"]
    lines.append("|}")
    return "\n".join(lines)


class CaldwellTests(unittest.TestCase):
    def setUp(self):
        fetch_catalogs._OPENNGC_CACHE.clear()
        self.addCleanup(fetch_catalogs._OPENNGC_CACHE.clear)

    def test_table_is_complete_and_special_objects_are_listed(self):
        self.assertEqual(sorted(fetch_catalogs.CALDWELL), list(range(1, 110)))
        self.assertEqual(len(set(fetch_catalogs.CALDWELL.values())), 109)
        self.assertEqual({n: v[0] for n, v in fetch_catalogs.CALDWELL_SPECIAL.items()},
                         {n: fetch_catalogs.CALDWELL[n] for n in (9, 14, 41, 99)})
        self.assertEqual(fetch_catalogs.CALDWELL[49], "NGC 2237")
        self.assertEqual(fetch_catalogs.CALDWELL[50], "NGC 2244")

    def test_openngc_mapping_agrees_with_table_including_departures(self):
        found = fetch_catalogs.openngc_caldwell(*fake_openngc())
        self.assertEqual(found[49]["id"], "NGC 2238")
        self.assertEqual(found[50]["id"], "NGC 2239")
        self.assertEqual(found[9]["id"], "C009")
        self.assertEqual(found[1]["id"], "NGC 188")
        fetch_catalogs.check_caldwell(found)

    def test_openngc_disagreement_fails_loudly(self):
        ngc, addendum = fake_openngc()
        good = fetch_catalogs.openngc_caldwell(ngc, addendum)
        wrong = {**good, 5: dict(good[5], id="IC 343")}
        with self.assertRaisesRegex(ValueError, "C5: OpenNGC has IC 343"):
            fetch_catalogs.check_caldwell(wrong)
        missing = {n: v for n, v in good.items() if n != 77}
        with self.assertRaisesRegex(ValueError, "C77 missing"):
            fetch_catalogs.check_caldwell(missing)
        # C49 tagged as the table's own ID is a change in OpenNGC that needs review.
        changed = {**good, 49: dict(good[49], id="NGC 2237")}
        with self.assertRaisesRegex(ValueError, "C49: OpenNGC has NGC 2237"):
            fetch_catalogs.check_caldwell(changed)
        with self.assertRaisesRegex(ValueError, "twice"):
            fetch_catalogs.openngc_caldwell(ngc + "\nNGC9999;01:00:00.0;+10:00:00;C 003;;",
                                            addendum)

    def test_sexagesimal_positions(self):
        self.assertAlmostEqual(fetch_catalogs.parse_sexagesimal("22:57:54.0", True), 344.475)
        self.assertAlmostEqual(fetch_catalogs.parse_sexagesimal("-63:44:36"), -63.743333, 5)

    def test_wikipedia_parser(self):
        wikitext = "\n".join([
            'intro', '{| class="wikitable sortable"', "|-", "!Caldwell number",
            "|- style=\"background:#eeeeff;\"", "| {{hs|001}}C1", "| [[NGC 188]]",
            "| ''[[Polarissima Cluster]]''", "| [[File:x.jpg|60px]]",
            "|-", "| {{hs|014}}C14", "| [[NGC 869]] & [[NGC 884]]",
            "| ''[[Double Cluster]], h & \u03c7 Persei''<ref>cite</ref>",
            "|-", "| {{hs|033}}C33", "| [[Veil Nebula|NGC 6992]]",
            "| ''[[Veil Nebula#Components|East Veil Nebula]]''<ref name=\"a\"/>",
            "|-", "| {{hs|003}}C3", "| [[NGC 4236]]", "| &nbsp;",
            "|-", "| {{hs|089}}C89", "| [[NGC 6087]]{{efn|C89 was [[NGC 6067]] once.}}",
            "| ''[[NGC 6087|S Normae Cluster]]''",
            "|-", "| {{hs|099}}C99", "| -", "| ''[[Coalsack Nebula]]''", "|}", "after"])
        table = fetch_catalogs.parse_wikipedia_caldwell(wikitext)
        self.assertEqual(table[1], ("NGC 188", "Polarissima Cluster"))
        self.assertEqual(table[14], ("NGC 869/884", "Double Cluster, h & Persei"))
        self.assertEqual(table[33], ("NGC 6992", "East Veil Nebula"))
        self.assertEqual(table[3], ("NGC 4236", ""))
        self.assertEqual(table[89], ("NGC 6087", "S Normae Cluster"))
        self.assertEqual(table[99], ("C99", "Coalsack Nebula"))

    def test_wikipedia_mapping_must_agree_with_table(self):
        table = fetch_catalogs.parse_wikipedia_caldwell(fake_wikipedia())
        fetch_catalogs.check_wikipedia(table)
        self.assertEqual(table[37][0], "NGC 6885")
        bad = {**table, 5: ("IC 343", "")}
        with self.assertRaisesRegex(ValueError, "C5: Wikipedia has 'IC 343'"):
            fetch_catalogs.check_wikipedia(bad)
        with self.assertRaisesRegex(ValueError, "exactly C1 to C109"):
            fetch_catalogs.check_wikipedia({n: v for n, v in table.items() if n != 7})

    def test_magnitude_rule(self):
        v = fetch_catalogs.visual_magnitude
        self.assertEqual(v({"app_mag": 7.1, "flag": ""}, 11.1), 7.1)        # visual wins
        self.assertEqual(v({"app_mag": 13.0, "flag": "p"}, 9.6), 9.6)       # photographic
        self.assertEqual(v({"app_mag": 13.0, "flag": "p"}, None), None)     # unknown
        self.assertEqual(v({"app_mag": None, "flag": ""}, 7.3), 7.3)        # missing
        self.assertEqual(v({"app_mag": None, "flag": ""}, None), None)

    def test_names_types_magnitudes_and_special_rows_from_fixture(self):
        ngc, addendum = fake_openngc()
        wiki = fake_wikipedia({
            2: "''[[Bow-Tie Nebula]]''", 14: "''[[Double Cluster]], h & \u03c7 Persei''",
            68: "''[[R CrA Nebula]]''", 3: "&nbsp;", 53: "''[[Spindle Galaxy]]''",
            9: "''[[Cave Nebula]]''"})

        def fake_download(url):
            if url == fetch_catalogs.OPENNGC_NGC:
                return ngc.encode()
            if url == fetch_catalogs.OPENNGC_ADDENDUM:
                return addendum.encode()
            self.assertEqual(url, fetch_catalogs.WIKIPEDIA_CALDWELL)
            return wiki.encode()

        def fake_tap(query):
            names = re.findall(r"'([^']+)'", query)
            codes = {"NGC 7023": "C+N", "NGC 6231": "C+N", "NGC 188": "OC"}
            return [{"name": name, "ra": 15.0, "dec": 10.0, "app_mag": 9.5,
                     "app_mag_flag": "p" if name == "NGC 40" else "",
                     "source_type": codes.get(name, "Gx")} for name in names]

        def fake_simbad(names):
            return {name: (15.0, 10.0) for name in names}

        rasc = [fetch_catalogs.fixed_row("NGC 457", "ET Cluster", 15.0, 10.0,
                                         6.4, object_type="open_cluster")]
        with patch.object(fetch_catalogs, "download", fake_download), \
             patch.object(fetch_catalogs, "tap", fake_tap), \
             patch.object(fetch_catalogs, "simbad_positions", fake_simbad):
            rows = fetch_catalogs.caldwell(rasc)
        by_id = {row["id"]: row for row in rows}
        self.assertEqual(len(rows), 109)
        self.assertEqual([r["id"] for r in rows][:2], ["NGC 188", "NGC 40"])
        # RASC name wins; then the override table; then Wikipedia; otherwise blank.
        self.assertEqual(by_id["NGC 457"]["name"], "ET Cluster")
        self.assertEqual(by_id["NGC 869/884"]["name"], "Double Cluster")
        self.assertEqual(by_id["NGC 6729"]["name"], "R Coronae Australis Nebula")
        self.assertEqual(by_id["NGC 40"]["name"], "Bow-Tie Nebula")
        self.assertEqual(by_id["NGC 3115"]["name"], "Spindle Galaxy")
        self.assertEqual(by_id["NGC 4236"]["name"], "")
        self.assertEqual(by_id["Sh2-155"]["name"], "Cave Nebula")
        # C+N follows the override table; plain codes map directly.
        self.assertEqual(by_id["NGC 7023"]["type"], "nebula")
        self.assertEqual(by_id["NGC 6231"]["type"], "open_cluster")
        self.assertEqual(by_id["NGC 188"]["type"], "open_cluster")
        self.assertEqual(by_id["NGC 40"]["type"], "galaxy")
        # Visual magnitude from NGC 2000.0; photographic falls back to OpenNGC (none here).
        self.assertEqual(by_id["NGC 188"]["mag"], "9.50")
        self.assertEqual(by_id["NGC 40"]["mag"], "")
        # Special objects use the SIMBAD position and the OpenNGC V magnitude.
        self.assertEqual(by_id["NGC 869/884"]["ra_deg"], "15.0000000")
        self.assertEqual(by_id["C99"]["mag"], "5.50")
        self.assertEqual(by_id["Mel 25"]["type"], "open_cluster")
        self.assertEqual(by_id["Sh2-155"]["type"], "nebula")

    def test_rasc_regeneration_keeps_committed_names_and_uses_the_magnitude_rule(self):
        _, committed = read_catalog("rasc_finest_ngc.csv")

        def fake_tap(query):
            names = re.findall(r"'([^']+)'", query)
            codes = {"galaxy": "Gx", "open_cluster": "OC", "globular_cluster": "Gb",
                     "planetary_nebula": "Pl", "nebula": "Nb"}
            types = {r["id"]: r["type"] for r in committed}
            return [{"name": name, "ra": 1.0, "dec": 2.0, "app_mag": 9.0,
                     "app_mag_flag": "p", "source_type": codes[types[name]]}
                    for name in names]

        ngc, addendum = fake_openngc()
        fetch_catalogs._OPENNGC_CACHE.update(ngc=ngc, addendum=addendum)
        with patch.object(fetch_catalogs, "tap", fake_tap):
            rows = fetch_catalogs.rasc_finest_ngc()
        self.assertEqual([r["name"] for r in rows], [r["name"] for r in committed])
        self.assertEqual([r["id"] for r in rows], [r["id"] for r in committed])
        # Photographic magnitudes are replaced by OpenNGC's V (the fixture has none).
        self.assertTrue(all(r["mag"] == "" for r in rows))

    def test_simbad_lookup_normalizes_ids_and_tries_the_mirror(self):
        calls = []

        def fake_urlopen(url, data=None, timeout=None):
            calls.append(url)
            if "unistra" in url:
                raise OSError("down")
            query = urllib.parse.parse_qs(data.decode())["QUERY"][0]
            body = "id,main_id,ra,dec\n"
            if "IN (" in query:
                body += '"NGC   188","NGC   188",11.0,85.0\n"NGC   40","NGC   40",3.0,72.0\n'
            else:
                body += '"Cl Melotte   25","Cl Melotte   25",67.4,16.9\n'

            class Response:
                def __enter__(self): return self
                def __exit__(self, *args): return False
                def read(self): return body.encode()
            return Response()

        with patch.object(fetch_catalogs.urllib.request, "urlopen", fake_urlopen):
            found = fetch_catalogs.simbad_positions(["NGC 188", "NGC 40", "Mel 25"])
        self.assertEqual(found, {"NGC 188": (11.0, 85.0), "NGC 40": (3.0, 72.0),
                                 "Mel 25": (67.4, 16.9)})
        self.assertTrue(calls[0].startswith("https://simbad.cds.unistra.fr"))
        self.assertTrue(any("cfa.harvard" in url for url in calls))

    def test_mean_direction_and_simbad_cross_check(self):
        ra, dec = fetch_catalogs.mean_direction([(359.0, 10.0), (1.0, 10.0)])
        self.assertAlmostEqual(min(ra, 360 - ra), 0.0, places=6)
        self.assertAlmostEqual(dec, 10.0 + math.degrees(
            math.atan2(0, 1)) , places=1)
        rows = [fetch_catalogs.fixed_row("NGC 1", "A", 10.0, 20.0)]
        found = {1: {"row": {"MajAx": "5.0"}}}
        near = {"NGC 1": (10.0, 20.2)}
        report = fetch_catalogs.check_against_simbad(rows, found, near)
        self.assertAlmostEqual(report[0][0], 0.2, places=3)
        with patch.dict(fetch_catalogs.CALDWELL_SIMBAD, {}, clear=False):
            with self.assertRaisesRegex(ValueError, "from SIMBAD"):
                fetch_catalogs.check_against_simbad(rows, found, {"NGC 1": (10.0, 22.0)})
            with patch.dict(fetch_catalogs.SIMBAD_ALLOWANCE, {"NGC 1": 3.0}):
                fetch_catalogs.check_against_simbad(rows, found, {"NGC 1": (10.0, 22.0)})

    def test_unmapped_ngc2000_type_is_an_error_and_names_are_checked(self):
        rows = [{"name": "NGC 1", "ra": 1.0, "dec": 2.0, "app_mag": None, "app_mag_flag": "",
                 "source_type": "C+N"}]
        with patch.object(fetch_catalogs, "tap", lambda query: rows):
            result = fetch_catalogs.ngc2000_rows(["NGC 1"])
            self.assertEqual(result["NGC 1"]["type"], "other")
            override = fetch_catalogs.ngc2000_rows(["NGC 1"], {"NGC 1": "nebula"})
            self.assertEqual(override["NGC 1"]["type"], "nebula")
            with self.assertRaisesRegex(ValueError, "Missing"):
                fetch_catalogs.ngc2000_rows(["NGC 1", "NGC 2"])
        for name in ("omi Vel Cluster", "lam Cen Nebula", "tet Car Cluster", "Cl 050"):
            self.assertTrue(fetch_catalogs.ABBREVIATED_NAME.search(name), name)
        for name in ("Jewel Box", "47 Tucanae", "Veil Nebula (East)", "Omicron Velorum Cluster",
                     "S Normae Cluster", "Hubble's Variable Nebula", "Double Cluster"):
            self.assertFalse(fetch_catalogs.ABBREVIATED_NAME.search(name), name)

    def test_caldwell_csv(self):
        text, rows = read_catalog("caldwell.csv")
        self.assertIn("# default: hidden\n", text)
        self.assertIn("# id: caldwell\n", text)
        ids = [row["id"] for row in rows]
        self.assertEqual(len(rows), 109)
        self.assertEqual(len(set(ids)), 109)
        self.assertEqual(ids, [fetch_catalogs.CALDWELL[n] for n in range(1, 110)])
        self.assertEqual((ids[0], ids[13], ids[40], ids[98], ids[-1]),
                         ("NGC 188", "NGC 869/884", "Mel 25", "C99", "NGC 3195"))
        by_id = {row["id"]: row for row in rows}
        self.assertEqual(by_id["NGC 869/884"]["name"], "Double Cluster")
        self.assertEqual(by_id["Mel 25"]["name"], "Hyades")
        self.assertEqual(by_id["C99"]["name"], "Coalsack Nebula")
        self.assertEqual(by_id["Sh2-155"]["name"], "Cave Nebula")
        self.assertEqual(by_id["NGC 253"]["name"], "Sculptor Galaxy")
        self.assertEqual(by_id["NGC 253"]["mag"], "7.10")
        self.assertEqual(by_id["NGC 6302"]["mag"], "9.60")
        self.assertEqual(by_id["NGC 7293"]["mag"], "7.30")
        self.assertEqual(by_id["NGC 4039"]["mag"], "")
        self.assertEqual(by_id["NGC 457"]["name"], "ET Cluster")
        self.assertEqual(by_id["NGC 2237"]["name"], "Rosette Nebula")
        self.assertEqual(by_id["NGC 104"]["name"], "47 Tucanae")
        self.assertEqual(by_id["NGC 6729"]["name"], "R Coronae Australis Nebula")
        self.assertFalse([row for row in rows if re.fullmatch(r"M\d+", row["id"])])
        for row in rows:
            self.assertTrue(row["name"].isascii(), row)
            self.assertFalse(fetch_catalogs.ABBREVIATED_NAME.search(row["name"]), row)
            self.assertIn(row["type"], build_catalogs.OBJECT_TYPES)
            self.assertNotEqual(row["type"], "other", row)
            self.assertEqual(row["pm_ra_mas_yr"], "0.00")
        for row in (by_id["Sh2-155"], by_id["NGC 869/884"], by_id["Mel 25"], by_id["C99"]):
            self.assertEqual(row["mag"], "")

    def test_objects_shared_with_rasc_are_identical(self):
        _, rasc = read_catalog("rasc_finest_ngc.csv")
        _, caldwell = read_catalog("caldwell.csv")
        rasc_by_id = {row["id"]: row for row in rasc}
        shared = [row for row in caldwell if row["id"] in rasc_by_id]
        self.assertGreater(len(shared), 30)
        for row in shared:
            self.assertEqual(row, rasc_by_id[row["id"]])

    def test_catalog_headers_hide_the_three_big_lists_by_default(self):
        for name in ("rasc_finest_ngc.csv", "constellations.csv", "caldwell.csv"):
            self.assertIn("# default: hidden\n", read_catalog(name)[0], name)
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(fetch_catalogs, "CATALOG_DIR", Path(directory)):
                row = fetch_catalogs.fixed_row("A", "B", 1, 2, object_type="star")
                fetch_catalogs.write_catalog("t.csv", "T", "T", "s", "l", [row], hidden=True)
                fetch_catalogs.write_catalog("u.csv", "U", "U", "s", "l", [row])
            self.assertIn("# default: hidden\n", (Path(directory) / "t.csv").read_text())
            self.assertNotIn("default", (Path(directory) / "u.csv").read_text())


if __name__ == "__main__":
    unittest.main()
