#!/usr/bin/env python3
"""Random element sets, near-Earth and deep space: astro_sgp4 against the python `sgp4` package.

Usage: test_sgp4_sweep.py <test_sgp4 binary> [--cases N] [--deep-cases N]

`pip install sgp4` (Vallado's reference code, WGS-72). Skips when it is not installed.
Error codes must match; positions must agree within the tolerances below.
"""
import math
import random
import subprocess
import sys

try:
    from sgp4.api import WGS72, Satrec
except ImportError:
    print("test_sgp4_sweep: python 'sgp4' package not installed, skipped")
    sys.exit(0)

# Rounding differences grow with propagation time (up to 14 days here, low orbits): 1 cm.
POSITION_TOLERANCE_KM = 1e-5
VELOCITY_TOLERANCE_KM_S = 1e-8
EPOCH = 27000.0  # days after 1949 Dec 31 (2023 Dec 2); test_sgp4.c --sweep uses the same epoch
DEEP_SPAN_MIN = 1.0e5  # DS_MAX_SPAN_MIN in sgp4.c: error 7 beyond


def deep_case(rng):
    """Deep-space elements (period 225 min or more): geosynchronous, the 24 h and 12 h
    resonance bands (Molniya-like with e >= 0.5), GPS-like and other orbits, out to 14 days."""
    kind = rng.choice(["geo", "geo", "day", "molniya", "half", "other"])
    if kind == "geo":
        revs, ecc, inc = rng.uniform(0.99, 1.01), rng.uniform(0, 0.005), rng.uniform(0, 15)
    elif kind == "day":
        revs, ecc, inc = rng.uniform(0.8, 1.2), rng.uniform(0, 0.4), rng.uniform(0, 180)
    elif kind == "molniya":
        revs, ecc, inc = rng.uniform(1.9, 2.1), rng.uniform(0.5, 0.75), rng.uniform(55, 70)
    elif kind == "half":
        revs, ecc, inc = rng.uniform(1.9, 2.1), rng.uniform(0, 0.05), rng.uniform(50, 65)
    else:
        revs, ecc, inc = rng.uniform(0.3, 6.3), rng.uniform(0, 0.7), rng.uniform(0, 180)
    inc = rng.choice([inc, inc, 0.0])
    return (ecc, math.radians(inc), rng.uniform(0, 2 * math.pi), rng.uniform(0, 2 * math.pi),
            rng.uniform(0, 2 * math.pi), revs * 2 * math.pi / 1440.0,
            rng.choice([0.0, rng.uniform(-1e-4, 1e-4)]),
            rng.choice([0.0, rng.uniform(-20160, 20160), rng.uniform(-100, 1440)]))


def main():
    binary = sys.argv[1]
    count = int(sys.argv[sys.argv.index("--cases") + 1]) if "--cases" in sys.argv else 3000
    deep_count = int(sys.argv[sys.argv.index("--deep-cases") + 1]) if "--deep-cases" in sys.argv else 1500
    rng = random.Random(105)
    cases = []
    while len(cases) < count:
        revs = rng.uniform(11.0, 16.9)
        if rng.random() < 0.15:
            revs = rng.uniform(6.5, 11.0)  # up to period ~220 min
        bstar = rng.choice([0.0, rng.uniform(-1e-4, 1e-3), rng.uniform(0, 0.02)])
        # Strong drag over days is chaotic (a decaying orbit amplifies 1e-16 rounding
        # differences to centimetres), so keep it to the first day or so.
        span = 20000 if abs(bstar) < 2e-3 else 1500
        cases.append((
            rng.choice([0.0, 1e-5, rng.uniform(0, 0.02), rng.uniform(0, 0.25)]),  # e
            math.radians(rng.choice([0.0, 180.0, rng.uniform(0, 180)])),  # inclination
            rng.uniform(0, 2 * math.pi), rng.uniform(0, 2 * math.pi), rng.uniform(0, 2 * math.pi),
            revs * 2 * math.pi / 1440.0,  # rad/min
            bstar,
            rng.choice([0.0, rng.uniform(-2000, span), rng.uniform(-100, 400)]),  # minutes
        ))
    deep_rng = random.Random(125)
    cases += [deep_case(deep_rng) for _ in range(deep_count)]
    text = "".join(" ".join(repr(x) for x in case) + "\n" for case in cases)
    result = subprocess.run([binary, "--sweep"], input=text, capture_output=True, text=True,
                            check=True)
    lines = result.stdout.splitlines()
    assert len(lines) == len(cases), (len(lines), len(cases))
    compared = mismatches = deep = 0
    worst_r = worst_v = deep_r = deep_v = 0.0
    for case, line in zip(cases, lines):
        ecc, inc, raan, argp, anomaly, n, bstar, t = case
        values = line.split()
        code = int(values[0])
        sat = Satrec()
        sat.sgp4init(WGS72, "i", 1, EPOCH, bstar, 0.0, 0.0, ecc, argp, inc, anomaly, n, raan)
        error, r, v = sat.sgp4_tsince(t)
        if code == -1:
            print("unexpected init refusal", case)
            mismatches += 1
            continue
        if sat.method == "d":
            deep += 1
            if abs(t) > DEEP_SPAN_MIN:
                if code != 7:
                    print("expected error 7 beyond the deep-space span", case)
                    mismatches += 1
                continue
        if error != code:
            print("error code mismatch: ours %d, sgp4 %d" % (code, error), case)
            mismatches += 1
            continue
        if code:
            compared += 1
            continue
        mine = [float(x) for x in values[1:]]
        dr = max(abs(a - b) for a, b in zip(mine[:3], r))
        dv = max(abs(a - b) for a, b in zip(mine[3:], v))
        worst_r, worst_v = max(worst_r, dr), max(worst_v, dv)
        if sat.method == "d":
            deep_r, deep_v = max(deep_r, dr), max(deep_v, dv)
        compared += 1
        if dr > POSITION_TOLERANCE_KM or dv > VELOCITY_TOLERANCE_KM_S:
            print("mismatch dr=%.3g dv=%.3g" % (dr, dv), case)
            mismatches += 1
    print("sgp4 sweep: %d cases compared (%d deep space), max position error %.3g km, "
          "max velocity error %.3g km/s (deep space %.3g km, %.3g km/s)"
          % (compared, deep, worst_r, worst_v, deep_r, deep_v))
    if mismatches:
        print("%d mismatches" % mismatches)
        sys.exit(1)


main()
