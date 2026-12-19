#!/usr/bin/env python3
"""Generate the Skyfield reference for the watch's satellite pipeline (issue #107).

For the ISS (25544) and Hubble (20580) element sets in test/astro/data/satellites, this writes
topocentric altitude/azimuth/range from Skyfield (EarthSatellite, SGP4 from the same OMM numbers,
geometric: no refraction) over several passes at two sites, to
test/astro/data/satellites/skyfield_reference_<date>.csv. test/astro/test_satellite_reference.c
runs the watch's astro_sgp4_init / astro_sgp4_propagate / astro_satellite_equatorial /
astro_horizontal on the same elements and times and compares. The generated file is committed, so
CI needs neither Skyfield nor this script.

Passes: the first PASSES_PER_SITE passes within the 36 hours after the element epoch whose peak
elevation is at least MIN_PEAK_DEG, sampled every STEP_S seconds from the geometric 0 degree rise
to the set, at Kitt Peak (31.9583 N, 111.5967 W, 2096 m) and Greenwich (51.4778 N, 0.0015 W,
46 m). Hubble (inclination 28.5 degrees) never rises at Greenwich, so it has rows for Kitt Peak
only.

It also writes test/astro/data/satellites/skyfield_reference_geo_<date>.csv: GOES 18 (51850) at
Kitt Peak and QO-100 (43700) at Greenwich, geosynchronous orbits that use SDP4 (issue #125),
sampled every 30 minutes over 48 hours from 2026-12-18 00:00 UTC, in the same format.

It also writes test/astro/data/satellites/skyfield_passes_<date>.csv, the AOS/LOS reference for the
pass search (src/c/astro/passes.c, test/astro/test_passes.c): Skyfield's EarthSatellite.find_events at
altitude 0 degrees (geometric, no refraction) over PASS_HOURS hours from each element epoch, at the two
sites above and at Sydney (33.87 S, 151.21 E, 20 m). Rows are 'norad,site,event,t_s,peak_deg,peak_t_s'
with event aos, los or never. A 'never' row is written where no pass is found and the orbit cannot reach the
site's latitude (inclination plus the horizon angle at the apogee: Hubble at Greenwich). The peak is
the highest elevation of the pass the event belongs to and peak_t_s its time (Skyfield's culmination
event), both blank for a pass whose culmination lies outside the window. t_s and peak_t_s are UTC seconds
after base_jd_utc, to the millisecond.

Usage (a virtualenv with the pinned packages of tools/requirements-satellites.txt):
  python3 -m venv /tmp/sat-venv && /tmp/sat-venv/bin/pip install -r tools/requirements-satellites.txt
  /tmp/sat-venv/bin/python tools/generate_satellite_reference.py

File format: '#' lines (comments and one 'elements' line per satellite with the OMM numbers in
degrees and rev/day, full precision, and the 'base_jd_utc' of the time column), then
'norad,site,t_s,alt_deg,az_deg,range_km' rows, t_s being whole UTC seconds after base_jd_utc.
The reference uses UT1 = UTC (Skyfield's timescale with a constant TT - UT1 of TT - UTC), because the
watch neglects DUT1 and the error estimator budgets it as a separate time term (docs/DESIGN.md
section 7.9); with Skyfield's real DUT1 (0.09 s) a near-zenith pass differs by up to 0.004 degrees.
"""
import argparse
import datetime as dt
import json
import math
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
DATA = ROOT / "test" / "astro" / "data" / "satellites"
RETRIEVED = "2026-12-12"  # suffix of the committed OMM files

# Geosynchronous reference (issue #125, SDP4): element sets retrieved on GEO_RETRIEVED, sampled
# every GEO_STEP_S seconds over GEO_HOURS hours from GEO_BASE (UTC) at a site that sees each.
GEO_RETRIEVED = "2026-12-19"
GEO_SATELLITES = [(51850, "GOES18", "kittpeak"), (43700, "QO100", "greenwich")]
GEO_BASE = (2026, 12, 18)  # 00:00 UTC, base_jd_utc 2461392.5
GEO_HOURS = 48.0
GEO_STEP_S = 1800

SATELLITES = [(25544, "ISS"), (20580, "HST")]
SITES = [
    # (key, latitude N, longitude E, height m)
    ("kittpeak", 31.9583, -111.5967, 2096.0),
    ("greenwich", 51.4778, -0.0015, 46.0),
]
# Pass reference only: the sites above and a mid-latitude one in the southern hemisphere.
PASS_SITES = SITES + [("sydney", -33.8688, 151.2093, 20.0)]
PASS_HOURS = 48.0
PASSES_PER_SITE = 4
MIN_PEAK_DEG = 10.0
SEARCH_HOURS = 36.0
STEP_S = 30


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--output", type=pathlib.Path,
                        default=DATA / f"skyfield_reference_{RETRIEVED}.csv")
    parser.add_argument("--passes-output", type=pathlib.Path,
                        default=DATA / f"skyfield_passes_{RETRIEVED}.csv")
    parser.add_argument("--geo-output", type=pathlib.Path,
                        default=DATA / f"skyfield_reference_geo_{GEO_RETRIEVED}.csv")
    args = parser.parse_args()
    try:
        from sgp4 import omm as sgp4_omm
        from sgp4.api import Satrec
        import skyfield
        import sgp4
        from skyfield.api import EarthSatellite, load, wgs84
    except ImportError as error:
        sys.exit(f"missing dependency ({error}); pip install -r tools/requirements-satellites.txt")

    import numpy as np
    ts = load.timescale(builtin=True)
    # UT1 = UTC. The watch has no UT1 - UTC (DUT1, at most 0.9 s) and the error estimator budgets
    # it separately (ASTRO_DUT1_ERROR_S in accuracy.h), so the reference leaves it out: Skyfield's
    # own DUT1 (about 0.09 s in December 2026) would move a near-zenith pass by up to 0.004 degrees.
    tt_minus_utc = float(ts.leap_offsets[-1]) + 32.184
    ts.delta_t_function = lambda tt: np.full_like(np.asarray(tt, dtype=float), tt_minus_utc)
    # 2026-12-11 00:00 UTC; every time in the file is whole seconds after it.
    base_jd = 2461385.5
    lines = [
        "# Skyfield reference for the satellite pipeline of the watch (issue #107).",
        f"# Generated by tools/generate_satellite_reference.py with skyfield {skyfield.__version__}, "
        f"sgp4 {sgp4.__version__}.",
        "# Topocentric geometric (no refraction) altitude/azimuth (degrees) and range (km) of an",
        "# EarthSatellite built from the OMM files celestrak_omm_<norad>_" + RETRIEVED + ".json.",
        f"# base_jd_utc {base_jd}",
    ]
    rows = []
    pass_lines = [
        "# Skyfield AOS/LOS reference for the pass search of the watch (issue #107, part 2).",
        f"# Generated by tools/generate_satellite_reference.py with skyfield {skyfield.__version__}, "
        f"sgp4 {sgp4.__version__}.",
        "# EarthSatellite.find_events at altitude 0 degrees (geometric, no refraction), UT1 = UTC.",
        f"# base_jd_utc {base_jd}",
    ]
    pass_rows = []
    for norad, label in SATELLITES:
        omm = json.loads((DATA / f"celestrak_omm_{norad}_{RETRIEVED}.json").read_text())[0]
        satrec = Satrec()
        sgp4_omm.initialize(satrec, omm)
        sat = EarthSatellite.from_satrec(satrec, ts)
        epoch = sat.epoch
        # Epoch as UTC seconds after the base time, exactly as in the OMM text (microseconds).
        stamp = dt.datetime.fromisoformat(omm["EPOCH"]).replace(tzinfo=dt.timezone.utc)
        delta = stamp - dt.datetime(2026, 12, 11, tzinfo=dt.timezone.utc)
        epoch_s = delta.days * 86400 + delta.seconds + delta.microseconds / 1e6
        lines.append(
            f"# elements {norad} {label} epoch_s={epoch_s:.6f} inclination={omm['INCLINATION']!r} "
            f"raan={omm['RA_OF_ASC_NODE']!r} eccentricity={omm['ECCENTRICITY']!r} "
            f"arg_perigee={omm['ARG_OF_PERICENTER']!r} mean_anomaly={omm['MEAN_ANOMALY']!r} "
            f"mean_motion={omm['MEAN_MOTION']!r} bstar={omm['BSTAR']!r}")
        pass_lines.append(lines[-1])
        pass_lines.append(f"# window {norad} start_s={epoch_s:.6f} end_s={epoch_s + PASS_HOURS * 3600.0:.6f}")
        base_unix = (base_jd - 2440587.5) * 86400.0
        mean_motion_rad_s = float(omm["MEAN_MOTION"]) * 2.0 * math.pi / 86400.0
        apogee_km = (398600.8 / mean_motion_rad_s ** 2) ** (1.0 / 3.0) * (1.0 + float(omm["ECCENTRICITY"]))
        inc = float(omm["INCLINATION"])
        reach_deg = (180.0 - inc if inc > 90.0 else inc) + math.degrees(math.acos(6378.135 / apogee_km))
        t0 = ts.tt_jd(epoch.tt)
        t1 = ts.tt_jd(epoch.tt + SEARCH_HOURS / 24.0)
        for key, lat, lon, height in SITES:
            topos = wgs84.latlon(lat, lon, elevation_m=height)
            times, events = sat.find_events(topos, t0, t1, altitude_degrees=0.0)
            passes = []
            for i in range(len(events) - 2):
                if list(events[i:i + 3]) == [0, 1, 2]:
                    peak = (sat - topos).at(times[i + 1]).altaz()[0].degrees
                    if peak >= MIN_PEAK_DEG:
                        passes.append((times[i], times[i + 2], peak))
            for rise, set_, peak in passes[:PASSES_PER_SITE]:
                first = math.ceil((rise.utc_datetime().timestamp() - (base_jd - 2440587.5) * 86400.0))
                last = math.floor((set_.utc_datetime().timestamp() - (base_jd - 2440587.5) * 86400.0))
                seconds = list(range(first, last + 1, STEP_S))
                t = ts.utc(2026, 12, 11, 0, 0, seconds)
                alt, az, dist = (sat - topos).at(t).altaz()
                for s, a, z, d in zip(seconds, alt.degrees, az.degrees, dist.km):
                    rows.append(f"{norad},{key},{s},{a:.6f},{z:.6f},{d:.3f}")
        # AOS/LOS over PASS_HOURS from the element epoch at the pass sites.
        t1 = ts.tt_jd(epoch.tt + PASS_HOURS / 24.0)
        for key, lat, lon, height in PASS_SITES:
            topos = wgs84.latlon(lat, lon, elevation_m=height)
            times, events = sat.find_events(topos, t0, t1, altitude_degrees=0.0)
            if len(events) == 0:
                # No event at all: either the satellite cannot reach this latitude or it is a
                # quiet 48 hours; only the first is written as 'never'.
                if abs(lat) > reach_deg:
                    pass_rows.append(f"{norad},{key},never,0,,")
                continue
            # Group the events into passes (rise, culminate, set; the first and last may be partial).
            groups, current = [], []
            for t, e in zip(times, events):
                current.append((t, e))
                if e == 2:
                    groups.append(current)
                    current = []
            if current:
                groups.append(current)
            for group in groups:
                peaks = [(sat - topos).at(t).altaz()[0].degrees for t, e in group if e == 1]
                peak_times = [t.utc_datetime().timestamp() - base_unix for t, e in group if e == 1]
                peak = f"{peaks[0]:.3f},{peak_times[0]:.3f}" if peaks else ","
                for t, e in group:
                    if e in (0, 2):
                        unix = t.utc_datetime().timestamp()
                        seconds = unix - base_unix
                        pass_rows.append(f"{norad},{key},{'aos' if e == 0 else 'los'},{seconds:.3f},{peak}")
    args.output.write_text("\n".join(lines + ["norad,site,t_s,alt_deg,az_deg,range_km"] + rows) + "\n")
    print(f"{args.output.relative_to(ROOT)}: {len(rows)} rows")
    args.passes_output.write_text(
        "\n".join(pass_lines + ["norad,site,event,t_s,peak_deg,peak_t_s"] + pass_rows) + "\n")
    print(f"{args.passes_output.relative_to(ROOT)}: {len(pass_rows)} rows")
    write_geo(args.geo_output, ts, skyfield, sgp4, sgp4_omm, Satrec, EarthSatellite, wgs84)


def write_geo(path, ts, skyfield, sgp4, sgp4_omm, Satrec, EarthSatellite, wgs84):
    """Geosynchronous satellites (SDP4): the same columns, a sample every GEO_STEP_S seconds over
    GEO_HOURS hours from GEO_BASE at the one site of each (a GEO satellite has no passes)."""
    base = dt.datetime(*GEO_BASE, tzinfo=dt.timezone.utc)
    base_jd = 2440587.5 + base.timestamp() / 86400.0
    sites = {key: (lat, lon, height) for key, lat, lon, height in SITES}
    lines = [
        "# Skyfield reference for the satellite pipeline of the watch, geosynchronous orbits (SDP4,",
        "# issue #125). Generated by tools/generate_satellite_reference.py with skyfield "
        f"{skyfield.__version__}, sgp4 {sgp4.__version__}.",
        "# Topocentric geometric (no refraction) altitude/azimuth (degrees) and range (km) of an",
        "# EarthSatellite built from the OMM files celestrak_omm_<norad>_" + GEO_RETRIEVED + ".json.",
        f"# base_jd_utc {base_jd}",
    ]
    rows = []
    for norad, label, key in GEO_SATELLITES:
        omm = json.loads((DATA / f"celestrak_omm_{norad}_{GEO_RETRIEVED}.json").read_text())[0]
        satrec = Satrec()
        sgp4_omm.initialize(satrec, omm)
        sat = EarthSatellite.from_satrec(satrec, ts)
        stamp = dt.datetime.fromisoformat(omm["EPOCH"]).replace(tzinfo=dt.timezone.utc)
        delta = stamp - base
        epoch_s = delta.days * 86400 + delta.seconds + delta.microseconds / 1e6
        lines.append(
            f"# elements {norad} {label} epoch_s={epoch_s:.6f} inclination={omm['INCLINATION']!r} "
            f"raan={omm['RA_OF_ASC_NODE']!r} eccentricity={omm['ECCENTRICITY']!r} "
            f"arg_perigee={omm['ARG_OF_PERICENTER']!r} mean_anomaly={omm['MEAN_ANOMALY']!r} "
            f"mean_motion={omm['MEAN_MOTION']!r} bstar={omm['BSTAR']!r}")
        lat, lon, height = sites[key]
        topos = wgs84.latlon(lat, lon, elevation_m=height)
        seconds = list(range(0, int(GEO_HOURS * 3600) + 1, GEO_STEP_S))
        t = ts.utc(*GEO_BASE, 0, 0, seconds)
        alt, az, dist = (sat - topos).at(t).altaz()
        for s, a, z, d in zip(seconds, alt.degrees, az.degrees, dist.km):
            rows.append(f"{norad},{key},{s},{a:.6f},{z:.6f},{d:.3f}")
    path.write_text("\n".join(lines + ["norad,site,t_s,alt_deg,az_deg,range_km"] + rows) + "\n")
    print(f"{path.relative_to(ROOT)}: {len(rows)} rows")


if __name__ == "__main__":
    main()
