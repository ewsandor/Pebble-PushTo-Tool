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

It then checks the error model in src/c/astro/accuracy.h,
    e_km(age) = E0 + A*|age| + B*age^2,   error_deg = atan(e_km / range_km),
against every measured point: each km error is below e_km(age) and each angular error is below
atan(e_km(age) / range) at the measured range. It prints the cutoff ages for 1, 0.1 and 0.05
degrees at 500 km and 1500 km range.

Usage
-----
  python3 tools/measure_satellite_age_error.py          # offline, from the committed data
  python3 tools/measure_satellite_age_error.py --fetch  # re-download into the data directory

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
RETRIEVED = "2026-12-12"  # date of the committed data (file name suffix); --date overrides

# Model constants; must match ASTRO_SAT_ERROR_* in src/c/astro/accuracy.h.
E0_KM = 1.0
A_KM_PER_DAY = 1.0
B_KM_PER_DAY2 = 0.3

SATELLITES = [
    # (NORAD id, Horizons command, label)
    (25544, "-125544", "ISS"),
    (20580, "-48", "HST"),
]
SITES = [
    # (key, Horizons SITE_COORD east-lon,lat,alt-km, label)
    ("greenwich", "-0.0015,51.4778,0.046", "Greenwich 51.5N"),
    ("kittpeak", "-111.5967,31.9583,2.096", "Kitt Peak 32.0N"),
]
AGES_DAYS = [0.25, 0.5, 1, 2, 3, 4, 5, 7, 10, 14]
VECTOR_WINDOW_MIN = 200  # > 2 orbits of a 92-96 minute LEO
OBSERVER_SPAN_DAYS = 15  # epoch - 15 d .. epoch covers +-1 d around 14 d
PASS_WINDOW_DAYS = 1.0

CELESTRAK_URL = "http://celestrak.org/NORAD/elements/gp.php?CATNR={}&FORMAT=JSON"
HORIZONS_URL = "https://ssd.jpl.nasa.gov/api/horizons.api"


def omm_path(norad):
    return DATA / f"celestrak_omm_{norad}_{RETRIEVED}.json"


def vector_path(norad):
    return DATA / f"horizons_vectors_{norad}_{RETRIEVED}.csv"


def observer_path(norad, site):
    return DATA / f"horizons_observer_{norad}_{site}_{RETRIEVED}.csv"


def model_km(age_days):
    age = abs(age_days)
    return E0_KM + A_KM_PER_DAY * age + B_KM_PER_DAY2 * age * age


def model_deg(age_days, range_km):
    return math.degrees(math.atan(model_km(age_days) / range_km))


def cutoff_age(limit_deg, range_km):
    """Age in days at which the model reaches limit_deg at range_km."""
    e = range_km * math.tan(math.radians(limit_deg)) - E0_KM
    if e <= 0:
        return 0.0
    return (-A_KM_PER_DAY + math.sqrt(A_KM_PER_DAY ** 2 + 4 * B_KM_PER_DAY2 * e)) / (2 * B_KM_PER_DAY2)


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


def write_csv(path, header, urls, rows):
    with open(path, "w") as out:
        out.write(f"# Source: NASA/JPL Horizons API, retrieved {RETRIEVED}\n")
        for url in urls:
            out.write(f"# Query: {url}\n")
        out.write(header + "\n")
        for row in rows:
            out.write(",".join(row) + "\n")


def fetch():
    DATA.mkdir(parents=True, exist_ok=True)
    for norad, command, label in SATELLITES:
        with urllib.request.urlopen(CELESTRAK_URL.format(norad), timeout=120) as response:
            raw = response.read()
        omm_path(norad).write_bytes(raw)
        omm = json.loads(raw)[0]
        epoch = epoch_jd(omm)
        print(f"{label}: epoch {omm['EPOCH']} (JD {epoch:.6f})")

        rows, urls = [], []
        for age in AGES_DAYS:
            mid = floor_minute_jd(epoch - age)
            start, stop = mid - VECTOR_WINDOW_MIN / 2880.0, mid + VECTOR_WINDOW_MIN / 2880.0
            url, part = horizons({
                "COMMAND": command, "EPHEM_TYPE": "VECTORS", "CENTER": "500@399",
                "REF_SYSTEM": "ICRF", "REF_PLANE": "FRAME", "VEC_TABLE": "1",
                "CSV_FORMAT": "YES", "TIME_TYPE": "UT", "OUT_UNITS": "KM-S",
                "START_TIME": jd_text(start), "STOP_TIME": jd_text(stop), "STEP_SIZE": "1m",
            })
            urls.append(url)
            rows += [[f"{float(r[0]):.9f}"] + [f"{float(x):.4f}" for x in r[2:5]] for r in part]
        write_csv(vector_path(norad), "jd_utc,x_km,y_km,z_km", urls, rows)

        stop = floor_minute_jd(epoch)
        start = stop - OBSERVER_SPAN_DAYS
        for site, coord, _ in SITES:
            url, part = horizons({
                "COMMAND": command, "EPHEM_TYPE": "OBSERVER", "CENTER": "coord@399",
                "COORD_TYPE": "GEODETIC", "SITE_COORD": coord, "QUANTITIES": "4,20",
                "ANG_FORMAT": "DEG", "APPARENT": "AIRLESS", "CAL_FORMAT": "JD",
                "RANGE_UNITS": "KM", "ELEV_CUT": "0", "EXTRA_PREC": "YES", "CSV_FORMAT": "YES",
                "START_TIME": jd_text(start), "STOP_TIME": jd_text(stop), "STEP_SIZE": "1m",
            })
            rows = [[f"{float(r[0]):.9f}", f"{float(r[3]):.6f}", f"{float(r[4]):.6f}",
                     f"{float(r[5]):.3f}"] for r in part]
            write_csv(observer_path(norad, site), "jd_utc,az_deg,el_deg,range_km", [url], rows)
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
        from sgp4.api import Satrec, WGS72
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
    km_points = []     # (age, km)
    ang_points = []    # (age, deg, range)
    for norad, _, label in SATELLITES:
        omm = json.loads(omm_path(norad).read_text())[0]
        satrec = Satrec()
        sgp4_omm.initialize(satrec, omm)
        sat = EarthSatellite.from_satrec(satrec, ts)
        epoch = epoch_jd(omm)

        vec = np.array(read_csv(vector_path(norad)))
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
        km_points += list(zip(age, total))
        for nominal in AGES_DAYS:
            sel = np.abs(age - nominal) <= VECTOR_WINDOW_MIN / 2880.0 + 1e-6
            i = np.flatnonzero(sel)[np.argmax(total[sel])]
            km_table[(label, nominal)] = (float(age[i]),) + tuple(
                float(p[sel].max()) for p in [total] + parts)

        for site, coord, _ in SITES:
            lon, lat, alt = (float(x) for x in coord.split(","))
            topos = wgs84.latlon(lat, lon, elevation_m=alt * 1000.0)
            obs = np.array(read_csv(observer_path(norad, site)))
            if not len(obs):
                continue
            alt_p, az_p, dist_p = (sat - topos).at(times(obs[:, 0])).altaz()
            el1, az1 = np.radians(obs[:, 2]), np.radians(obs[:, 1])
            el2, az2 = alt_p.radians, az_p.radians
            cos_sep = (np.sin(el1) * np.sin(el2) +
                       np.cos(el1) * np.cos(el2) * np.cos(az1 - az2))
            sep = np.degrees(np.arccos(np.clip(cos_sep, -1, 1)))
            age = epoch - obs[:, 0]
            ang_points += list(zip(age, sep, obs[:, 3]))
            for nominal in AGES_DAYS:
                sel = np.abs(age - nominal) <= PASS_WINDOW_DAYS
                if not sel.any():
                    continue
                i = np.flatnonzero(sel)[np.argmax(sep[sel])]
                key = (label, nominal)
                best = ang_table.get(key)
                if best is None or sep[i] > best[0]:
                    ang_table[key] = (float(age[i]), float(sep[i]), float(obs[i, 3]),
                                      model_deg(age[i], obs[i, 3]))

    print("SGP4 backward-propagation error against JPL Horizons (today's elements, past times)")
    print("km error: max over a 200-min window; angle: max over passes above 0 deg within")
    print("+-1 day of the age, two sites (sky angle between predicted and Horizons az/el)\n")
    print("(at: the age in days of the maximum; along/cross/radial are maxima of each part)\n")
    print(f"{'age d':>6} {'sat':>4} {'at':>6} {'total km':>9} {'along':>7} {'cross':>7}"
          f" {'radial':>7} {'model km':>9} | {'at':>6} {'max deg':>8} {'range km':>9}"
          f" {'model deg':>9}")
    for nominal in AGES_DAYS:
        for _, _, label in SATELLITES:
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
    print("\nCutoff ages (days) where the model reaches a limit:")
    print(f"{'limit deg':>9} {'500 km':>8} {'1500 km':>8}")
    for limit in (1.0, 0.1, 0.05):
        print(f"{limit:9.2f} {cutoff_age(limit, 500):8.2f} {cutoff_age(limit, 1500):8.2f}")
    if km_ratio >= 1 or ang_ratio >= 1:
        print("FAIL: a measured point is above the model")
        return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--fetch", action="store_true",
                        help="re-download CelesTrak elements and Horizons data first")
    parser.add_argument("--date", default=None,
                        help="data file date suffix (default: the committed set, or today with "
                             "--fetch)")
    args = parser.parse_args()
    global RETRIEVED
    if args.date:
        RETRIEVED = args.date
    elif args.fetch:
        RETRIEVED = dt.date.today().isoformat()
    if args.fetch:
        fetch()
    return measure()


if __name__ == "__main__":
    sys.exit(main())
