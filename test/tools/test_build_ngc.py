import csv
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools import build_catalogs, build_ngc, fetch_catalogs

HEADER = "Name;Type;RA;Dec;V-Mag;B-Mag;NGC;IC;Common names"


def source(*rows):
    return "\n".join((HEADER,) + rows) + "\n"


def reduced(*rows):
    return {row["id"]: row for row in fetch_catalogs.openngc_reduced(source(*rows))}


class OpenNgcReducedTests(unittest.TestCase):
    def test_plain_object_values(self):
        rows = reduced("NGC0891;G;02:22:33.41;+42:20:56.9;10.01;10.84;;;Silver Needle,Other",
                       "IC0434;HII;05:41:00.88;-02:27:13.6;;11.00;;;Flame Nebula")
        self.assertEqual(rows["NGC 891"], {
            "id": "NGC 891", "same_as": "", "name": "Silver Needle", "ra_deg": "35.63921",
            "dec_deg": "42.34914", "mag": "10.01", "type": "galaxy"})
        # B magnitudes are never used.
        self.assertEqual(rows["IC 434"]["mag"], "")
        self.assertEqual(rows["IC 434"]["dec_deg"], "-2.45378")

    def test_order_and_components_left_out(self):
        rows = fetch_catalogs.openngc_reduced(source(
            "IC0002;G;00:00:00;+00:00:00;;;;;", "NGC0010;G;00:00:00;+00:00:00;;;;;",
            "NGC0002;G;00:00:00;+00:00:00;;;;;", "NGC0002A;G;00:00:00;+00:00:00;;;;;",
            "IC0080 NED01;G;00:00:00;+00:00:00;;;;;", "NGC7841;G;00:00:00;+00:00:00;;;;;"))
        self.assertEqual([row["id"] for row in rows], ["NGC 2", "NGC 10", "IC 2"])

    def test_duplicates_follow_chains(self):
        rows = reduced(
            "NGC0001;Dup;01:00:00;+01:00:00;;;0002;;",
            "NGC0002;Dup;01:00:00;+01:00:00;;;;0003;",
            "IC0003;PN;02:00:00;-10:00:00;8.00;;;;Target",
            "NGC0004;Dup;01:00:00;+01:00:00;;;0005A;;",
            "NGC0005A;GCl;03:00:00;+10:00:00;7.00;;;;Component",
            # A mutual pair plus the real object: the NGC column wins.
            "IC0005;Dup;01:00:00;+01:00:00;;;0007;0006;",
            "IC0006;Dup;01:00:00;+01:00:00;;;0007;0005;",
            "NGC0007;OCl;04:00:00;+20:00:00;;;;;")
        self.assertEqual(rows["NGC 1"]["same_as"], "IC 3")
        self.assertEqual(rows["NGC 2"]["same_as"], "IC 3")
        self.assertEqual(rows["NGC 4"]["same_as"], "")
        self.assertEqual((rows["NGC 4"]["name"], rows["NGC 4"]["type"]),
                         ("Component", "globular_cluster"))
        self.assertEqual(rows["IC 5"]["same_as"], "NGC 7")
        self.assertEqual(rows["IC 6"]["same_as"], "NGC 7")

    def test_duplicate_without_target_fails(self):
        with self.assertRaises(ValueError):
            fetch_catalogs.openngc_reduced(source("NGC0001;Dup;01:00:00;+01:00:00;;;0009;;"))

    def test_nonexistent_objects_and_their_duplicates_left_out(self):
        rows = reduced("NGC0001;NonEx;;;;;;;", "NGC0002;Dup;;;;;0001;;",
                       "NGC0003;*;01:00:00;+01:00:00;;;;;")
        self.assertEqual(list(rows), ["NGC 3"])

    def test_type_mapping(self):
        types = {"*": "star", "Nova": "star", "**": "double_star", "*Ass": "asterism",
                 "OCl": "open_cluster", "Cl+N": "open_cluster", "GCl": "globular_cluster",
                 "G": "galaxy", "GPair": "galaxy", "GTrpl": "galaxy", "GGroup": "galaxy",
                 "PN": "planetary_nebula", "Neb": "nebula", "HII": "nebula", "EmN": "nebula",
                 "RfN": "nebula", "SNR": "nebula", "Other": "other"}
        rows = reduced(*(f"NGC{n:04d};{code};01:00:00;+01:00:00;;;;;"
                         for n, code in enumerate(types, 1)))
        self.assertEqual([rows[f"NGC {n}"]["type"] for n in range(1, len(types) + 1)],
                         list(types.values()))
        self.assertLessEqual(set(types.values()), set(build_catalogs.OBJECT_TYPES))
        with self.assertRaises(ValueError):
            reduced("NGC0001;??;01:00:00;+01:00:00;;;;;")


def decode(data, prefix, number):
    text = data[prefix.lower()][(number - 1) * 12:number * 12]
    if text == "-" * 12:
        return None
    kind = int(text[11], 36)
    return {"ra": int(text[:4], 36), "dec": int(text[4:8], 36) - 90000,
            "mag": None if text[8:11] == "zzz" else int(text[8:11], 36) - 1000,
            "type": data["types"][kind % 16], "hide": kind >= 16,
            "name": data["names"].get(f"{prefix} {number}", "")}


class BuildNgcTests(unittest.TestCase):
    def build(self, source_rows, caldwell_rows=(), rasc_rows=()):
        with tempfile.TemporaryDirectory() as directory:
            paths = []
            for name, fields, rows in (
                    ("openngc.csv", fetch_catalogs.NGC_IC_FIELDS, source_rows),
                    ("caldwell.csv", None, caldwell_rows),
                    ("rasc.csv", None, rasc_rows)):
                paths.append(Path(directory) / name)
                with paths[-1].open("w", newline="") as output:
                    writer = csv.writer(output)
                    writer.writerow(fields or ("id", "name", "ra_deg", "dec_deg", "mag",
                                               "type", "hide_type"))
                    writer.writerows(rows)
            return build_ngc.encode(build_ngc.objects(paths[0], paths[1:]))

    def test_records(self):
        data = self.build([
            ("NGC 2", "", "Some Galaxy", "359.99999", "-89.5", "-1.50", "galaxy"),
            ("NGC 3", "NGC 2", "", "", "", "", ""),
            ("IC 1", "", "", "10.0004", "20.0006", "", "star")])
        self.assertIsNone(decode(data, "NGC", 1))
        self.assertEqual(decode(data, "NGC", 2), {
            "ra": 0, "dec": -89500, "mag": -150, "type": "galaxy", "hide": True,
            "name": "Some Galaxy"})
        self.assertEqual(decode(data, "NGC", 3), decode(data, "NGC", 2))
        self.assertEqual(decode(data, "IC", 1), {
            "ra": 10000, "dec": 20001, "mag": None, "type": "star", "hide": False, "name": ""})
        self.assertEqual(len(data["ngc"]), 7840 * 12)
        self.assertEqual(len(data["ic"]), 5386 * 12)

    def test_curated_catalogs_override_including_duplicates(self):
        data = self.build(
            [("NGC 1", "", "Old", "1", "1", "9", "galaxy"),
             ("NGC 2", "NGC 1", "", "", "", "", ""),
             ("NGC 3", "", "", "3", "3", "", "other")],
            caldwell_rows=[("NGC 2", "Curated", "2", "2", "8", "nebula", "")],
            rasc_rows=[("NGC 3", "Finest", "4", "4", "7", "open_cluster", "1"),
                       ("Sh2-155", "Cave", "5", "5", "", "nebula", "")])
        curated = {"ra": 2000, "dec": 2000, "mag": 800, "type": "nebula", "hide": False,
                   "name": "Curated"}
        self.assertEqual(decode(data, "NGC", 2), curated)
        self.assertEqual(decode(data, "NGC", 1), curated)
        self.assertEqual(decode(data, "NGC", 3)["name"], "Finest")
        self.assertTrue(decode(data, "NGC", 3)["hide"])

    def test_committed_data(self):
        data = build_ngc.encode(build_ngc.objects(
            build_ngc.ROOT / "catalogs/openngc.csv",
            [build_ngc.ROOT / "catalogs" / name for name in build_ngc.OVERRIDES]))
        self.assertIsNotNone(decode(data, "NGC", 7840))
        self.assertIsNotNone(decode(data, "IC", 5386))
        self.assertLess(len(str(data).encode()), 200 * 1024)

    def test_type_label_is_not_a_name(self):
        with self.assertRaises(ValueError):
            self.build([("NGC 1", "", "Galaxy", "1", "1", "", "galaxy")])


if __name__ == "__main__":
    unittest.main()
