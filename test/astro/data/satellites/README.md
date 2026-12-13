# SGP4 element-age error data (issue #106)

Input for `tools/measure_satellite_age_error.py`, which reruns offline from these files and
prints the error table and the check of the model in `src/c/astro/accuracy.h`
(`astro_satellite_element_error_deg`). Retrieved 2026-12-12 (UTC); the date is in each file name.

## Method

CelesTrak serves only the current element set, so today's set is propagated BACKWARD
(SGP4, Python `sgp4` package; the watch's `sgp4.c` agrees with it to 3e-6 km) to times 0.25 to
14 days before its epoch and compared with JPL Horizons. Horizons' TLE-based trajectories are
concatenations of the published element sets, each used near its own epoch (about 1 km), so
they stand in for the truth. TEME to GCRS and topocentric az/el: Skyfield.

## Files

| File | Source and query |
|---|---|
| `celestrak_omm_25544_2026-12-12.json` | CelesTrak GP data, ISS (ZARYA), exact response of `http://celestrak.org/NORAD/elements/gp.php?CATNR=25544&FORMAT=JSON` (epoch 2026-12-11 12:25:25 UTC) |
| `celestrak_omm_20580_2026-12-12.json` | CelesTrak GP data, HST, exact response of `http://celestrak.org/NORAD/elements/gp.php?CATNR=20580&FORMAT=JSON` (epoch 2026-12-11 13:35:11 UTC) |
| `horizons_vectors_25544_2026-12-12.csv` | Horizons `COMMAND='-125544'`, geocentric position vectors |
| `horizons_vectors_20580_2026-12-12.csv` | Horizons `COMMAND='-48'`, geocentric position vectors |
| `horizons_observer_<norad>_greenwich_2026-12-12.csv` | Horizons observer az/el and range, site Greenwich (`SITE_COORD='-0.0015,51.4778,0.046'`, the app default) |
| `horizons_observer_<norad>_kittpeak_2026-12-12.csv` | Same, site Kitt Peak (`SITE_COORD='-111.5967,31.9583,2.096'`) |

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

## Limitations

- Backward propagation stands in for forward propagation. The drag model error is similar in both
  directions, but forward predictions also meet unmodelled future events (manoeuvres such as ISS
  reboosts, solar activity) that no age model covers.
- The reference is itself TLE-based (about 1 km), so the measured error at small ages is the
  difference between element sets, not the absolute SGP4 error (about 1 km at epoch); the model's
  1 km constant term stands for it.
- Two satellites (ISS about 420 km, HST about 530 km altitude), one element set each, one
  season and solar-activity level.

## Sources

- Element sets: CelesTrak (T.S. Kelso), https://celestrak.org, GP data in OMM JSON.
- Reference trajectories: NASA/JPL Horizons on-line ephemeris system, Solar System Dynamics Group,
  https://ssd.jpl.nasa.gov/horizons/ (API: https://ssd-api.jpl.nasa.gov/doc/horizons.html).
