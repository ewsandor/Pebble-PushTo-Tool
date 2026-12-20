[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.11 Satellites: SGP4 and SDP4 (issues #105, #125)

Satellite positions come from Vallado's SGP4 propagator [Vallado et al., AIAA 2006-6753]
(`astro/sgp4.[ch]`, WGS-72 constants, improved mode), near-Earth and, since #125, deep space
(SDP4), then reuse the fast path of §7.1 unchanged:

```
mean elements (numeric OMM fields) --astro_sgp4_init--> AstroSgp4State
minutes since epoch --astro_sgp4_propagate--> r, v in TEME (km, km/s)
r_TEME --astro_satellite_equatorial--> RA, Dec of date, distance (AU) --astro_horizontal--> az, el
```

* **Input.** `AstroSatElements` holds numbers only: epoch (JD, UTC), B* (1/earth radii),
  inclination, RAAN, eccentricity, argument of perigee, mean anomaly (rad) and Kozai mean motion
  (rad/min). The watch never parses TLE or OMM text: the phone converts CelesTrak OMM JSON to
  fixed-point ElementRecords (§8.3, §8.8) and `catalog_satellite_decode` turns a record back into
  these fields. Decoding changes positions by 1e-6° at most (ISS, 3 days, topocentric,
  `test_satellite_decode`), against a 0.001° requirement.
* **Display (#107).** `catalog_apparent` (and `catalog_satellite_position`, its satellite branch for
  callers that know the object) computes satellites in release builds wherever
  `astro_satellites_supported()`. One static `AstroSgp4State`, with the decoded elements and the
  age limit, is rebuilt only when the 40-byte element record read from blob 1 differs from the one
  it was built from (another satellite or newer elements). Element age (`jd_utc − epoch`) goes to
  `element_age_days` for the error estimate (§7.9). `catalog_satellite_state` tells why there is
  no position (no elements, too old) for the screen (§9.7).
* **Scope.** `astro_sgp4_init` returns false only for invalid elements (not finite, e outside
  [0, 1), mean motion not positive). Orbits with a period of 225 min or more (`2π / no_unkozai >=
  225`, Vallado's rule) use the deep-space model (§7.11.1). `astro_sgp4_propagate` returns 0 or
  Vallado's code: 1 mean eccentricity out of range, 2 mean motion < 0, 3 perturbed eccentricity
  out of range, 4 semi-latus rectum < 0, 6 decayed; and our own 7, a deep-space time more than
  10^5 min (69 days) from the epoch, where the resonance integral would take too many steps.
  `AstroSgp4State` is 608 B (31 doubles, two flags and the 352 B `AstroSgp4Deep`).
* **No libm.** Fractional powers are a Newton cube root (`prv_cbrt`)
  and integer products (`psisq^3.5 = psisq³·sqrt(psisq)`; `pow(xke/n, 2/3)` is stored once as
  `ao`), trig is `astro_sincos`, `sqrt` and `atan2` are `astro_sqrt` and `astro_atan2`, and angles
  wrap with `astro_wrap` (`astro_math.h`, issue #120).
* **TEME to RA/Dec of date.** `astro_satellite_equatorial` takes `RA = atan2(y, x)` and
  `Dec = atan2(z, hypot(x, y))` in TEME, and adds the equation of the equinoxes
  `Δψ·cos(ε)` (the same term as in `astro_local_sidereal`, so `H = GAST + λ − RA` is exactly the
  TEME-to-Earth-fixed rotation by GMST; both are 0 under `ASTRO_LOW_MEMORY`). There is no
  aberration and no precession: TEME is already the true equator of date, and the neglected
  aberration of a satellite (its velocity relative to the observer, about 7.7 km/s) is at most
  5 arcsec (0.0015°).
  The distance in AU feeds the Meeus ch. 40 parallax, which at LEO range (a satellite is a
  fraction of an earth radius from the observer) is large, 70° and more.
* **Parallax at LEO range.** Meeus eq. 40.3 as first written in `astro_horizontal` took
  `Dec' = atan2((sinδ − ρ sinφ' sinπ)·cosΔα, cosδ − ρ cosφ' sinπ cosH)`, which returns the
  antipodal declination when `cos Δα < 0` (Δα > 90°, which never happens for the Moon, π ≈ 1°). It
  now uses `atan2(sinδ − ρ sinφ' sinπ, hypot(parallax_y, parallax_x))`, which is identical when
  `cos Δα > 0`. Before the fix 1,214 of 20,000 random geometries at 6,700 to 7,500 km range were wrong by more
  than 0.01° (up to 168°); after it, `test_sgp4` agrees with a direct ECEF/ENU computation to 1e-12°.
* **Accuracy.** The implementation reproduces Vallado's reference vectors, all 33 cases
  (9 near-Earth, 24 deep space), to 8.4e-9 km and 5.0e-10 km/s (host test `test_sgp4`; the 69
  points of case 20413 more than 69 days from the epoch return error 7 instead, and case 33334,
  whose epoch row Vallado's driver prints despite error 3, returns 3) and agrees with the `sgp4`
  Python package, built from the same code, to 5.3e-8 km over 3,000 random near-Earth element
  sets and 6e-9 km over 20,000 random deep-space ones (geosynchronous, 12 h and 24 h resonance,
  Molniya-like and other orbits) out to 14 days (`test_sgp4_sweep.py`). The model error dominates and grows with the
  age of the elements. It was measured (issue #106, `tools/measure_satellite_age_error.py`, data
  in `test/astro/data/satellites/`): CelesTrak serves only current element sets, so the sets for
  the ISS (25544) and HST (20580), epochs 2026-12-11 and retrieved 2026-12-12, were propagated
  *backward* 0.25 to 14 days and compared with JPL Horizons, whose TLE-based trajectories join the
  published element sets near their own epochs (about 1 km). 4020 geocentric ICRF vectors
  (200-minute windows, more than two orbits, 1-minute steps) and 2770 airless az/el samples of
  passes above 0° at Greenwich and Kitt Peak (HST never rises at Greenwich). The error is almost
  all along-track (cross-track at most 2.8 km, radial 0.5 km at 14 days) and grows roughly as
  age²:

  | Age (d) | ISS km | HST km | Max sky angle (°) at range |
  |---:|---:|---:|---|
  | 0.25 | 0.23 | 0.09 | 0.026 at 488 km |
  | 1 | 0.24 | 0.14 | 0.032 at 577 km |
  | 2 | 0.44 | 0.24 | 0.073 at 716 km |
  | 3 | 1.17 | 0.61 | 0.126 at 443 km |
  | 4 | 1.23 | 1.99 | 0.155 at 605 km |
  | 5 | 1.56 | 3.98 | 0.546 at 419 km |
  | 7 | 9.48 | 12.2 | 1.61 at 451 km |
  | 10 | 21.2 | 27.8 | 2.99 at 421 km |
  | 14 | 15.3 | 35.9 | 3.14 at 625 km |

  (km: maximum over the window at that age; angle: maximum over passes within ±1 day, both
  satellites.) The bound `e_km = 1 + 1·|age| + 0.3·age²` keeps every vector at or below 0.67 of it
  and every topocentric sample below 0.66 of `atan(e_km / range)` (worst near 10 days). The 1 km
  constant stands for the SGP4 error at epoch, which a TLE-based reference cannot see. Implied
  ages: 1° ("no position", #107) at 3.7 days (500 km range) and 7.6 days (1500 km); 0.1° at 1.2
  days and 0.05° at 0.3 days at 1500 km, while at 500 km even fresh elements exceed 0.1° (0.11°).
  Limitations: backward propagation stands in for forward (drag-model error is similar both ways,
  but forward predictions also meet manoeuvres such as ISS reboosts, which no age model covers);
  the reference is itself TLE-based; two satellites, one element set each, one level of solar
  activity. Use fresh elements (hours to a day or two).
* **Build flag.** `ASTRO_SATELLITES` is defined for the platforms in `SATELLITE_PLATFORMS` in
  `wscript` (next to the `ASTRO_LOW_MEMORY` list): emery and gabbro only, because SGP4 does not
  fit the 64 KB platforms (§12.2). Removing a platform from the list compiles satellites out
  there: `sgp4.c` compiles to nothing. App code asks
  `astro_satellites_supported()` (`astro.h`), never the macro.
* **Measurement hook.** `pebble build -- --test-sgp4` defines `TEST_SGP4` (`src/c/test_sgp4.[ch]`).
  When satellites are supported, the app initializes a fixed ISS element set and, on each minute
  tick, propagates 100 times, logging ms per call and the alt/az for the current observer. Without
  the define, both hook calls compile to nothing.

### 7.11.1 Deep space: SDP4 (issue #125)

Geosynchronous, navigation (12 h) and Molniya-type orbits use the deep-space part of the same
reference code: `dscom` and `dsinit` at initialization, `dspace` and `dpper` at each propagation.

* **Why SDP4.** The cheaper alternative, two-body or secular-J2 propagation of the published
  elements for geostationary objects only, was measured first against JPL Horizons (GOES 18 and
  GOES 1, ages 0 to 7 days, from the same element sets and Horizons vectors as the element-age
  measurement below; a one-off comparison, not kept as a test): two-body is 24 to 28 km
  off already at the epoch and 43 to 55 km at 7 days (0.07 to 0.09 degrees at 37,000 km), secular
  J2 19 to 116 km, SDP4 0.4 to 15 km. Published elements are SDP4's own mean elements (lunar-solar
  periodics removed), so another model starts with a large error; SDP4 also covers 12 h and
  Molniya orbits with no extra code.
* **Model.** Lunar and solar secular rates (dedt, didt, dmdt, domdt, dnodt) and long-period
  periodics (`dpper`, improved mode, with Lyddane's modification below 0.2 rad of inclination,
  which is the geosynchronous case), and the geopotential resonance terms for the one-day band
  (`irez` 1: 0.8 to 1.2 rev/day) and the half-day band with e >= 0.5 (`irez` 2), integrated by
  Euler-Maclaurin steps of 720 min. Deep-space orbits always take the simple drag branch.
* **Constant state.** Vallado's code caches the resonance integral (atime, xli, xni) in the
  satellite record. Here `astro_sgp4_propagate` keeps its `const` state and restarts the integral
  at the epoch on every call: the steps are the same 720 min steps, so the result is the same
  (the vectors and the sweep above), and the cost is one step per 12 h of element age (28 at 14
  days, each 3 or 10 `astro_sincos`). Times more than 10^5 min from the epoch return error 7.
* **Representation of the node.** Vallado's C++ code wraps the node with `fmod`, which keeps the
  sign, and `dpper`'s Lyddane branch mixes the node into the argument of perigee with a factor that
  is not 1, so a node wrapped into [0, 2π) instead gives a slightly different perigee. The node is
  wrapped with `prv_fmod_2pi` (sign-preserving) for every orbit; the near-Earth vectors are
  unchanged.
* **Initialization.** `dpper` at initialization changes nothing in the improved mode (its
  reference values are 0), so it is not called. Greenwich sidereal time at the epoch is Vallado's
  `gstime` (IAU 1982) on the UTC epoch.
* **Stack.** Vallado's `dscom` returns about 90 values. Here `prv_deep_body` runs one pass of its
  sun/moon loop and writes that body's 12 periodic coefficients (`AstroSgp4Deep.per`) and its
  share of the secular rates straight into the state, so nothing large is returned on the stack;
  the 12 h resonance coefficients are a separate `noinline` helper. Frames: see §12.2.
* **Against Skyfield.** `skyfield_reference_geo_2026-12-19.csv` (`generate_satellite_reference.py`)
  has GOES 18 at Kitt Peak and QO-100 (Es'hail 2) at Greenwich every 30 minutes over 48 hours;
  `test_satellite_reference` agrees to 0.000004 degrees (tolerance 0.004).
* **Element age.** `tools/measure_satellite_age_error.py` measures GOES 18 (station-kept) and
  GOES 1 (drifting, inclination 4 degrees) against Horizons, 0.25 to 14 days. The error is almost
  all along-track: GOES 1 stays below 6.5 km at 14 days; GOES 18 grows from 0.5 km to 15 km at 7
  days and 90 km at 14 days, because it manoeuvred about 6.5 days before the element epoch (a
  change of mean motion: the along-track error then grows about 10 km a day). The LEO envelope of
  §7.11 does not cover that (1.17 of it at 13.5 days), so deep-space orbits get their own envelope,
  `e_km = 2 + 4·|age| + 0.4·age²` (every point at or below 0.63 of it). A forward prediction meets
  manoeuvres the same way, so the manoeuvre stays in the data. The envelope and the 14 day age cap
  are used by §7.9; the display and the footer of these orbits are in §7.11, §7.12 and §9.7.
