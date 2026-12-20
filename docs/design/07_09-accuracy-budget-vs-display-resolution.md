[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.9 Accuracy budget vs. display resolution (AST-5, #103)

`src/c/astro/accuracy.c` turns the error sources below into an estimated error per axis. The app
uses it to choose the refresh interval (§6.2) and to show the error next to the caption (§9.5). The terms are added
linearly, so the result is an **upper-bound budget** for the displayed Az and El, not a statistical
confidence interval: independent errors rarely all reach their bound together. It excludes mount,
setting-circle and leveling errors, which often dominate in practice.

Per axis, in degrees of sky angle:

```
sky   = algorithm(path) + k·age² (minor planets) + atan(e_km(age) / range) (satellites) + location
El    = sky + 1.9 s · rate_el + refraction
Az    = sky / max(cos El, cos 89°) + 1.9 s · rate_az
satellites: the time term is 0.5 s · rate (watch clock) and sky gains 0.9 s · 0.0042 °/s (DUT1)
```

| Term | Value | Notes |
|---|---|---|
| Algorithm, per path | Constants below | 1.5 × the largest error measured against JPL Horizons (full build) |
| Minor-planet element age | `k·age²`, k = 6.1·10⁻⁷ °/day² | Age is `\|t − element epoch\|` in days, from the 90-day table (§7.5). Fitted on the shipped table against JPL Horizons element sets 5–45 days from each epoch (worst case 4.84·10⁻⁷, Ceres, with ×1.25 margin); the error grows as age², so a body at the middle of a 90-day span adds up to 0.0012° |
| Satellite element age | `atan(e_km / range)`, `e_km = 1 + 1·\|age\| + 0.3·age²` km | Age in days from the element epoch (either sign); range from the observer in km, at least 100 km (100 km if unknown). Envelope of SGP4 against JPL Horizons for the ISS and HST, 0.25–14 days (§7.11); every measured point is at most 0.67 of it. `astro_satellite_element_error_deg()`. It reaches 1° at 3.7 days for a satellite 500 km away and 7.6 days at 1500 km |
| Location | `acc/R_earth + acc/distance` (rad) | `acc` is the fix accuracy in metres (the phone sends 0 for a manual location, which counts as 30 m; clamped to 100 km): tilt of the local vertical plus topocentric parallax. The parallax term is zero for fixed objects |
| Refraction (El only) | 10% of the Saemundsson value + 0.003° | Only with the refraction correction on |
| Time (per axis) | 1.9 s × the axis rate | Watch clock 1 s plus neglected DUT1 0.9 s |
| Satellite element age, deep space (#125) | `atan(e_km / range)`, `e_km = 2 + 4·\|age\| + 0.4·age²` km | For orbits with a period of 225 minutes or more (SDP4, `AstroErrorInput.deep_space`, `astro_satellite_deep_element_error_deg()`). Envelope of SDP4 against JPL Horizons for GOES 18 and GOES 1, 0.25–14 days (§7.11.1): every measured point is at most 0.63 of it, the GOES 18 manoeuvre at about 6.5 days of element age included. `ASTRO_SAT_DEEP_ERROR_*` must match `DEEP_MODEL` in `tools/measure_satellite_age_error.py` |
| Time, satellites (#107) | 0.5 s × the axis rate, plus 0.9 s × 0.0042 °/s = 0.0038° in `sky` | A satellite's own motion is not slowed by DUT1: the 0.9 s of DUT1 (UT1 − UTC, neglected) turns only the Earth-fixed frame, at the Earth's rotation rate (360° / 86164.1 s = 0.004178 °/s, rounded up to 0.0042). As a `sky` term it goes into El as it is (conservative: the true effect is that rate times cos(latitude) times the azimuth factor) and into Az divided by the floored cos(El). The watch clock term, `ASTRO_SAT_CLOCK_ERROR_S` = 0.5 s, is a starting value: the Pebble SDK does not document how accurately the watch clock follows the phone's. It multiplies the satellite's rate, measured as the change over the next second (§6.2), up to about 1°/s |
| Azimuth scaling | ÷ cos(El), floored at cos 89° | Keeps the zenith finite |

Algorithm constants (degrees):

| Path | Full build | Low-memory build |
|---|---:|---:|
| Fixed objects | 0.00084 | 0.01225 |
| Sun | 0.00084 | 0.0117 |
| Planets | 0.00101 | 0.01175 |
| Moon | 0.00243 | 0.00778 |
| Pluto | 0.0007 | 0.01113 |
| Minor planets | 0.001 | 0.0122 |
| Satellites | 0.003 | 0.003 |

Satellites: the neglected aberration of the satellite's motion (at most 0.0015°, §7.11) plus the
neglected polar motion (about 10 m of observer position, 0.0014° at 400 km). TEME is the true
equator of date and the equation of the equinoxes cancels in the hour angle, so the low-memory
build adds nothing (satellites are compiled only for emery and gabbro). The element-age term is
usually far larger: at 500 km even fresh elements give 0.11°.

**Satellite age limit (#107).** The estimate above grows with element age, so a satellite
would flicker in and out of `---.-°` with the range during one pass if the limit were applied to
the live estimate. The limit uses the perigee height instead, so it depends on the elements only:
`astro_satellite_age_limit_days(perigee_km)` is the positive root of
`1 + age + 0.3·age² = tan(1°) · perigee_km` (km), where the element error seen from the perigee
height reaches 1° (`ASTRO_SAT_AGE_LIMIT_DEG`): 3.2 days for the ISS (perigee 415 km) and 3.8 days
for HST (520 km). The perigee height is `a(1 − e) − 6378.135 km` with `a = (μ / n²)^(1/3)` from
the Kozai mean motion and the WGS-72 constants of `sgp4.c` (`astro_satellite_perigee_km`, at least
100 km = `ASTRO_SAT_MIN_RANGE_KM`). When `|age|` exceeds the limit (either side of the epoch)
`catalog_apparent` returns no position and the screen shows `---.-°` with "Elements need refresh"
(§9.7). Below the limit the digits keep the user's precision setting and the error label shows the
estimate (it can be larger than the display step, up to about 1° at the perigee and more at long range:
best effort).

**Deep-space age limit (#125).** For a period of 225 minutes or more the limit is the root of the
deep envelope, `2 + 4·age + 0.4·age² = tan(1°) · perigee_km`, and at most 14 days
(`ASTRO_SAT_DEEP_AGE_CAP_DAYS`, the longest age measured; beyond it the envelope is an
extrapolation): `astro_satellite_deep_age_limit_days()`. A geosynchronous perigee (about 35,700 km)
gives a root of 35 days, so the cap applies; the root is below the cap only for a perigee under
about 7,800 km. At a range of 36,000 km the envelope is 0.003° at the epoch, 0.010° at 1 day,
0.079° at 7 days and 0.22° at 14 days, so a geosynchronous satellite's error label appears with
older elements and the cap leaves it at most 0.22° plus the other terms.

**Pipeline check (#107).** `test_satellite_reference` runs the watch's `astro_sgp4_init`,
`astro_sgp4_propagate`, `astro_satellite_equatorial` and `astro_horizontal` against Skyfield
(`EarthSatellite`, the same OMM numbers, geometric altitude and azimuth, UT1 = UTC because the
watch has no DUT1 and the estimator budgets it separately) for the ISS and HST at Kitt Peak and
Greenwich: 257 samples over 4 passes per site (HST never rises at Greenwich), from
`tools/generate_satellite_reference.py` (reference data committed in
`test/astro/data/satellites/skyfield_reference_2026-12-12.csv`, so CI does not need Skyfield).
The tolerance is the algorithm constant above (0.003°, azimuth scaled by 1 / max(cos El,
cos 89°) like the estimator does) plus 0.001° for implementation differences; both are the same
Vallado code and the observed maximum is 0.0002° (with Skyfield's real DUT1, 0.09 s, a near-zenith
pass would differ by 0.004°).

Since the truncated, compact ephemeris (issue #116) the measured maxima behind the full-build
constants are Sun 0.000559°, planets 0.000672°, Pluto 0.000461° (Horizons RA/Dec in
`test_horizons`, up from 0.0002°) and minor planets 0.000666° (before: 0.000552°, 0.000604°,
0.0002° and 0.000676°). The low-versus-full maxima of `test_accuracy.py` did not change.

The low-memory build (flint, basalt, chalk, diorite) omits nutation and aberration. Its constant is
1.1 × the sampled low-versus-full maximum (`test_accuracy.py`) plus the full-build constant, so it
bounds the error against the truth. The Horizons and ERFA tests assert the constants in both builds.

**Display resolution is the accuracy threshold.** The finest display resolution, 0.01°, is the
accuracy target for the algorithms and the data, not a scientific reference: a term or digit of
precision that cannot change a displayed value is dropped (issue #116). Dropped terms add up, so a
cut is budgeted as a total against this section, not per term. Truncation plus compact storage of
the ephemeris may move each solar-system body's topocentric position by at most **0.002°**
(planets and the Sun by a sampled criterion with a 2× margin, verified daily over 1900–2100;
Pluto and minor planets by a guaranteed bound, §7.5; the Moon's 54-row tables by 0.00184°).
That share would use 40% of the half digit at 0.01°. If it were all added to the static
error, at 0.01° a planet would refresh about every 1 s instead of every 2–3 s, and at 0.1° about
4% more often, with no error label and no change to the digits. The constants above are measured
rather than the share, and they grew by at most 0.0004° (Pluto), so the refresh intervals of
§6.2 are unchanged in practice (host check: planet path at 45°, 30 m location, rates
0.001–0.004°/s give the same intervals before and after).

Reference figures: the measured set is **max Az 0.00199°, max El 0.00140° across 66 cases**
(JPL Horizons test vectors, `test_horizons`); it is not a guarantee for every date or site, or for
real atmospheric conditions. The sources behind the constants are a star apparent place under 2″,
truncated VSOP87 planets under 5″ (truncation and storage under 0.002°), the Moon (Ch. 47) about
10″ with parallax corrected, and minor planets 1″–10″ within the table's range (§7.5).

**Math library (issue #120): at most 1·10⁻⁹°, measured 3·10⁻¹¹°.** `astro_math.c` replaced every
`libm` call (§12.2). `astro_sqrt` is correctly rounded (bit-identical to IEEE `sqrt`), `astro_floor`
and `astro_lround` are exact, and `astro_atan2` is fdlibm's (within 1 ulp; newlib's `atan2` on the
watch was the same code); emery and gabbro now also use the `astro_exp`/`astro_log` that the 64 KB
watches already used (about 1·10⁻¹⁵ relative). A one-off A/B dump of the base commit (host `libm`)
against the new sources, in both builds, over 1950–2100 (14,857 dates 3.7 days apart; Sun, Moon,
seven planets, Pluto, four minor planets and eleven fixed directions; eight observers including
latitudes 78°, −77.85°, 89.9° and −89.99°, elevations up to 11,999 m and temperatures −30 to
19 °C) measured: RA·cos Dec and Dec 7.6·10⁻¹³°, Az 2.8·10⁻¹¹° (largest near the zenith and the
poles), El 1.1·10⁻¹¹° with refraction, magnitude 1.8·10⁻¹³, rise/set 0 s over 192,496 events, and
SGP4 (Vallado's vectors) 3.6·10⁻¹² km in position and 3.6·10⁻¹⁵ km/s in velocity, 2·10⁻¹³° in a
satellite's Az/El. No formatted value changed: Az and El at 0.1° and 0.01°, the banner's whole
degrees, magnitudes at 0.1 and rise/set times to the minute. The term is negligible against the
0.002° ephemeris share and the constants above.

**Solar System cache (issue #120): no error.** The cache keeps every value as computed (§7.1).
Repacking only its flags (40 B entries) saved 48 B of heap and was not kept, for simpler code. A
float cache (RA, Dec, distance and magnitude as float32, 28 B entries) was measured and rejected:
float rounding is at most 1.37·10⁻⁵° in RA (ulp 2⁻²¹ rad for RA ≥ 4 rad), 3.4·10⁻⁶° in Dec,
6·10⁻⁸ relative in distance (6·10⁻⁸° of lunar parallax) and 9.5·10⁻⁷ in magnitude, but azimuth
divides the sky error by cos El. Against double entries over 1950–2100 (14,857 dates, the 14
Solar System entries, 12 observers, refraction on and off; 5·10⁶ samples per build) it moved Az by
up to 0.0088° (0.0032° below El 89°) and El by 1.4·10⁻⁵° in the full build (0.033° and 0.64° in the
low-memory build, where a perturbation crossed the refraction cut-off), and changed 1,776 azimuths
and 1,034 elevations at 0.01°, 208 and 97 at 0.1°, 24 banner degrees and 4 refresh intervals (full
build; the low-memory build is similar). A 32-bit fixed-point RA/Dec (float distance and magnitude)
stays below 7.5·10⁻⁵° in Az and 9.2·10⁻⁸° in El but still changed 19 (full) and 20 (low-memory)
values at 0.01° and one banner degree, so it was rejected too: any lossy entry
changes a displayed digit with a probability of about 2Δ/resolution per value. Rates, error
estimates and rise/set do not amplify the cache: rise/set samples call the ephemeris directly, and
the error estimate reads only the distance and the exact element age.

The displayed digits always have the resolution the user chose (§9.6); the budget does not change
them. It decides how often the position is recomputed (§6.2) and when the error is shown next to
AZ or EL (§9.5): `total = static + rate·T/2` above half the last digit means that the last digit
can be off by more than one unit. The label is an upper-bound budget, not a confidence interval,
and the last digit may change within it.
