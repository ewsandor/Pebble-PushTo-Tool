import io
import json
from pathlib import Path
import tempfile
import unittest

from tools import collect_satellite_elements as c


def record(norad, epoch, mm="15.5"):
    base = {f: "0" for f in c.FIELDS}
    base.update({"NORAD_CAT_ID": norad, "EPOCH": epoch, "MEAN_MOTION": mm})
    return base


class CollectTests(unittest.TestCase):
    def test_adds_section_and_dedupes(self):
        body = "Intro\n\n---\n_footer_\n"
        new, count = c.update(body, [("ISS", record(25544, "2026-12-20T01:00:00"))], "t1")
        self.assertEqual(count, 1)
        self.assertIn(c.BEGIN, new)
        self.assertTrue(new.startswith("Intro"))
        again, count = c.update(new, [("ISS", record(25544, "2026-12-20T01:00:00")),
                                      ("ISS", record(25544, "2026-12-20T13:00:00"))], "t2")
        self.assertEqual(count, 2)
        self.assertEqual(again.count("| ISS |"), 2)

    def test_text_outside_markers_kept(self):
        new, _ = c.update("A\n", [("ISS", record(25544, "e1"))], "t")
        new2, _ = c.update(new.replace("A\n", "A edited\n"), [("ISS", record(25544, "e2"))], "t")
        self.assertIn("A edited", new2)

    def test_export_round_trip(self):
        new, _ = c.update("x", [("ISS", record(25544, "e1", "15.49")), ("RS-44", record(44909, "e2"))], "t")
        out = c.export(new)
        self.assertEqual(out["25544"][0]["MEAN_MOTION"], "15.49")
        self.assertEqual(out["44909"][0]["OBJECT_NAME"], "RS-44")

    def test_body_limit(self):
        body = "x" * (c.MAX_BODY - 10)
        new, count = c.update(body, [("ISS", record(25544, "e1"))], "t")
        self.assertEqual(count, 0)

    def test_main_tolerates_one_failure(self):
        calls = []

        def opener(url, timeout):
            calls.append(url)
            if "CATNR=20580" in url:
                raise OSError("down")
            norad = int(url.split("CATNR=")[1].split("&")[0])
            return io.StringIO(json.dumps([record(norad, "e1")]))

        with tempfile.TemporaryDirectory() as d:
            src, out = Path(d, "b.md"), Path(d, "o.md")
            src.write_text("body")
            self.assertEqual(c.main(["update", str(src), "--out", str(out)], opener=opener), 0)
            text = out.read_text()
            self.assertEqual(text.count("\n| "), 2 + len(c.SATELLITES) - 1)
            self.assertNotIn("| Hubble |", text)
            self.assertIn("| ISS |", text)


if __name__ == "__main__":
    unittest.main()
