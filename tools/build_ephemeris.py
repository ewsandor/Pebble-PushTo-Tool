#!/usr/bin/env python3
"""Compile offline VSOP87D, Meeus and JPL Horizons inputs into a streaming resource."""

import argparse
import csv
import gzip
import math
import re
import struct
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "ephemeris"
PLANETS = ("mer", "ven", "ear", "mar", "jup", "sat", "ura", "nep")
MINORS = ("Vesta", "Juno", "Ceres", "Pallas")
EARTH = PLANETS.index("ear")
FORMAT_VERSION = 3
HEADER = struct.Struct("<4sBBBBHHHHdIIIHHHH")
# offset, term count, count of leading wide terms (the rest are compact).
DIRECTORY = struct.Struct("<IHH")
WIDE_TERM = struct.Struct("<ddd")
COMPACT_TERM = struct.Struct("<fff")
# a, e, i, node, perihelion, mean anomaly; the epoch is first_epoch + index * step.
ELEMENTS = struct.Struct("<6f")
# Meeus chapter 47 tables 47.A/47.B and chapter 37 table 37.A.
MOON_LONGITUDE = struct.Struct("<bbbbii")
MOON_LATITUDE = struct.Struct("<bbbbi")
PLUTO = struct.Struct("<bbbx6f")
# The six-row suffix stays below the 0.002-degree apparent-position budget.
MOON_TERM_COUNT = 54
MEEUS_TABLES = (
    ("moon_longitude.csv", MOON_LONGITUDE, 4, 60),
    ("moon_latitude.csv", MOON_LATITUDE, 4, 60),
    ("pluto.csv", PLUTO, 3, 43),
)

# Display resolution is the accuracy threshold (docs/DESIGN.md section 7.9): truncation plus
# compact encoding may move a body's topocentric position by at most SHARE_DEG. For a planet
# the share is split between its own series and Earth's; each half includes the float32
# encoding error, which gets ENCODING_SHARE_DEG of it.
SHARE_DEG = 0.002
PLANET_SHARE_DEG = SHARE_DEG / 2
ENCODING_SHARE_DEG = 0.0001
# 1900-2100 in Julian millennia from J2000.
TAU_MAX = 0.1
# Upper bound on heliocentric distance over 1900-2100 (full series sampled, rounded up).
MAX_RADIUS_AU = (0.47, 0.73, 1.02, 1.67, 5.5, 10.1, 20.2, 30.4)
# Minimum geocentric distance. Earth's series is judged at Venus's, the closest user; the Sun
# (0.98 AU) is covered by it.
MIN_DISTANCE_AU = (0.55, 0.26, 0.26, 0.37, 3.9, 8.0, 17.3, 28.8)
# Pluto over its 1885-2099 validity range (Meeus chapter 37).
PLUTO_MAX_RADIUS_AU = 49.5
PLUTO_MIN_DISTANCE_AU = 28.6
# A minor planet is at least perihelion minus Earth's aphelion from Earth.
EARTH_APHELION_AU = 1.0168
GAUSS_K = 0.01720209895
SAMPLES = 401


def read_vsop(path):
    series = [[[] for _ in range(6)] for _ in range(3)]
    current = None
    header = re.compile(r"VARIABLE\s+([123]).*\*T\*\*(\d)\s+(\d+)\s+TERMS?")
    expected = 0
    with gzip.open(path, "rt", encoding="ascii") as source:
        for line in source:
            if line.startswith(" VSOP87 VERSION"):
                if current is not None and len(current) != expected:
                    raise ValueError(f"{path}: incorrect number of terms in a series")
                match = header.search(line)
                if not match or int(match.group(2)) >= 6:
                    raise ValueError(f"{path}: invalid VSOP87D series header")
                coordinate, power, expected = map(int, match.groups())
                current = series[coordinate - 1][power]
                if current:
                    raise ValueError(f"{path}: duplicate VSOP87D series")
            elif line.strip():
                if current is None:
                    raise ValueError(f"{path}: term before series header")
                try:
                    values = tuple(float(part) for part in line.split()[-3:])
                except ValueError as exc:
                    raise ValueError(f"{path}: invalid VSOP87D term") from exc
                if len(values) != 3 or not all(math.isfinite(v) for v in values):
                    raise ValueError(f"{path}: invalid VSOP87D term")
                current.append(values)
    if current is None or len(current) != expected or any(not axis[0] for axis in series):
        raise ValueError(f"{path}: incomplete VSOP87D data")
    return series


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def axis_factors(planet):
    """Radians of geocentric direction per unit of L, B (radians) and R (AU)."""
    radius, distance = MAX_RADIUS_AU[planet], MIN_DISTANCE_AU[planet]
    return (radius / distance, radius / distance, 1.0 / distance)


def term_bound(term, power):
    """Guaranteed |A cos(B + C tau) tau^n| over |tau| <= TAU_MAX."""
    return abs(term[0]) * TAU_MAX ** power


def encoding_bound(term, power):
    """Guaranteed change of A cos(B + C tau) tau^n when A, B and C are rounded to float32."""
    amplitude, phase, frequency = term
    d_amplitude = abs(amplitude - f32(amplitude))
    d_angle = abs(phase - f32(phase)) + abs(frequency - f32(frequency)) * TAU_MAX
    return (d_amplitude + (abs(amplitude) + d_amplitude) * d_angle) * TAU_MAX ** power


def rss(values):
    return math.sqrt(sum(value * value for value in values))


def select_terms(series, factors, budget, full=False):
    """Choose kept and wide terms for one body.

    Drops the terms with the smallest guaranteed angular effect first (greedy over every
    axis and power) while the root-sum-square of the per-axis bounds fits `budget` less the
    encoding share. Then marks the terms with the largest float32 rounding effect as wide until
    the compact terms' encoding bound fits the encoding share. Returns per-series lists of
    (term, wide) in source order, the per-axis truncation and encoding bounds (radians) and the
    dropped terms.
    """
    kept = [[[True] * len(terms) for terms in axis] for axis in series]
    dropped_bound = [0.0, 0.0, 0.0]
    if not full:
        candidates = sorted((term_bound(term, power) * factors[axis], axis, power, index)
                            for axis in range(3) for power in range(6)
                            for index, term in enumerate(series[axis][power]))
        limit = budget - ENCODING_SHARE_DEG * math.pi / 180
        for weight, axis, power, index in candidates:
            trial = list(dropped_bound)
            trial[axis] += weight
            if rss(trial) <= limit:
                dropped_bound = trial
                kept[axis][power][index] = False
    wide = [[[full] * len(terms) for terms in axis] for axis in series]
    encoding = [0.0, 0.0, 0.0]
    if not full:
        errors = sorted(((encoding_bound(term, power) * factors[axis], axis, power, index)
                         for axis in range(3) for power in range(6)
                         for index, term in enumerate(series[axis][power])
                         if kept[axis][power][index]), reverse=True)
        for weight, axis, _, _ in errors:
            encoding[axis] += weight
        limit = ENCODING_SHARE_DEG * math.pi / 180
        for weight, axis, power, index in errors:
            if rss(encoding) <= limit:
                break
            wide[axis][power][index] = True
            encoding[axis] -= weight
    selected = [[[(term, wide[axis][power][index])
                  for index, term in enumerate(series[axis][power])
                  if kept[axis][power][index]] for power in range(6)] for axis in range(3)]
    dropped = [[[term for index, term in enumerate(series[axis][power])
                 if not kept[axis][power][index]] for power in range(6)] for axis in range(3)]
    return selected, dropped_bound, encoding, dropped


def encoded(term, wide):
    return term if wide else tuple(f32(value) for value in term)


def sampled_error(selected, dropped, factors, samples=SAMPLES):
    """Largest sampled angle (radians) between the full series and the stored series."""
    maximum = 0.0
    for index in range(samples):
        tau = -TAU_MAX + 2 * TAU_MAX * index / (samples - 1)
        errors = []
        for axis in range(3):
            value = 0.0
            for power in range(6):
                subtotal = sum(a * math.cos(b + c * tau) for a, b, c in dropped[axis][power])
                for term, wide in selected[axis][power]:
                    if not wide:
                        a, b, c = term
                        stored_a, stored_b, stored_c = encoded(term, False)
                        subtotal += (a * math.cos(b + c * tau) -
                                     stored_a * math.cos(stored_b + stored_c * tau))
                value += subtotal * tau ** power
            errors.append(value * factors[axis])
        maximum = max(maximum, rss(errors))
    return maximum


def read_minor(path):
    groups = {name: [] for name in MINORS}
    with path.open(encoding="utf-8", newline="") as source:
        reader = csv.DictReader(line for line in source if not line.startswith("#"))
        for row in reader:
            name = row["body"]
            if name not in groups:
                raise ValueError(f"{path}: unknown minor planet {name!r}")
            fields = ("jd_tdb", "a_au", "e", "incl_deg", "node_deg", "peri_deg", "mean_deg")
            values = tuple(float(row[field]) for field in fields)
            if not all(math.isfinite(value) for value in values):
                raise ValueError(f"{path}: non-finite element")
            if values[1] <= 0 or not 0 <= values[2] < 1:
                raise ValueError(f"{path}: invalid elliptic orbit")
            groups[name].append(values)
    count = len(groups[MINORS[0]])
    if count < 2 or count > 65535 or any(len(group) != count for group in groups.values()):
        raise ValueError(f"{path}: inconsistent minor-planet epoch counts")
    first = groups[MINORS[0]][0][0]
    step = groups[MINORS[0]][1][0] - first
    if step != int(step) or not 1 <= step <= 65535:
        raise ValueError(f"{path}: epoch spacing must be a positive whole number of days")
    for name, group in groups.items():
        for index, values in enumerate(group):
            if abs(values[0] - (first + index * step)) > 1e-7:
                raise ValueError(f"{path}: irregular epochs for {name}")
    return groups, first, int(step), count


def read_meeus_values(path, record, integer_columns, expected):
    rows = []
    with path.open(encoding="ascii", newline="") as source:
        reader = csv.reader(line for line in source if not line.startswith("#"))
        next(reader, None)
        for row in reader:
            if len(row) != len(record.unpack(bytes(record.size))):
                raise ValueError(f"{path}: unexpected column count")
            try:
                values = [int(value) for value in row[:integer_columns]]
                values += [int(value) if record.format[-1] == "i" else float(value)
                           for value in row[integer_columns:]]
            except ValueError as exc:
                raise ValueError(f"{path}: invalid coefficient") from exc
            if not all(math.isfinite(value) for value in values):
                raise ValueError(f"{path}: non-finite coefficient")
            try:
                record.pack(*values)
            except (struct.error, OverflowError) as exc:
                raise ValueError(f"{path}: coefficient out of range") from exc
            rows.append(values)
    if len(rows) != expected:
        raise ValueError(f"{path}: expected {expected} terms, got {len(rows)}")
    return rows


def read_meeus(path, record, integer_columns, expected, max_terms=None):
    rows = [record.pack(*values)
            for values in read_meeus_values(path, record, integer_columns, expected)]
    if max_terms is not None and not 1 <= max_terms <= expected:
        raise ValueError(f"{path}: term limit must be between 1 and {expected}")
    return rows if max_terms is None else rows[:max_terms]


def select_pluto(rows, budget, full=False):
    """Keep the Meeus 37.A rows whose dropping would exceed `budget` radians.

    Each row adds A sin + B cos to longitude and latitude (degrees) and radius (AU), so
    hypot(A, B) bounds it exactly. The float32 rounding of the kept rows is bounded too.
    Returns the kept rows and the guaranteed bound (radians).
    """
    factors = (math.radians(PLUTO_MAX_RADIUS_AU / PLUTO_MIN_DISTANCE_AU),
               math.radians(PLUTO_MAX_RADIUS_AU / PLUTO_MIN_DISTANCE_AU),
               1.0 / PLUTO_MIN_DISTANCE_AU)

    def amplitudes(row):
        return [math.hypot(row[3 + 2 * axis], row[4 + 2 * axis]) * factors[axis]
                for axis in range(3)]

    def rounding(row):
        return [(abs(row[3 + 2 * axis] - f32(row[3 + 2 * axis])) +
                 abs(row[4 + 2 * axis] - f32(row[4 + 2 * axis]))) * factors[axis]
                for axis in range(3)]

    encoding = [sum(rounding(row)[axis] for row in rows) for axis in range(3)]
    dropped = [0.0, 0.0, 0.0]
    kept = [True] * len(rows)
    if not full:
        # Smallest rows first; a row that does not fit is kept and the next one is tried.
        for index in sorted(range(len(rows)), key=lambda i: max(amplitudes(rows[i]))):
            trial = [dropped[axis] + amplitudes(rows[index])[axis] for axis in range(3)]
            if rss([trial[axis] + encoding[axis] for axis in range(3)]) <= budget:
                dropped = trial
                kept[index] = False
    bound = rss([dropped[axis] + encoding[axis] for axis in range(3)])
    return [row for row, keep in zip(rows, kept) if keep], bound


def minor_position(elements, jd):
    """Heliocentric J2000 ecliptic position, as minor_heliocentric() in ephemeris.c."""
    epoch, a, e, incl, node, peri, mean = elements
    mean = math.radians(mean) + GAUSS_K * (jd - epoch) / (a * math.sqrt(a))
    eccentric = mean
    for _ in range(50):
        eccentric -= (eccentric - e * math.sin(eccentric) - mean) / (1 - e * math.cos(eccentric))
    anomaly = math.atan2(math.sqrt(1 - e * e) * math.sin(eccentric), math.cos(eccentric) - e)
    radius = a * (1 - e * math.cos(eccentric))
    argument = math.radians(peri) + anomaly
    node, incl = math.radians(node), math.radians(incl)
    return (radius * (math.cos(node) * math.cos(argument) -
                      math.sin(node) * math.sin(argument) * math.cos(incl)),
            radius * (math.sin(node) * math.cos(argument) +
                      math.cos(node) * math.sin(argument) * math.cos(incl)),
            radius * math.sin(argument) * math.sin(incl))


def minor_encoding_error(groups, step, earth_bound_au):
    """Largest angle (radians) from storing the elements as float32, plus Earth's bound.

    Positions from the double and float32 elements are compared at the epoch and up to half
    the spacing on either side, divided by the smallest possible geocentric distance.
    """
    maximum = 0.0
    for group in groups.values():
        for elements in group:
            stored = (elements[0],) + tuple(f32(value) for value in elements[1:])
            distance = elements[1] * (1 - elements[2]) - EARTH_APHELION_AU
            for fraction in (-0.5, -0.25, 0, 0.25, 0.5):
                jd = elements[0] + fraction * step
                full = minor_position(elements, jd)
                short = minor_position(stored, jd)
                error = math.dist(full, short) + earth_bound_au
                maximum = max(maximum, error / distance)
    return maximum


def build(data_path, output_path, full_moon_series=False, full_vsop=False):
    groups, first, step, count = read_minor(data_path / "minor_planets.csv")
    share = math.radians(PLANET_SHARE_DEG)
    body_series = []
    earth_bound_au = 0.0
    for planet, name in enumerate(PLANETS):
        series = read_vsop(data_path / "vsop87d" / f"VSOP87D.{name}.gz")
        factors = axis_factors(planet)
        selected, dropped_bound, encoding, dropped = select_terms(series, factors, share,
                                                                  full_vsop)
        bound = rss([dropped_bound[axis] + encoding[axis] for axis in range(3)])
        if bound > share:
            raise ValueError(f"{name}: VSOP87D bound exceeds the accuracy share")
        if planet == EARTH:
            earth_bound_au = bound * MIN_DISTANCE_AU[EARTH]
        terms = [term for axis in selected for power in axis for term in power]
        if not full_vsop:
            error = sampled_error(selected, dropped, factors)
            if error > bound * (1 + 1e-9):
                raise ValueError(f"{name}: sampled error exceeds the guaranteed bound")
            print(f"{name}: {len(terms)} terms ({sum(wide for _, wide in terms)} wide); "
                  f"bound {math.degrees(bound):.6f} deg, "
                  f"sampled maximum {math.degrees(error):.6f} deg at "
                  f"{MIN_DISTANCE_AU[planet]} AU", flush=True)
        body_series.append(selected)
    directory_count = len(PLANETS) * 3 * 6
    offset = HEADER.size + DIRECTORY.size * directory_count
    directory = bytearray()
    terms_blob = bytearray()
    for body in body_series:
        for axis in body:
            for series in axis:
                wide = [term for term, is_wide in series if is_wide]
                compact = [term for term, is_wide in series if not is_wide]
                if len(series) > 65535:
                    raise ValueError("VSOP87D series exceeds resource format limits")
                directory.extend(DIRECTORY.pack(offset + len(terms_blob), len(series),
                                                len(wide)))
                for term in wide:
                    terms_blob.extend(WIDE_TERM.pack(*term))
                for term in compact:
                    terms_blob.extend(COMPACT_TERM.pack(*term))
    minor_offset = offset + len(terms_blob)
    minor_error = minor_encoding_error(groups, step, earth_bound_au)
    if minor_error > math.radians(SHARE_DEG):
        raise ValueError("minor-planet float32 elements exceed the accuracy share")
    minor_blob = bytearray()
    for name in MINORS:
        for elements in groups[name]:
            minor_blob.extend(ELEMENTS.pack(*elements[1:]))
    print(f"Minor planets: {count} epochs every {step} days; float32 plus Earth "
          f"{math.degrees(minor_error):.6f} deg", flush=True)
    meeus_offset = minor_offset + len(minor_blob)
    meeus_blob = bytearray()
    meeus_counts = []
    for name, record, integer_columns, expected in MEEUS_TABLES:
        path = data_path / "meeus" / name
        if name == "pluto.csv":
            pluto_budget = (math.radians(SHARE_DEG) -
                            earth_bound_au / PLUTO_MIN_DISTANCE_AU)
            rows, pluto_bound = select_pluto(
                read_meeus_values(path, record, integer_columns, expected), pluto_budget,
                full_vsop)
            rows = [record.pack(*values) for values in rows]
            print(f"Pluto: {len(rows)} of {expected} rows; bound "
                  f"{math.degrees(pluto_bound):.6f} deg plus Earth "
                  f"{math.degrees(earth_bound_au / PLUTO_MIN_DISTANCE_AU):.6f} deg",
                  flush=True)
        else:
            limit = MOON_TERM_COUNT if not full_moon_series else None
            rows = read_meeus(path, record, integer_columns, expected, limit)
        meeus_counts.append(len(rows))
        for row in rows:
            meeus_blob.extend(row)
    if not full_moon_series:
        print(f"Moon: {meeus_counts[0]} longitude/radius and "
              f"{meeus_counts[1]} latitude terms "
              f"({MEEUS_TABLES[0][3] - meeus_counts[0]} dropped from each table)",
              flush=True)
    header = HEADER.pack(b"ASEP", FORMAT_VERSION, len(PLANETS), 3, 6, len(MINORS), count,
                         step, 0, first, HEADER.size, minor_offset, meeus_offset,
                         *meeus_counts, 0)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(header + directory + terms_blob + minor_blob + meeus_blob)
    print(f"Built ephemeris resource ({output_path.stat().st_size} bytes: VSOP terms "
          f"{len(terms_blob)}, minor planets {len(minor_blob)}, Moon and Pluto "
          f"{len(meeus_blob)}, header and directory {offset}): {output_path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, default=DATA)
    parser.add_argument("--output", type=Path, default=ROOT / "resources/ephemeris.bin")
    parser.add_argument("--full-moon-series", action="store_true",
                        help="keep every Moon term (for host-test reference resources)")
    parser.add_argument("--full-vsop", action="store_true",
                        help="keep every VSOP87D term as doubles and every Pluto row "
                             "(for host-test reference resources)")
    args = parser.parse_args()
    try:
        build(args.data, args.output, args.full_moon_series, args.full_vsop)
    except (OSError, ValueError, KeyError, struct.error) as exc:
        parser.exit(1, f"ephemeris build failed: {exc}\n")


if __name__ == "__main__":
    main()
