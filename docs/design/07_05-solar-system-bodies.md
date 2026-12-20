[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.5 Solar-system bodies

| Body | Method | Reference | Expected accuracy |
|---|---|---|---|
| **Sun** | Earth's heliocentric L, B, R from VSOP87D, inverted, then FK5 correction, nutation and aberration (−20.4898″/R) | [Meeus Ch. 25 "higher accuracy", Ch. 32] | ~1″; truncation and storage add at most 0.002° (bound), measured 0.00003° |
| **Mercury … Neptune** | VSOP87D heliocentric L, B, R for the planet and for Earth → geocentric rectangular, with **light-time iteration**, FK5 correction, nutation and aberration | [Meeus Ch. 32, 33]; Bretagnon & Francou (1988) | ≤ 5″; truncation and storage add at most 0.002° (bound), measured ≤ 0.00012° |
| **Moon** | Meeus Ch. 47: the first 54 of 60 longitude/radius terms and 54 of 60 latitude terms, plus A1–A3 additive terms and the E eccentricity factor; the coefficient tables are stored in `ephemeris.bin` and streamed in batches of at most four | [Meeus Ch. 47]; coefficient transcription from Sonia Keys' MIT-licensed `meeus` implementation | ~10″ in longitude, ~4″ in latitude; truncation adds less than 0.002° in apparent position |
| **Pluto** | Periodic series (21 of the 43 rows, float32 coefficients), heliocentric J2000 → geocentric with light-time, then precession to the date; coefficients are stored in `ephemeris.bin` and streamed in batches of at most three | [Meeus Ch. 37]; coefficient transcription from Sonia Keys' MIT-licensed `meeus` implementation | ~1″; the dropped rows add at most 0.0018° (bound), measured 0.00035°. **Valid 1885–2099 only**; outside that range calculation returns unavailable. |
| **Vesta, Juno, Ceres, Pallas** | Two-body Kepler orbit from **JPL Horizons osculating elements** (a, e, i, Ω, ω, M as float32; the epoch follows from the table start and spacing), taken from a compile-time table with one element set **every 90 days for ~10 years** (2026–2036; the spacing is a build parameter). The set with the nearest epoch is used. Kepler's equation is solved by Newton iteration [Meeus Ch. 30], then J2000 ecliptic → equatorial, light-time, precession and nutation. | [Meeus Ch. 30, 33] | With at most 45 days from the epoch: 0.1″–0.6″ at the Horizons test dates; the element age adds up to 0.0012° (§7.9). After the table ends, accuracy decays (see below). |

`ASTRO_LOW_MEMORY` also omits nutation and annual aberration for solar-system apparent places;
mean obliquity remains in use. In the host comparison grid the maximum observed differences were
0.009872° for the Sun, 0.004859° for the Moon, 0.009757° for planets, 0.009480° for Pluto and
0.010179° for minor planets. Across the sky grid and all listed bodies the maximum was 0.010370°,
below the low-memory build's 0.1° display step. These are sampled maxima, not a bound for every
date or position. The sampled rise/set events changed by at most 42.19 seconds.

**Minor-planet element table.** Osculating elements describe the two-body orbit at one instant;
planetary perturbations (mainly Jupiter) make the real orbit drift from it, reaching about 0.1°
within months. `tools/fetch_ephemeris.py` takes element sets from JPL Horizons at a fixed spacing, and
`build_ephemeris.py` stores them in `ephemeris.bin` as six float32 values (a, e, i, Ω, ω, M; four
bodies × 46 epochs × 24 bytes = 4,416 bytes in the current build). The epoch is not stored: it is
the first epoch plus the index times the spacing. The fetch script accepts `--epoch-step-days`
(default **90**) and `--end-year` (default 2036). The spacing and epoch count are stored in the
resource header, so the watch does not need code changes when the table is rebuilt. 90 days keeps
the element-age error at half the spacing (45 days) at 0.0012°, so the static error stays below
`res/3` at 0.01° and no error label appears (§7.9); 120 days would save about 0.9 KB more and show
the label. float32 storage moves a position by at most 0.0003° (the builder checks every record at
its epoch and up to 45 days away, at the closest possible distance from Earth). The table stays in
resource flash. When a minor planet is selected, only the nearest 24-byte record is read with
`resource_load_byte_range`. Outside the table's epochs, the nearest endpoint is used and the
calculation is flagged/logged; the phone settings About page reports the nominal 2026–2036
coverage.

**Topocentric parallax** [Meeus Ch. 40] is applied in the fast path. It uses the observer's
ρ sin φ′ and ρ cos φ′ (from latitude and elevation, Ch. 11) and the body's distance Δ. It matters
mainly for the **Moon (up to ~1°)**. For the Sun and planets it is below 9″, but it is applied for
consistency.

**VSOP87 truncation and storage (issue #116).** `tools/build_ephemeris.py` reads the official
VSOP87D files (VizieR VI/81) and keeps only the terms that can change a displayed value, against
the 0.002° share of §7.9. For a planet the share is split into 0.001° for its own series and
0.001° for Earth's, and each half includes the float32 storage error (0.0001° of it):

* Errors are heliocentric L, B and R differences. L and B become a position error through an
  upper bound on the heliocentric distance r, the three axes are combined as a root-sum-square,
  and every error is divided by the body's smallest distance from Earth: Mercury 0.55, Venus
  0.26, Mars 0.37, Jupiter 3.9, Saturn 8.0, Uranus 17.3, Neptune 28.8 AU. Earth's series is
  judged at 0.26 AU (Venus, its closest user), which also covers the Sun at 0.98 AU.
* Terms are ranked by `|A|·τmax^n` (`|τ| ≤ 0.1` Julian millennia covers 1900–2100), over every
  axis and power of a body, and dropped smallest first. The smallest are dropped while their
  guaranteed bound (the sum of `|A|·τmax^n` per axis) stays within 0.0001°.
* The rest are dropped by a **sampled criterion**: the sum of the dropped terms is evaluated on a
  uniform grid over 1900–2100 with six points per period of the fastest term still in play
  (grid step 1.2 days for Mercury and Earth, 7–8 days for Venus and Mars, 15 days for Jupiter,
  Saturn and Uranus, 38 days for Neptune), and a term is dropped only while
  **2 × the sampled maximum** + the tail bound + the float32 share stays within the 0.001° half.
  The factor 2 covers peaks between grid points and dates that are not sampled.
* The builder then stores as doubles ("wide") the terms whose float32 rounding of A, B and
  C·τmax would move the position most, until the bound on the remaining float32 terms fits
  0.0001°.
* It prints, per planet, the counts, the sampled maximum, the criterion and, for information, the
  guaranteed bound of everything dropped. `--full-vsop` keeps every term as doubles (and every
  Pluto row) for the host reference resource.

This departs from the Moon's method (a guaranteed bound, below). The Moon drops a 6-row suffix of
a 60-row table, where the bound is cheap. A planet drops thousands of small terms whose phases
never line up, so the bound is 3–11 times the real error (table below) and would keep about
twice the terms. The sampled criterion is verified rather than assumed: the host regression
below checks every day of 1900–2100 against the full series.

| Body | Terms (before) | Wide | Sampled maximum (builder) | Criterion | Guaranteed bound | Daily maximum, 1900–2100 |
|---|---:|---:|---:|---:|---:|---:|
| Mercury | 137 (237) | 8 | 0.000399° | 0.000982° | 0.001280° | 0.000278° |
| Venus | 99 (149) | 3 | 0.000389° | 0.000930° | 0.001766° | 0.000402° |
| Earth | 156 (176) | 2 | 0.000393° | 0.000965° | 0.002195° | 0.000388° |
| Mars | 462 (436) | 5 | 0.000392° | 0.000969° | 0.003429° | 0.000391° |
| Jupiter | 217 (506) | 0 | 0.000387° | 0.000944° | 0.003197° | 0.000404° |
| Saturn | 329 (875) | 0 | 0.000393° | 0.000911° | 0.003818° | 0.000355° |
| Uranus | 273 (951) | 0 | 0.000400° | 0.000933° | 0.003423° | 0.000386° |
| Neptune | 94 (394) | 0 | 0.000369° | 0.000841° | 0.001771° | 0.000364° |
| **Total** | **1,767 (3,724)** | **18** | | | | |

All errors are at the body's closest distance (Earth at 0.26 AU). The daily maximum is the whole
stored series, float32 included, against the full series; it is at most 0.00002° above the
builder's sampled maximum (which leaves out float32) and well inside half the 0.001° share. The previous builder kept terms by a sampled 1″
heliocentric error with one amplitude cutoff per planet. A guaranteed-bound selection (tried
first for this issue) kept 3,669 terms and a 51,524-byte resource, and it was about 1.4 times
slower than before for Mars and the Sun on the emery emulator. Of the 67,956 bytes saved on VSOP
terms, about two thirds come from dropped terms and one third from the 12-byte float32 terms:
the wide terms are the L0 constant, the L1 mean motion and the large fast Mercury
terms (wide terms only for Mercury, Venus, Earth and Mars). Terms are **streamed** from the
resource into a 96-byte stack buffer (four wide or eight float32 terms per read), so RAM use does
not depend on series length. The format is in §8.3.

**Pluto rows.** Meeus table 37.A keeps the guaranteed bound: each row adds `A sin + B cos` to
longitude, latitude and radius, so `hypot(A, B)` bounds it exactly. With r ≤ 49.5 AU and a
distance of at least 28.6 AU over 1885–2099, 22 of the 43 rows can be dropped within the share
(bound 0.0018°, plus 0.00001° for Earth). The 21 kept rows are stored as float32 (28 bytes).
With only 43 rows the sampled criterion with its factor 2 would keep one row more (22), so it is
not used here.

The host regression `test/astro/test_vsop_truncation.c` compares the shipped resource with the
`--full-vsop` reference: daily heliocentric samples over 1900–2100 for every planet (the Sun is
Earth inverted), daily apparent and topocentric samples over 2026–2036 at Greenwich and in Chile
for the Sun, the planets and Pluto, and the next rise or set every 30 days at both sites. It
asserts 0.001° per heliocentric series and 0.002° per body. Max/RMS absolute differences
(apparent and topocentric agree to the printed digits):

| Body | Apparent and topocentric maximum | RMS | Rise/set maximum |
|---|---:|---:|---:|
| Sun | 0.000072° | 0.000027° | 0.02 s |
| Mercury | 0.000170° | 0.000047° | 0.04 s |
| Venus | 0.000262° | 0.000068° | 0.07 s |
| Mars | 0.000188° | 0.000047° | 0.05 s |
| Jupiter | 0.000203° | 0.000107° | 0.07 s |
| Saturn | 0.000324° | 0.000163° | 0.09 s |
| Uranus | 0.000147° | 0.000087° | 0.06 s |
| Neptune | 0.000181° | 0.000143° | 0.07 s |
| Pluto | 0.000355° | 0.000182° | 0.13 s |

**Moon-series truncation.** The same generator retains the first 54 rows of each Meeus Ch. 47
Moon table on every platform; the resource header carries the resulting counts, which
the runtime already uses for its streaming loops. The six-row suffix is omitted from both tables.
Across 1900–2100, the omitted absolute coefficient sums are bounded by 0.001578° in longitude
and 0.000805° in latitude after allowing for the largest E factor in that interval. Their
root-sum-square bound is 0.001772°, below the 0.002° all-platform decision threshold. The omitted
radius coefficient absolute sum is at most 9.923 km. Including the largest topocentric parallax
amplification at lunar perigee gives a conservative apparent-position bound below 0.00184°. We
retain all terms on no platform-specific path: the measured apparent-position error is well below
the 0.01° display step, and this avoids introducing a second build variant or shared macro.

The host regression compares the generated truncated resource with a full-series reference:
daily ecliptic samples cover 1900–2100; daily apparent and topocentric samples cover 2026–2036
at Greenwich and in Chile; next Moon rise/set events are compared every 30 days at both sites.
The date ranges correspond to the precision interval used for the VSOP series and the minor-body
element table, respectively. Max/RMS absolute differences were:

| Output | Maximum | RMS |
|---|---:|---:|
| Ecliptic longitude | 0.001566° | 0.000498° |
| Ecliptic latitude | 0.000724° | 0.000235° |
| Geocentric distance | 9.920 km | 6.235 km |
| Apparent position | 0.001488° | 0.000544° |
| Topocentric pointing | 0.001498° | 0.000544° |
| Topocentric altitude | 0.001412° | 0.000365° |
| Topocentric azimuth, below 89° altitude | 0.007650° | 0.000603° |
| Phase angle | 0.001490° | 0.000483° |
| Illumination fraction | 0.0000128 | 0.0000030 |
| Lunar magnitude | 0.000145 mag | 0.000044 mag |
| Moon rise/set time | 0.49 s | 0.14 s |

Azimuth is not compared near the zenith, where it is undefined/ill-conditioned. Rise/set sampling
uses two non-polar sites; grazing events near a polar boundary have no finite universal timing
bound. The sampled Moon phase and illumination changes are below watch display precision.
