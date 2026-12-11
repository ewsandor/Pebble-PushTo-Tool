import contextlib
import csv
import gzip
import io
import math
import random
import tempfile
import unittest
from pathlib import Path

from tools import build_ephemeris


class EphemerisBuilderTests(unittest.TestCase):
    def test_reads_series_and_selects_terms_within_the_share(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "vsop.gz"
            with gzip.open(path, "wt", encoding="ascii") as output:
                for axis in range(1, 4):
                    output.write(f" VSOP87 VERSION D4 EARTH VARIABLE {axis} "
                                 "(LBR) *T**0 2 TERMS\n")
                    output.write("0 1.0 0.0 0.0\n0 0.00000001 0.0 0.0\n")
                output.write(" VSOP87 VERSION D4 EARTH VARIABLE 1 (LBR) "
                             "*T**1 1 TERM\n0 0.1 0.0 0.0\n")
            series = build_ephemeris.read_vsop(path)
        factors = (1.0, 1.0, 1.0)
        budget = 1e-5
        selected, dropped, errors = build_ephemeris.select_terms(series, factors, budget)
        self.assertEqual(len(selected[0][0]), 1)
        self.assertEqual(len(dropped[0][0]), 1)
        self.assertEqual(len(selected[0][1]), 1)
        self.assertLessEqual(errors["criterion"], budget)
        full, dropped, errors = build_ephemeris.select_terms(series, factors, budget, full=True)
        self.assertEqual(sum(len(terms) for axis in dropped for terms in axis), 0)
        self.assertTrue(all(wide for axis in full for terms in axis for _, wide in terms))

    def test_sampled_criterion_drops_more_than_the_bound(self):
        # 300 small terms with spread phases and periods: their guaranteed bound (1.5e-5) is
        # above the budget, but their sum stays small, so the sampled criterion drops them.
        generator = random.Random(116)
        terms = [(5e-8, generator.uniform(0, 2 * math.pi), generator.uniform(50, 5000))
                 for _ in range(300)]
        series = [[[(1.0, 0.0, 0.0)] + terms] + [[] for _ in range(5)]] + \
                 [[[(1.0, 0.0, 0.0)]] + [[] for _ in range(5)] for _ in range(2)]
        factors = (1.0, 1.0, 1.0)
        budget = 1e-5
        selected, dropped, errors = build_ephemeris.select_terms(series, factors, budget)
        self.assertGreater(len(dropped[0][0]), 200)
        self.assertGreater(errors["bound"], budget)
        self.assertLessEqual(errors["criterion"], budget)
        self.assertEqual(selected[0][0][0][0], (1.0, 0.0, 0.0))
        # An independent evaluation on a finer grid stays within the margin.
        maximum = max(abs(sum(a * math.cos(b + c * tau) for a, b, c in dropped[0][0]))
                      for tau in (-0.1 + 0.2 * k / 4000 for k in range(4001)))
        self.assertLessEqual(build_ephemeris.SAMPLED_MARGIN * maximum + errors["tail"] +
                             errors["encoding"], budget)

    def test_float32_rounding_marks_wide_terms(self):
        # A large, fast term (Mercury's main longitude term) must stay double; a small one
        # is compact.
        large = (0.40989414977, 1.48302034195, 26087.9031415742)
        small = (0.0000001, 1.0, 100.0)
        series = [[[large, small]] + [[] for _ in range(5)]] + \
                 [[[] for _ in range(6)] for _ in range(2)]
        # The budget leaves no room for truncation, only for the encoding share.
        budget = math.radians(build_ephemeris.ENCODING_SHARE_DEG) + 1e-9
        selected, _, errors = build_ephemeris.select_terms(series, (1.0, 1.0, 1.0), budget)
        self.assertEqual(selected[0][0], [(large, True), (small, False)])
        self.assertLessEqual(errors["encoding"],
                             math.radians(build_ephemeris.ENCODING_SHARE_DEG))
        self.assertGreater(build_ephemeris.encoding_bound(large, 0), 1e-5)

    def test_builds_a_version_3_pack_within_the_share(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "ephemeris.bin"
            with contextlib.redirect_stdout(io.StringIO()):
                build_ephemeris.build(build_ephemeris.DATA, output)
            data = output.read_bytes()
        header = build_ephemeris.HEADER.unpack_from(data)
        self.assertEqual(header[:6], (b"ASEP", 3, 8, 3, 6, 4))
        count, step, first = header[6], header[7], header[9]
        directory_offset, minor_offset, meeus_offset = header[10:13]
        self.assertEqual(step, 90)
        self.assertEqual(meeus_offset - minor_offset,
                         4 * count * build_ephemeris.ELEMENTS.size)
        offset = directory_offset + build_ephemeris.DIRECTORY.size * 144
        for index in range(144):
            start, terms, wide = build_ephemeris.DIRECTORY.unpack_from(
                data, directory_offset + build_ephemeris.DIRECTORY.size * index)
            self.assertEqual(start, offset)
            self.assertLessEqual(wide, terms)
            offset += (wide * build_ephemeris.WIDE_TERM.size +
                       (terms - wide) * build_ephemeris.COMPACT_TERM.size)
        self.assertEqual(offset, minor_offset)
        # Earth's stored series (decoded as the watch does) against the full series.
        full = build_ephemeris.read_vsop(build_ephemeris.DATA / "vsop87d" / "VSOP87D.ear.gz")
        factors = build_ephemeris.axis_factors(build_ephemeris.EARTH)
        for tau in (-0.1, -0.03, 0.0, 0.026, 0.1):
            errors = []
            for axis in range(3):
                value = 0.0
                for power in range(6):
                    index = (build_ephemeris.EARTH * 3 + axis) * 6 + power
                    start, terms, wide = build_ephemeris.DIRECTORY.unpack_from(
                        data, directory_offset + build_ephemeris.DIRECTORY.size * index)
                    stored = []
                    for term in range(terms):
                        if term < wide:
                            stored.append(build_ephemeris.WIDE_TERM.unpack_from(
                                data, start + term * build_ephemeris.WIDE_TERM.size))
                        else:
                            stored.append(build_ephemeris.COMPACT_TERM.unpack_from(
                                data, start + wide * build_ephemeris.WIDE_TERM.size +
                                (term - wide) * build_ephemeris.COMPACT_TERM.size))
                    subtotal = sum(a * math.cos(b + c * tau) for a, b, c in full[axis][power])
                    subtotal -= sum(a * math.cos(b + c * tau) for a, b, c in stored)
                    value += subtotal * tau ** power
                errors.append(value * factors[axis])
            self.assertLessEqual(build_ephemeris.rss(errors),
                                 math.radians(build_ephemeris.PLANET_SHARE_DEG))
        self.assertAlmostEqual(first, 2461041.5)
        self.assertLessEqual(header[15], 43)

    def test_pluto_rows_dropped_within_budget(self):
        name, record, columns, expected = build_ephemeris.MEEUS_TABLES[2]
        rows = build_ephemeris.read_meeus_values(
            build_ephemeris.DATA / "meeus" / name, record, columns, expected)
        budget = math.radians(0.001)
        kept, bound = build_ephemeris.select_pluto(rows, budget)
        self.assertLess(len(kept), expected)
        self.assertLessEqual(bound, budget)
        self.assertEqual(kept[0], rows[0])
        everything, _ = build_ephemeris.select_pluto(rows, budget, full=True)
        self.assertEqual(everything, rows)

    def test_rejects_irregular_minor_epochs(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "minor.csv"
            fields = ("body", "jd_tdb", "a_au", "e", "incl_deg",
                      "node_deg", "peri_deg", "mean_deg")
            with path.open("w", newline="", encoding="utf-8") as output:
                writer = csv.writer(output)
                writer.writerow(fields)
                for body in build_ephemeris.MINORS:
                    writer.writerow((body, 2450000, 2, 0.1, 0, 0, 0, 0))
                    writer.writerow((body, 2450060 if body != "Ceres" else 2450061,
                                     2, 0.1, 0, 0, 0, 0))
            with self.assertRaisesRegex(ValueError, "irregular epochs"):
                build_ephemeris.read_minor(path)

    def test_meeus_table_count_and_range_are_validated(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "moon_latitude.csv"
            path.write_text("# comment\nd,m,mp,f,latitude_1e6_deg\n0,0,0,1,5128122\n",
                            encoding="ascii")
            rows = build_ephemeris.read_meeus(path, build_ephemeris.MOON_LATITUDE, 4, 1)
            self.assertEqual(build_ephemeris.MOON_LATITUDE.unpack(rows[0]),
                             (0, 0, 0, 1, 5128122))
            limited = build_ephemeris.read_meeus(
                path, build_ephemeris.MOON_LATITUDE, 4, 1, max_terms=1)
            self.assertEqual(limited, rows)
            with self.assertRaisesRegex(ValueError, "term limit"):
                build_ephemeris.read_meeus(
                    path, build_ephemeris.MOON_LATITUDE, 4, 1, max_terms=2)
            with self.assertRaisesRegex(ValueError, "term limit"):
                build_ephemeris.read_meeus(
                    path, build_ephemeris.MOON_LATITUDE, 4, 1, max_terms=0)
            with self.assertRaisesRegex(ValueError, "expected 2 terms"):
                build_ephemeris.read_meeus(path, build_ephemeris.MOON_LATITUDE, 4, 2)
            path.write_text("d,m,mp,f,latitude_1e6_deg\n0,0,0,300,1\n", encoding="ascii")
            with self.assertRaisesRegex(ValueError, "out of range"):
                build_ephemeris.read_meeus(path, build_ephemeris.MOON_LATITUDE, 4, 1)

    def test_moon_tables_keep_the_display_safe_prefix(self):
        for name, record, columns, expected in build_ephemeris.MEEUS_TABLES[:2]:
            path = build_ephemeris.DATA / "meeus" / name
            full = build_ephemeris.read_meeus(path, record, columns, expected)
            truncated = build_ephemeris.read_meeus(
                path, record, columns, expected, build_ephemeris.MOON_TERM_COUNT)
            self.assertEqual(len(full), expected)
            self.assertEqual(len(truncated), build_ephemeris.MOON_TERM_COUNT)
            self.assertEqual(truncated, full[:build_ephemeris.MOON_TERM_COUNT])


if __name__ == "__main__":
    unittest.main()
