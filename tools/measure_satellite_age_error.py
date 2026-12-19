#!/usr/bin/env python3
"""Measure how SGP4 position error grows with element age (issue #106).

Method
------
CelesTrak publishes only the current element set, so past element sets cannot be propagated
forward to today. Instead, today's element set is propagated BACKWARD to past times and compared
with JPL Horizons, whose trajectories for the ISS (-125544) and Hubble (-48) are concatenations of
the published element sets, each used near its own epoch (about 1 km). The backward error stands
in for the forward error; see test/astro/data/satellites/README.md for the limitations.

For each satellite and each age (days before the element epoch) the script reports:
  * the geocentric position error (km) against Horizons ICRF vectors over a window of at least two
    orbits (1-minute steps), split into along-track, cross-track and radial parts;
  * the sky-angle error of the topocentric position (great circle between predicted and Horizons
    airless az/el) for every pass above 0 degrees within +-1 day of that age, at two sites.

Issue #125 adds two geosynchronous satellites, GOES 18 (NORAD 51850, station-kept) and GOES 1
(NORAD 8366, drifting), with their own sampling (see GEO below): vectors over a full 24 h orbit at
10-minute steps and az/el every 30 minutes at Kitt Peak and Mauna Kea, since nothing rises or
sets. It reports whether the LEO model covers them under the 0.67 rule, a fitted deep-space
envelope, and cutoff ages at 36,000 km. The ISS/HST output is unchanged.

It then checks the error model in src/c/astro/accuracy.h,
    e_km(age) = E0 + A*|age| + B*age^2,   error_deg = atan(e_km / range_km),
against every measured point: each km error is below e_km(age) and each angular error is below
atan(e_km(age) / range) at the measured range. It prints the cutoff ages for 1, 0.1 and 0.05
degrees at 500 km and 1500 km range.

Usage
-----
  python3 tools/measure_satellite_age_error.py          # offline, from the committed data
  python3 tools/measure_satellite_age_error.py --fetch  # re-download into the data directory
  python3 tools/measure_satellite_age_error.py --fetch --only G18 G1  # only some satellites
                                                        # (an existing element file is reused)

Requires the pinned packages in tools/requirements-satellites.txt (sgp4, skyfield). Skyfield's
built-in timescale data are used, so the offline run needs no network.
"""
import argparse
import datetime as dt
import json
import math
import pathlib
import sys
import urllib.parse
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1]
DATA = ROOT / "test" / "astro" / "data" / "satellites"
RULE = 0.67  # every measured point must be at most this fraction of the model (1.5x margin)
DATE_OVERRIDE = None  # --date, or today with --fetch: file name suffix for every satellite

# Model constants; must match ASTRO_SAT_ERROR_* in src/c/astro/accuracy.h.
E0_KM = 1.0
A_KM_PER_DAY = 1.0
B_KM_PER_DAY2 = 0.3

# Each class has its own window and sampling. LEO (issue #106): vectors over more than two orbits
# of a 92-96 minute orbit at 1-minute steps, and every pass within +-1 day of an age. GEO
# (issue #125): the orbit period is about one day and nothing rises or sets, so vectors over one
# full orbit (24 h) at 10-minute steps, and az/el every 30 minutes over 24 h around each age.
LEO = dict(vector_window_min=200, vector_step_min=1, observer_step_min=1, pass_window_days=1.0,
           observer_cut="0")
GEO = dict(vector_window_min=1440, vector_step_min=10, observer_step_min=30, pass_window_days=0.5,
           observer_cut="0")
SATELLITES = [
    # (NORAD id, Horizons command, label, data date (file name suffix), class)
    (25544, "-125544", "ISS", "2026-12-12", LEO),
    (20580, "-48", "HST", "2026-12-12", LEO),
    (51850, "-151850", "G18", "2026-12-19", GEO),   # GOES 18, station-kept at about 137 W
    (8366, "-108366", "G1", "2026-12-19", GEO),     # GOES 1 (SMS-C), drifting, inclination 4
]
SITES_LEO = [
    # (key, Horizons SITE_COORD east-lon,lat,alt-km, label)
    ("greenwich", "-0.0015,51.4778,0.046", "Greenwich 51.5N"),
    ("kittpeak", "-111.5967,31.9583,2.096", "Kitt Peak 32.0N"),
]
# GOES 18 is at 137 W and GOES 1 drifted from 118 W to 116 W in the 14 days before its epoch;
# both are well above the horizon at Kitt Peak (el 50 to 58 deg) and Mauna Kea (el 33 to 59).
SITES_GEO = [
    ("kittpeak", "-111.5967,31.9583,2.096", "Kitt Peak 32.0N"),
    ("maunakea", "-155.4681,19.8207,4.205", "Mauna Kea 19.8N"),
]
AGES_DAYS = [0.25, 0.5, 1, 2, 3, 4, 5, 7, 10, 14]
OBSERVER_SPAN_DAYS = 15  # epoch - 15 d .. epoch covers +-1 d around 14 d

CELESTRAK_URL = "http://celestrak.org/NORAD/elements/gp.php?CATNR={}&FORMAT=JSON"
HORIZONS_URL = "https://ssd.jpl.nasa.gov/api/horizons.api"


def data_date(date):
    return DATE_OVERRIDE or date


def sites_of(cls):
    return SITES_GEO if cls is GEO else SITES_LEO


def omm_path(norad, date):
    return DATA / f"celestrak_omm_{norad}_{data_date(date)}.json"


def vector_path(norad, date):
    return DATA / f"horizons_vectors_{norad}_{data_date(date)}.csv"


def observer_path(norad, site, date):
    return DATA / f"horizons_observer_{norad}_{site}_{data_date(date)}.csv"


MODEL = (E0_KM, A_KM_PER_DAY, B_KM_PER_DAY2)


def model_km(age_days, model=MODEL):
    age = abs(age_days)
    return model[0] + model[1] * age + model[2] * age * age


def model_deg(age_days, range_km):
    return math.degrees(math.atan(model_km(age_days) / range_km))


def cutoff_age(limit_deg, range_km, model=MODEL):
    """Age in days at which the model reaches limit_deg at range_km."""
    e = range_km * math.tan(math.radians(limit_deg)) - model[0]
    if e <= 0:
        return 0.0
    return (-model[1] + math.sqrt(model[1] ** 2 + 4 * model[2] * e)) / (2 * model[2])


# ---------------------------------------------------------------------------------------------
# Fetching


def epoch_jd(omm):
    epoch = dt.datetime.fromisoformat(omm["EPOCH"]).replace(tzinfo=dt.timezone.utc)
    j2000 = dt.datetime(2000, 1, 1, 12, tzinfo=dt.timezone.utc)
    return 2451545.0 + (epoch - j2000).total_seconds() / 86400.0


def jd_text(jd):
    t = dt.datetime(2000, 1, 1, 12) + dt.timedelta(days=jd - 2451545.0)
    return t.strftime("%Y-%m-%d %H:%M")


def floor_minute_jd(jd):
    return math.floor((jd - 0.5) * 1440.0) / 1440.0 + 0.5


def horizons(params):
    query = {"format": "text"}
    query.update({k: f"'{v}'" for k, v in params.items()})
    url = HORIZONS_URL + "?" + urllib.parse.urlencode(query)
    with urllib.request.urlopen(url, timeout=300) as response:
        text = response.read().decode()
    if "$$SOE" not in text:
        raise RuntimeError(f"Horizons returned no data for {params}:\n{text[:2000]}")
    rows = []
    inside = False
    for line in text.splitlines():
        if line.startswith("$$SOE"):
            inside = True
        elif line.startswith("$$EOE"):
            inside = False
        elif inside and line.strip() and not line.startswith(">"):
            fields = [field.strip() for field in line.split(",")]
            try:
                float(fields[0])
            except ValueError:
                continue  # e.g. "No ephemeris meets criteria": the target never rises
            rows.append(fields)
    return url, rows


def write_csv(path, header, urls, rows, date):
    with open(path, "w") as out:
        out.write(f"# Source: NASA/JPL Horizons API, retrieved {data_date(date)}\n")
        for url in urls:
            out.write(f"# Query: {url}\n")
        out.write(header + "\n")
        for row in rows:
            out.write(",".join(row) + "\n")


def fetch(labels):
    DATA.mkdir(parents=True, exist_ok=True)
    for norad, command, label, date, cls in SATELLITES:
        if labels and label not in labels:
            continue
        if omm_path(norad, date).exists():
            raw = omm_path(norad, date).read_bytes()  # keep the committed element set
        else:
            with urllib.request.urlopen(CELESTRAK_URL.format(norad), timeout=120) as response:
                raw = response.read()
            omm_path(norad, date).write_bytes(raw)
        omm = json.loads(raw)[0]
        epoch = epoch_jd(omm)
        print(f"{label}: epoch {omm['EPOCH']} (JD {epoch:.6f})")

        rows, urls = [], []
        for age in AGES_DAYS:
            mid = floor_minute_jd(epoch - age)
            half = cls["vector_window_min"] / 2880.0
            start, stop = mid - half, mid + half
            url, part = horizons({
                "COMMAND": command, "EPHEM_TYPE": "VECTORS", "CENTER": "500@399",
                "REF_SYSTEM": "ICRF", "REF_PLANE": "FRAME", "VEC_TABLE": "1",
                "CSV_FORMAT": "YES", "TIME_TYPE": "UT", "OUT_UNITS": "KM-S",
                "START_TIME": jd_text(start), "STOP_TIME": jd_text(stop),
                "STEP_SIZE": f"{cls['vector_step_min']}m",
            })
            urls.append(url)
            rows += [[f"{float(r[0]):.9f}"] + [f"{float(x):.4f}" for x in r[2:5]] for r in part]
        write_csv(vector_path(norad, date), "jd_utc,x_km,y_km,z_km", urls, rows, date)

        stop = floor_minute_jd(epoch)
        start = stop - OBSERVER_SPAN_DAYS
        for site, coord, _ in sites_of(cls):
            url, part = horizons({
                "COMMAND": command, "EPHEM_TYPE": "OBSERVER", "CENTER": "coord@399",
                "COORD_TYPE": "GEODETIC", "SITE_COORD": coord, "QUANTITIES": "4,20",
                "ANG_FORMAT": "DEG", "APPARENT": "AIRLESS", "CAL_FORMAT": "JD",
                "RANGE_UNITS": "KM", "ELEV_CUT": cls["observer_cut"], "EXTRA_PREC": "YES", "CSV_FORMAT": "YES",
                "START_TIME": jd_text(start), "STOP_TIME": jd_text(stop),
                "STEP_SIZE": f"{cls['observer_step_min']}m",
            })
            rows = [[f"{float(r[0]):.9f}", f"{float(r[3]):.6f}", f"{float(r[4]):.6f}",
                     f"{float(r[5]):.3f}"] for r in part]
            write_csv(observer_path(norad, site, date), "jd_utc,az_deg,el_deg,range_km", [url], rows,
                      date)
            print(f"  {site}: {len(rows)} rows above 0 deg")


# ---------------------------------------------------------------------------------------------
# Measurement


def read_csv(path):
    rows = []
    for line in path.read_text().splitlines():
        if line.startswith("#") or line.startswith("jd_"):
            continue
        rows.append([float(x) for x in line.split(",")])
    return rows


def unit(v):
    return v / (v ** 2).sum(axis=0) ** 0.5


def measure():
    try:
        import numpy as np
        from sgp4 import omm as sgp4_omm
        from sgp4.api import Satrec
        from skyfield.api import EarthSatellite, load, wgs84
    except ImportError as error:
        sys.exit(f"missing dependency ({error}); pip install -r tools/requirements-satellites.txt")

    ts = load.timescale(builtin=True)

    def times(jd_utc):
        # The data span has no leap second, so UTC seconds from a fixed midnight are exact.
        base = 2461385.5  # 2026-12-11 00:00 UTC
        return ts.utc(2026, 12, 11, 0, 0, (np.asarray(jd_utc) - base) * 86400.0)

    km_table = {}      # (label, age) -> (total, along, cross, radial)
    ang_table = {}     # (label, age) -> (max deg, range at max, model deg there)
    km_points = {}     # class -> [(age, km)]
    ang_points = {}    # class -> [(age, deg, range)]
    by_label = {}      # label -> ([(age, km)], [(age, deg, range)])
    for norad, _, label, date, cls in SATELLITES:
        omm = json.loads(omm_path(norad, date).read_text())[0]
        satrec = Satrec()
        sgp4_omm.initialize(satrec, omm)
        sat = EarthSatellite.from_satrec(satrec, ts)
        epoch = epoch_jd(omm)
        km_list = km_points.setdefault(id(cls), [])
        ang_list = ang_points.setdefault(id(cls), [])
        by_label[label] = ([], [])

        vec = np.array(read_csv(vector_path(norad, date)))
        t = times(vec[:, 0])
        state = sat.at(t)
        r, v = state.position.km, state.velocity.km_per_s
        diff = r - vec[:, 1:4].T
        radial = unit(r)
        cross = unit(np.cross(r.T, v.T).T)
        along = np.cross(cross.T, radial.T).T
        total = (diff ** 2).sum(axis=0) ** 0.5
        parts = [np.abs((diff * axis).sum(axis=0)) for axis in (along, cross, radial)]
        age = epoch - vec[:, 0]
        km_list += list(zip(age, total))
        by_label[label][0].extend(zip(age, total))
        for nominal in AGES_DAYS:
            sel = np.abs(age - nominal) <= cls["vector_window_min"] / 2880.0 + 1e-6
            i = np.flatnonzero(sel)[np.argmax(total[sel])]
            km_table[(label, nominal)] = (float(age[i]),) + tuple(
                float(p[sel].max()) for p in [total] + parts)

        for site, coord, _ in sites_of(cls):
            lon, lat, alt = (float(x) for x in coord.split(","))
            topos = wgs84.latlon(lat, lon, elevation_m=alt * 1000.0)
            obs = np.array(read_csv(observer_path(norad, site, date)))
            if not len(obs):
                continue
            alt_p, az_p, dist_p = (sat - topos).at(times(obs[:, 0])).altaz()
            el1, az1 = np.radians(obs[:, 2]), np.radians(obs[:, 1])
            el2, az2 = alt_p.radians, az_p.radians
            cos_sep = (np.sin(el1) * np.sin(el2) +
                       np.cos(el1) * np.cos(el2) * np.cos(az1 - az2))
            sep = np.degrees(np.arccos(np.clip(cos_sep, -1, 1)))
            age = epoch - obs[:, 0]
            ang_list += list(zip(age, sep, obs[:, 3]))
            by_label[label][1].extend(zip(age, sep, obs[:, 3]))
            for nominal in AGES_DAYS:
                sel = np.abs(age - nominal) <= cls["pass_window_days"]
                if not sel.any():
                    continue
                i = np.flatnonzero(sel)[np.argmax(sep[sel])]
                key = (label, nominal)
                best = ang_table.get(key)
                # The LEO comparison against best[0] (an age, not an angle) is the #106 behaviour;
                # keep it so the ISS/HST table stays as published. GEO compares the angles.
                if best is None or sep[i] > best[0 if cls is LEO else 1]:
                    ang_table[key] = (float(age[i]), float(sep[i]), float(obs[i, 3]),
                                      model_deg(age[i], obs[i, 3]))

    status = 0
    for cls in (LEO, GEO):
        labels = [lab for _, _, lab, _, c in SATELLITES if c is cls]
        status |= report(cls is LEO, labels, km_table, ang_table, km_points[id(cls)],
                         ang_points[id(cls)])
        if cls is GEO:
            geo_details(labels, by_label)
    return status


def fit_envelope(km_points, ang_points):
    """Cheapest (E0, A, B) envelope, by the model value at 14 days, with every point at most RULE
    of it.  E0 in 0.5..2 km and A in 0..4 km/day are searched on a grid; B is the smallest that
    covers the points.  Points are (age, km) and (age, deg, range)."""
    need = [(abs(age), km) for age, km in km_points]
    need += [(abs(age), math.tan(math.radians(deg)) * rng) for age, deg, rng in ang_points]
    best = None
    for e0 in (0.5, 1.0, 1.5, 2.0):
        for a in [x * 0.1 for x in range(0, 41)]:
            b = max([0.0] + [(e / RULE - e0 - a * age) / (age * age) for age, e in need if age > 0])
            if any(e > RULE * (e0 + a * age + b * age * age) + 1e-9 for age, e in need):
                continue  # a point at age 0 above E0 * RULE
            cost = e0 + a * 14 + b * 196
            if best is None or cost < best[0]:
                best = (cost, e0, a, b)
    return best


# Recommended deep-space envelope (issue #125): rounded up from the fit below.
# Must match ASTRO_SAT_DEEP_ERROR_* in src/c/astro/accuracy.h.
DEEP_MODEL = (2.0, 4.0, 0.4)
# GOES 18 manoeuvre: its along-track error grows 10 km/day beyond this age (see geo_details).
G18_MANOEUVRE_AGE_DAYS = 6.5


def worst_ratios(km_points, ang_points, model):
    km = max(((k / model_km(a, model), a) for a, k in km_points), default=(0, 0))
    ang = max(((math.tan(math.radians(d)) * r / model_km(a, model), a) for a, d, r in ang_points),
              default=(0, 0))
    return km, ang


def geo_details(labels, by_label):
    print("\nWorst measured/model ratio per satellite (km, then sky angle), each with the age in days")
    print(f"{'':28} {'LEO model':>22} {'DEEP_MODEL':>22}")
    subsets = [(label, by_label[label], None) for label in labels]
    g18 = by_label["G18"]
    subsets.append((f"G18, age <= {G18_MANOEUVRE_AGE_DAYS} d",
                    ([p for p in g18[0] if p[0] <= G18_MANOEUVRE_AGE_DAYS],
                     [p for p in g18[1] if p[0] <= G18_MANOEUVRE_AGE_DAYS]), None))
    subsets.append(("G18 > 6.5 d (after manoeuvre)",
                    ([p for p in g18[0] if p[0] > G18_MANOEUVRE_AGE_DAYS],
                     [p for p in g18[1] if p[0] > G18_MANOEUVRE_AGE_DAYS]), None))
    for name, (kms, angs), _ in subsets:
        row = []
        for model in (MODEL, DEEP_MODEL):
            km, ang = worst_ratios(kms, angs, model)
            row.append(f"{km[0]:6.3f}@{km[1]:5.2f} {ang[0]:6.3f}@{ang[1]:5.2f}")
        print(f"{name:28} {row[0]:>22} {row[1]:>22}")
    clean = ([p for p in g18[0] if p[0] <= G18_MANOEUVRE_AGE_DAYS] + by_label["G1"][0],
             [p for p in g18[1] if p[0] <= G18_MANOEUVRE_AGE_DAYS] + by_label["G1"][1])
    fit = fit_envelope(*clean)
    print(f"\nCheapest envelope without the GOES 18 manoeuvre (G1 all ages, G18 <= "
          f"{G18_MANOEUVRE_AGE_DAYS} d): E0 = {fit[1]}, A = {fit[2]:.1f}, B = {fit[3]:.4f}")
    print(f"\nDEEP_MODEL = {DEEP_MODEL} (E0 km, A km/day, B km/day^2); cutoff ages (days) at"
          " 36000 km range:")
    print(f"{'limit deg':>9} {'DEEP_MODEL':>11}")
    for limit in (0.01, 0.05, 0.1, 1.0):
        print(f"{limit:9.2f} {cutoff_age(limit, 36000, DEEP_MODEL):11.2f}")
    print(f"error at 14 days: {model_km(14, DEEP_MODEL):.0f} km ="
          f" {math.degrees(math.atan(model_km(14, DEEP_MODEL) / 36000)):.3f} deg at 36000 km")


def report(leo, labels, km_table, ang_table, km_points, ang_points):
    if leo:
        print("SGP4 backward-propagation error against JPL Horizons (today's elements, past times)")
        print("km error: max over a 200-min window; angle: max over passes above 0 deg within")
        print("+-1 day of the age, two sites (sky angle between predicted and Horizons az/el)\n")
    else:
        print("\n\nGeosynchronous satellites (issue #125): SDP4 backward-propagation error against")
        print("JPL Horizons. km error: max over a 24-h window (10-min steps); angle: max over")
        print("az/el samples every 30 min within +-12 h of the age at two sites (Kitt Peak,")
        print("Mauna Kea). G18 = GOES 18, G1 = GOES 1\n")
    print("(at: the age in days of the maximum; along/cross/radial are maxima of each part)\n")
    print(f"{'age d':>6} {'sat':>4} {'at':>6} {'total km':>9} {'along':>7} {'cross':>7}"
          f" {'radial':>7} {'model km':>9} | {'at':>6} {'max deg':>8} {'range km':>9}"
          f" {'model deg':>9}")
    for nominal in AGES_DAYS:
        for label in labels:
            k = km_table[(label, nominal)]
            a = ang_table.get((label, nominal), (float("nan"),) * 4)
            print(f"{nominal:6.2f} {label:>4} {k[0]:6.3f} {k[1]:9.3f} {k[2]:7.3f} {k[3]:7.3f}"
                  f" {k[4]:7.3f} {model_km(k[0]):9.3f} | {a[0]:6.3f} {a[1]:8.4f} {a[2]:9.1f}"
                  f" {a[3]:9.4f}")

    km_ratio, km_age = max((km / model_km(age), age) for age, km in km_points)
    ang_ratio, ang_age = max((math.tan(math.radians(deg)) * rng / model_km(age), age)
                             for age, deg, rng in ang_points)
    print(f"\nModel: e_km(age) = {E0_KM} + {A_KM_PER_DAY}*|age| + {B_KM_PER_DAY2}*age^2 km,"
          " error = atan(e_km / range)")
    print(f"vector points: {len(km_points)}, worst measured/model = {km_ratio:.3f}"
          f" (age {km_age:.3f} d)")
    print(f"observer points: {len(ang_points)}, worst tan(measured)*range/model = {ang_ratio:.3f}"
          f" (age {ang_age:.3f} d)")
    if leo:
        print("\nCutoff ages (days) where the model reaches a limit:")
        print(f"{'limit deg':>9} {'500 km':>8} {'1500 km':>8}")
        for limit in (1.0, 0.1, 0.05):
            print(f"{limit:9.2f} {cutoff_age(limit, 500):8.2f} {cutoff_age(limit, 1500):8.2f}")
        if km_ratio >= 1 or ang_ratio >= 1:
            print("FAIL: a measured point is above the model")
            return 1
        return 0
    worst = max(km_ratio, ang_ratio)
    print(f"\nThe 0.67 rule (every point at most {RULE} of the model): "
          + ("the LEO model covers the GEO satellites" if worst <= RULE
             else f"NOT met by the LEO model (worst ratio {worst:.3f})"))
    fit = fit_envelope(km_points, ang_points)
    new = (fit[1], fit[2], round(fit[3] + 0.00005, 4))
    print("\nCheapest envelope (E0 0.5..2 km, A 0..4 km/day, smallest B) under the 0.67 rule:"
          f" E0 = {new[0]}, A = {new[1]:.1f}, B = {new[2]}")
    r_km = max((km / model_km(age, new), age) for age, km in km_points)
    r_ang = max((math.tan(math.radians(deg)) * rng / model_km(age, new), age)
                for age, deg, rng in ang_points)
    print(f"  worst ratio with it: km {r_km[0]:.3f} (age {r_km[1]:.2f} d), angle {r_ang[0]:.3f}"
          f" (age {r_ang[1]:.2f} d)")
    print("  cutoff ages (days) at 36000 km range:")
    print(f"  {'limit deg':>9} {'envelope':>9} {'LEO model':>10}")
    for limit in (0.01, 0.05, 0.1, 1.0):
        print(f"  {limit:9.2f} {cutoff_age(limit, 36000, new):9.2f}"
              f" {cutoff_age(limit, 36000):10.2f}")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--fetch", action="store_true",
                        help="re-download CelesTrak elements and Horizons data first")
    parser.add_argument("--date", default=None,
                        help="data file date suffix for every satellite (default: each "
                             "satellite's committed set, or today with --fetch)")
    parser.add_argument("--only", nargs="+", default=None, metavar="LABEL",
                        help="with --fetch: only these satellites (ISS HST G18 G1)")
    args = parser.parse_args()
    global DATE_OVERRIDE
    if args.date:
        DATE_OVERRIDE = args.date
    elif args.fetch and not args.only:
        DATE_OVERRIDE = dt.date.today().isoformat()
    if args.fetch:
        fetch(args.only)
    return measure()


if __name__ == "__main__":
    sys.exit(main())
