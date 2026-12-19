# SGP4 element-age error data (issues #106 and #125)

Input for `tools/measure_satellite_age_error.py`, which reruns offline from these files and
prints the error table and the check of the model in `src/c/astro/accuracy.h`
(`astro_satellite_element_error_deg`). The ISS and Hubble data (#106) were retrieved 2026-12-12 (UTC),
the geosynchronous satellites GOES 18 and GOES 1 (#125) on 2026-12-19; the date is in each file name.

## Method

CelesTrak serves only the current element set, so today's set is propagated BACKWARD
(SGP4, Python `sgp4` package; the watch's `sgp4.c` agrees with it to 3e-6 km) to times 0.25 to
14 days before its epoch and compared with JPL Horizons (for GOES, the SDP4 deep-space branch of the
same package). Horizons' TLE-based trajectories are
concatenations of the published element sets, each used near its own epoch (about 1 km), so
they stand in for the truth. TEME to GCRS and topocentric az/el: Skyfield.

## Files

| File | Source and query |
|---|---|
| `celestrak_omm_25544_2026-12-12.json` | CelesTrak GP data, ISS (ZARYA), exact response of `http://celestrak.org/NORAD/elements/gp.php?CATNR=25544&FORMAT=JSON` (epoch 2026-12-11 12:25:25 UTC) |
| `celestrak_omm_20580_2026-12-12.json` | CelesTrak GP data, HST, exact response of `http://celestrak.org/NORAD/elements/gp.php?CATNR=20580&FORMAT=JSON` (epoch 2026-12-11 13:35:11 UTC) |
| `celestrak_omm_51850_2026-12-19.json` | CelesTrak GP data, GOES 18 (station-kept at about 137 W), `http://celestrak.org/NORAD/elements/gp.php?CATNR=51850&FORMAT=JSON` (epoch 2026-12-18 16:42:01 UTC) |
| `celestrak_omm_8366_2026-12-19.json` | CelesTrak GP data, GOES 1 / SMS-C (drifting about 117 W, inclination 4.1 degrees), `...CATNR=8366...` (epoch 2026-12-18 11:40:08 UTC) |
| `horizons_vectors_25544_2026-12-12.csv` | Horizons `COMMAND='-125544'`, geocentric position vectors |
| `horizons_vectors_20580_2026-12-12.csv` | Horizons `COMMAND='-48'`, geocentric position vectors |
| `horizons_observer_<norad>_greenwich_2026-12-12.csv` | Horizons observer az/el and range, site Greenwich (`SITE_COORD='-0.0015,51.4778,0.046'`, the app default) |
| `horizons_observer_<norad>_kittpeak_2026-12-12.csv` | Same, site Kitt Peak (`SITE_COORD='-111.5967,31.9583,2.096'`) |
| `horizons_vectors_{51850,8366}_2026-12-19.csv` | Horizons `COMMAND='-151850'` (GOES 18) and `'-108366'` (GOES 1), geocentric position vectors |
| `horizons_observer_{51850,8366}_{kittpeak,maunakea}_2026-12-19.csv` | Same targets, observer az/el and range at Kitt Peak and Mauna Kea (`SITE_COORD='-155.4681,19.8207,4.205'`) |

Every Horizons file starts with `# Query:` lines that hold the exact API URLs
(`https://ssd.jpl.nasa.gov/api/horizons.api`, `format=text`). Only the rows the script uses are
kept, with the values rounded to 0.1 m and 1e-6 degrees.

- Vectors: `EPHEM_TYPE='VECTORS'`, `CENTER='500@399'`, `REF_SYSTEM='ICRF'`, `REF_PLANE='FRAME'`,
  `VEC_TABLE='1'`, `TIME_TYPE='UT'`, `OUT_UNITS='KM-S'`, `STEP_SIZE='1m'`; one 200-minute window
  (more than two orbits) centred at each age 0.25, 0.5, 1, 2, 3, 4, 5, 7, 10 and 14 days before
  the element epoch. Columns: JD (UTC), x, y, z (km, ICRF).
- Observer: `EPHEM_TYPE='OBSERVER'`, `CENTER='coord@399'`, `COORD_TYPE='GEODETIC'`,
  `QUANTITIES='4,20'`, `APPARENT='AIRLESS'` (no refraction), `ANG_FORMAT='DEG'`,
  `RANGE_UNITS='KM'`, `ELEV_CUT='0'`, `EXTRA_PREC='YES'`, `STEP_SIZE='1m'`, from 15 days before
  the epoch to the epoch, so every age has the passes within +-1 day. Columns: JD (UTC),
  azimuth, elevation (degrees), range (km). HST (inclination 28.5 degrees) never rises at
  Greenwich, so that file has no rows.
- Geosynchronous (#125), same parameters except: vectors `STEP_SIZE='10m'` over a 24-hour window
  (one full orbit; the period is 1 day) centred at each age; observer `STEP_SIZE='30m'` from 15
  days before the epoch to the epoch (721 rows each; the satellites never set, so `ELEV_CUT='0'`
  removes nothing). The script compares each age with the samples within +-12 hours. Both
  GOES are above the horizon at both sites for the whole span (Kitt Peak 32.0 N, 111.6 W; Mauna
  Kea 19.8 N, 155.5 W).

## Limitations

- Backward propagation stands in for forward propagation. The drag model error is similar in both
  directions, but forward predictions also meet unmodelled future events (manoeuvres such as ISS
  reboosts, solar activity) that no age model covers.
- The reference is itself TLE-based (about 1 km), so the measured error at small ages is the
  difference between element sets, not the absolute SGP4 error (about 1 km at epoch); the model's
  1 km constant term stands for it.
- Four satellites, one element set each, one season and solar-activity level: ISS about 420 km
  and HST about 530 km altitude; GOES 18 and GOES 1 at 35,790 km.
- The geosynchronous references are TLE-based too (Horizons' GOES trajectories are concatenated
  element sets). GOES 18 manoeuvred about 6.5 days before the element epoch (2026-12-12):
  beyond that age the along-track error of today's elements grows by about 10 km/day (radial
  offset +1 km, cross-track unchanged), so the 10 and 14 day GOES 18 rows measure a manoeuvre,
  not drag or perturbation modelling. A manoeuvre after the epoch causes the same error in a
  forward prediction, which is why they stay in the data. GOES 1 (drifting, no manoeuvre in the
  span) grows far more slowly (6.5 km at 14 days). Only two geosynchronous satellites, one
  station-kept and one drifting; no geostationary-transfer or high-eccentricity orbits.

## Sources

- Element sets: CelesTrak (T.S. Kelso), https://celestrak.org, GP data in OMM JSON.
- Reference trajectories: NASA/JPL Horizons on-line ephemeris system, Solar System Dynamics Group,
  https://ssd.jpl.nasa.gov/horizons/ (API: https://ssd-api.jpl.nasa.gov/doc/horizons.html).

## skyfield_reference_2026-12-12.csv

Topocentric elevation and azimuth of the ISS and Hubble at two sites, from Skyfield with UT1 = UTC
(the watch neglects DUT1). Generated by `tools/generate_satellite_reference.py` and checked by
`test_satellite_reference`.
