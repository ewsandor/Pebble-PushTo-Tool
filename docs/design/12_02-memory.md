[Design index](../DESIGN.md) · [§12 Performance, Memory and Power Budgets](12_00-performance-memory-and-power-budgets.md)

# 12.2 Memory (flint, the tightest required platform: 64 KB code + heap)

The 64 KB platforms (flint, basalt, chalk, diorite) hold code, static data and heap in 64 KB of app
RAM, so flint's free heap at load is the binding constraint. emery and gabbro have 128 KB. All
figures are Pebble SDK 4.44 builds and are build- and firmware-specific; measure after any growth.

**Method and gates.**

Release builds compile out log calls and their diagnostic timing arguments (4,536-4,544 B on every
platform) and use `-flto -fno-fat-lto-objects` (1,536-1,552 B saved: 1,536 B on flint, basalt,
diorite and emery, 1,552 B on chalk and gabbro). The SDK linker uses `-Wl,--gc-sections`. The debug
build of every 64 KB platform also uses LTO (`wscript`, `LOW_MEMORY_PLATFORMS`) because the
non-LTO debug build does not fit; emery and gabbro debug stay non-LTO. GCC 14.2.1 `-fstack-usage`
reports are byte-for-byte identical between non-LTO and LTO release builds on all platforms, so
stack figures hold for both.

`tools/check_heap.py` (CI, after the release build) fails when flint's free heap at load, computed
from the ELF and cross-checked with the SDK's memory report, drops below the startup allocation
(1,120 B) plus a 2,048 B margin, **3,168 B**. It warns within 1 KB above the gate. The gate applies
to the release build only; debug builds have none and only need to link.

**Current footprint.**

Release, LTO. Flint: `.text` 55,151 B, `.data` 400 B, `.bss` 3,476 B.

| Platform | RAM | Release free heap at load | Debug free heap at load |
|---|---:|---:|---:|
| flint | 64 KB | 6,493 B | 2,402 B |
| basalt, diorite | 64 KB | 6,601 B | 2,510 B |
| chalk | 64 KB | 6,918 B | 2,827 B |
| emery | 128 KB | 30,645 B | 20,542 B |
| gabbro | 128 KB | 30,554 B | 20,550 B |

All six debug builds link. The release figures include every feature in the standing-cost table
below; the margin over the 3,168 B gate on flint is 3,325 B.

Keep flint debug at 2,000 B free or more: startup allocates about 1,120 B and the loaded icons
come from the rest (two type icons, up to about 230 B each at 18 px), and a failed icon load leaves
the screen without the icon.

**Resources.**

| Resource | Size |
|---|---|
| `catalogs.bin` | 18,781 B |
| `ephemeris.bin` (VSOP87D + Moon/Pluto coefficients + 4 × 46 minor-body records, version 3) | 28,700 B |
| Object type icons (25 per size, up to about 300 B each; 18 px on the 64 KB platforms, 25 px on emery and gabbro, 50 px on emery) | 10,932 B for all three sizes |
| `app_resources.pbpack` (all registered app resources, including icons) | 55,689 B (64 KB platforms), 60,385 B (emery), 56,578 B (gabbro) |
| Pebble resource limit | 256 KB |

The ephemeris is the same on every platform. What the watch receives on install (Pebble SDK 4.44,
release):

| Platform | `app_resources.pbpack` | `pebble-app.bin` | Install total |
|---|---:|---:|---:|
| basalt | 55,689 B | 55,816 B | 111,505 B |
| chalk | 55,689 B | 55,484 B | 111,173 B |
| diorite | 55,689 B | 55,816 B | 111,505 B |
| emery | 60,385 B | 95,764 B | 156,149 B |
| flint | 55,689 B | 55,920 B | 111,609 B |
| gabbro | 56,578 B | 95,816 B | 152,394 B |

The truncated, compact ephemeris is described in §8.3. Keeping the Moon and Pluto tables in
`ephemeris.bin` instead of compiled C arrays frees about 2.9 KB of heap at load on flint. The
float32 decoding (`f32()`, `vsop_batch()`, `__aeabi_f2d`) costs 208 B of `.text` on every platform.

**Platform gating.**

Features whose standing cost does not fit the 64 KB platforms are compiled out there, so those
builds carry only the small shared structure:

- **Satellites (emery and gabbro only)** (`SATELLITE_PLATFORMS`). The SGP4 and SDP4 propagators,
  element storage, pass search and the satellite UI cost about 32 KB on emery (table below), against
  about 7.7 KB free on flint before them. A flint build with SGP4 alone does not link: the `APP`
  region overflows by 1,936 B (basalt and diorite 1,828 B, chalk 1,452 B). The code is soft-float
  (7.7 KB for `astro_sgp4_init` 4,336 B, `astro_sgp4_propagate` 2,276 B, `prv_secular` 840 B and
  `prv_cbrt` 292 B). Alternative: run `astro_sgp4_init` on the phone, saving about 4.6 KB; rejected
  because flint would still be about 2.7 KB free at load, below the heap gate, before any element
  storage, pass search or UI, and one algorithm would be split between C and JavaScript with a
  shared state layout to keep in step. On flint only the l10n label (14 B) and the blob-0-only
  freshness handling remain (48 B of `.text`).
- **Phone catalogs (emery and gabbro only)** (`PHONE_CATALOG_PLATFORMS`, §8.8). Built for flint, the
  cache (about 2.2 KB with 280 B of state), the protocol handler (about 0.9 KB), `catalog.c`
  (0.7 KB) and the loading and timer logic (about 0.8 KB) cost 4,724 B of free heap, which leaves
  132 B under the heap gate and does not link in debug (`APP` overflows by 2,056 B). On emery and
  gabbro they cost 4,880 B and 4,888 B. The 64 KB platforms keep only the shared `catalog.c`
  structure and the write-only-on-change fixes in `selection.c` and the filter notice (204 B).
- **Satellite-only state** (such as the 32 B of footer alternatives in `ScreenState`) is compiled
  out of the 64 KB platforms, which also carry no libm symbol.

**Standing costs of features.**

Cost in release RAM footprint (`.text` + `.data` + `.bss`; the free heap falls by the same amount).
Emery and gabbro cost figures differ by under 60 B unless two values are given.

| Feature | Flint | Emery / gabbro | Notes |
|---|---:|---:|---|
| Object types on the banner | 364 B | 348 B (emery) | 16 type label strings, their pointers and a larger `Catalog`; the catalog pack is 156 B smaller because type labels are not stored as names |
| Display precision from an estimated error | 2,164 B | 2,092-2,220 B | `accuracy.c` (error estimate, refresh rule, label decision), per-axis error state and label text |
| Object type icons (§9.12) | 432 B | 640 / 656 B | two image slots, loading, label and banner layout; the icon images are heap on top, only while shown |
| Catalog IDs and flags | about 290 B | about 290 B | selection memory keyed by catalog ID, pack format 1 migration (about 180 B), `BYPASS_FILTERS` checks (56 B), `TEST_CATALOG_FLAGS` hook (36 B) |
| Hidden catalogs | 1,000 B | 1,000 B | hidden-ID list (`visibility.c`), directory accessor, Select skipping |
| Favorites | about 3.4 KB | about 3.4 KB | `favorites.c`, the per-object provider in `catalog.c`, long-press, empty state and message handling, settings key; 264 B of entries and a 64 B change buffer in `.bss`, plus the scratch `Catalog`; stored lists are compared by checksum, so no function holds a stored-list buffer on the stack |
| Phone catalogs | not built | 4,880 / 4,888 B | see Platform gating |
| Satellite positions (SGP4 near-earth) | not built | 11,286 / 11,294 B `.text` | `.data` +20 B, `.bss` +368 B |
| Pass search | 68 B | 6,122 / 6,178 B | mostly `passes.c`, the pass formatter and the coordinator |
| Pass peak, maximum elevation footer, peak alert | 24 B | 1,190 / 1,214 B | flint: the "max" string and an l10n entry |
| SDP4 deep-space propagator | not built | 12,888 B | Vallado's deep-space code in soft-float; `AstroSgp4State` is 608 B static (`.bss` +360 B) |
| Deep space in the app | not built | 321 / 377 B | phone records, catalog states, error envelope, geosynchronous footer |
| Satellite elements | 48 B | 320 / 312 B | `.data` + `.bss` is 5,016 B (emery), 5,056 B (gabbro), 4,728 B (flint) |

SGP4 time per `astro_sgp4_propagate` call (100 calls per minute tick, ISS elements, 1 ms
resolution; emulator timing is indicative only): flint 60-100 µs, emery 70-120 µs. A selected
satellite redraws every second (its position changes with the 1 s minimum refresh), a small power
cost for as long as one is selected.

The Solar System cache stays as is: lossy entries fail §7.9, and a flag repack (48 B) is not worth
its cost. Release builds keep only error logs and do not store their text: an error prints
`ASTRO_ERROR` (or `ASTRO_ERROR <code>`) after the SDK's `file.c:line` (§5.5), which removes about 50
message strings. Debug builds pass an empty file name and line 0, which saves only 64-96 B of
`.text` because each call still passes a file-name pointer and a line number; the 64 KB debug builds
pass the `ASTRO_ERROR` marker as that file name instead of prefixing every error message (§5.5),
which saves about 1 KB. The label, azimuth and
elevation live in the main-screen side of the `ScreenState` union (§9.3), so each of the three
snapshot buffers is 288 B and the status reason is a pointer. Shared helpers have one home each:
`src/c/util/bytes.h` (little-endian readers), `util/timer.h` (`cancel_timer`), `util/format.[ch]`
(fixed-point formatting), `services/persist_keys.h` and the `LocationError` codes in `location.h`.

**App stack.**

PebbleOS gives a native app only a 2,048 B task stack (including the MPU guard), and syscalls such
as `resource_load_byte_range` run privileged on that same stack. An overflow inside a syscall is a
kernel fault that reboots the whole watch rather than ending the app. The ephemeris reads are the
deepest path under a syscall. PebbleOS frames add 400-700 B below the app's own chain, so the
app's deepest chain stays within about 1.5 KB. A release stack high-water probe (firmware painted
below `main`) measures peaks of 1,672 B (basalt) and 1,704 B (emery) while scrolling the Solar
System list after a location update. A 320 B pad on the read does not reboot (peak 1,984 B); an unmitigated pad of 192 B on
the earlier, deeper frames hard-faulted the basalt emulator. On basalt the
stack is 0x20018020-0x20018800, just below the app image. After a live UTC change the minute tick
recalculates the position uncached, which runs the firmware read on the stack; the
`live-clock-change` emulator case covers it on every platform and mode.

Current deepest chains (`-fstack-usage`, release LTO; depth from the named caller, `main` adds the
depth shown in parentheses where it differs):

| Chain | Depth | Platform |
|---|---:|---|
| Satellite position: `main` > ... > `catalog_satellite_position` > `astro_sgp4_propagate` > `prv_dspace` > `astro_sincos` (no syscall below it) | 1,284 B | emery, gabbro |
| Moon apparent place (deepest ephemeris chain) from `select_click` (from `main`) | 1,028 B (1,132 B); 1,084 B (1,140 B) | flint and basalt; emery |
| Ephemeris read: `select_click` to `__indirect_call` (from `main`) | 832 B (936 B); 888 B (944 B) | flint; emery |
| Pass search: `pass_callback` > `prv_bisect` > `prv_sample` > `astro_sgp4_propagate` (top phase `prv_golden` > `prv_sample` is the same depth) | 956 B | emery, gabbro |
| `pass_start` | 816 B | emery, gabbro |
| Catalog read: `select_click` to `resource_load_byte_range` (from `main`) | 360 B (464 B); 480 B (536 B) | flint and basalt; emery and gabbro |
| Satellite element read: `select_click` to `catalog_extra_read` (from `main`) | 664 B (720 B) | emery, gabbro |

The flint and basalt catalog read chain is `select_click`(0) > `cycle_catalog`(24) >
`select_catalog`(32) > `find_object`(112) > `catalog_object`(48) > `catalog_open`(48) >
`read_string`(72) > `catalog_resource_read`(24). Notable frames: `canvas_update` 272 B on flint,
basalt and diorite, 264 B on chalk, 320 B on emery and 296 B on gabbro (336 B, 328 B, 384 B and
360 B with `draw_icon` and `draw_text` below it). Text drawing under `canvas_update` is the deepest
path on emery and gabbro (runtime peaks of about 1.8 KB in debug builds), so the type icon is drawn
by the `noinline` `draw_type_icon` (32 B), which returns before the text is drawn, and
`draw_label` and `draw_type_text` are forced inline: as ordinary functions they added 88 B under
the label's text drawing; `pass_footer` 328 B with its callees; `pass_alert_poll` 96 B. SDP4 frames (emery):
`astro_sgp4_propagate` 344 B, `prv_dspace` 240 B, `prv_dpper` 152 B, `prv_secular` 80 B, and at
initialization `prv_init_near` and `prv_init_deep` 304 B each (never stacked), `prv_deep_body` 232 B
and `prv_deep_half_day` 208 B. `prv_dspace` is called from `astro_sgp4_propagate` after
`prv_secular` returns, so the two are never stacked (saves 88 B). The geosynchronous phase
(`prv_geo`) is inlined into `prv_advance` at the same depth as the other phases.

Measures that keep frames small on paths under or near the resource reads:

- `astro_ephemeris_position` (88 B) is split into `noinline` per-body helpers; the Pluto read
  buffer holds 2 terms and `pluto_heliocentric` is 208 B (three 28-byte rows in an 84-byte buffer).
- The term loop is in the `noinline` `vsop_batch` (48 B), which runs between reads, not under them;
  `vsop` is 224 B with a 96 B read buffer; `f32` is a `noinline` 8 B leaf (saves 48 B of `.text`
  against inlining).
- `step_may_be_slow`, `init`, the horizontal-coordinate, elevation-filter and fixed-object helpers
  are `noinline`, so their locals are not live during the reads. The draw scratch buffers in
  `main_window.c` are static.
- Catalog navigation uses shared scratch storage for its candidate and search result.
- `calculate_error` (80 B) is a separate `noinline` function that runs after the position
  calculation. `favorites.c` has no stack buffer over 4 bytes (entries and changes are static);
  reading an object through Favorites adds 72-80 B to the catalog read chain. A reference record of
  a phone list (§8.8) uses the same reader, 24 B deeper on emery and gabbro. The phone catalog
  cache reads use one static 128-byte buffer.
- The satellite path is in `noinline` `calculate_satellite` and `catalog_satellite_position`, so it
  does not add to the ephemeris chain. The `TEST_SGP4` hook is `noinline`: inlined into `tick`, its
  304 B frame would sit under the ephemeris reads.
- The `exp`/`log` replacements are leaf functions with 40 B frames that run only for magnitude and
  refraction. The Pluto series calls `astro_sin` and `astro_cos` separately because
  `astro_sincos`'s out-parameters add 16 B to `pluto_heliocentric`, whose frame is live under that
  read. `astro_wrap` calls `astro_floor` (20 B).

Together these lowered the static worst-case depth to the ephemeris read from 1,416 B to 944 B and
cost about 800 B of release `.text`. Alternatives rejected because they deepen the stack: folding
the three light-time loops in `ephemeris.c` into one function (chain to `__indirect_call` 840 B to
1,016 B, from a frame shared with the minor-planet elements above `vsop`), and folding the two Moon
series loops into one (`moon_position`, live under the Moon reads, 280 B to 288 B). Keep new frames
on these paths small and re-measure after changes.

**No libm on any platform.**

`src/c/astro/astro_math.[ch]` is the only home of math functions; no app source includes
`<math.h>`, and `tools/check_libm.py` fails the build workflow if a libm symbol is linked.
`arm-none-eabi-nm` finds none of `libm.a`'s global symbols, nor `__errno`, `_impure_data`,
`_impure_ptr` or `__sf` (stdio state pulled in by the libm errno wrappers), in any of the 6 ELFs of
the release, debug and `--test-sgp4` builds.

| Function | Replaces | Implementation |
|---|---|---|
| `astro_sincos`, `astro_sin`, `astro_cos`, `astro_tan` | `sin`, `cos`, `tan` | Cody-Waite reduction and Taylor polynomials; no `__ieee754_rem_pio2`, `__kernel_rem_pio2`, kernels, tables or `scalbn` (arbitrary-size reduction the app never needs) |
| `astro_exp`, `astro_log`, `astro_log10` | `exp`, `log`, `log10` | Exponent-bit manipulation; `atanh` series for `log`; ln 2 range reduction plus Taylor polynomial for `exp` |
| `astro_sqrt` | `sqrt` | fdlibm `e_sqrt.c`, bit by bit, correctly rounded |
| `astro_atan2` | `atan2`, `atan` | fdlibm `e_atan2.c` and `s_atan.c`: the 0.5/1/1.5/∞ breakpoints and the 11-coefficient polynomial; constants match newlib's `libm.a` bit for bit |
| `astro_floor` | `floor` | Exact |
| `astro_lround` | `lround` | C99; NaN gives 0 and out-of-range results saturate, as the watch's conversion does |
| `astro_fmin`, `astro_fmax`, `astro_fabs`, `astro_isfinite`, `astro_isnan` | `fmin`, `fmax`, `fabs`, `isfinite`, `isnan` | Inline built-ins (C99 NaN rules); no `__fpclassifyd` |

`astro_exp`, `astro_log` and `astro_log10` serve the refraction pressure and every magnitude
calculation, including the minor-planet H-G phase function. Host sweeps (`test/astro/test_math.c`)
against libm:

| Function | Observed error |
|---|---|
| `astro_sincos` and relatives | 1.1e-16 maximum absolute for \|x\| <= 1e5 (`test_sincos`); rise/set times and positions agree within 3e-13° on the full dump comparison |
| `log`, `log10` | 4.4e-16 maximum scaled over 1e-300..1e300; 1.1e-16 absolute on [0.5, 2] |
| `exp` | 4.4e-16 maximum relative over [-708, 709.7] |
| Refraction pressure | 2.3e-13 hPa over -500..12000 m |
| `5*log10(r*Δ)` | 3.6e-15 mag |
| H-G phase term | 2.7e-15 mag |
| `astro_sqrt` | Bit-identical to libm on 2.4·10⁷ random doubles over every exponent and 4·10⁶ squares and their neighbours |
| `astro_atan2` | Within 1 ulp of glibc over random bit patterns, special cases identical (sign of zero included), 1.46 ulp at most against `atan2l` |
| `astro_floor`, `astro_lround` | Identical to libm on random bit patterns and exhaustively around every integer and half-integer of ±2·10⁶ and around powers of two up to 2⁶² |
| `asin`, `acos` | Within 4.5·10⁻¹⁶ rad |

The end-to-end comparison is in §7.9. The §12.1 trig-cost estimates hold.

Size effect: the replacements save `.text` on every platform. Newlib's `exp`/`log`/`log10` (about
2.6 KB) are replaced by about 0.6 KB, saving 1,848 B on the 64 KB platforms. Dropping
`sin`/`cos`/`tan` saves 4,432 B on the 64 KB platforms and 4,536 B on emery and gabbro. On flint,
newlib's `sqrt`, `__ieee754_sqrt`, `atan2`, `__ieee754_atan2`, `atan`, `floor`, `lround`, `fmin`,
`fmax` and `__fpclassifyd` occupy 2,380 B of `.text` plus 64 B of `atan` tables; `astro_sqrt`
(248 B), `astro_atan2` and its `atan` kernel (424 + 760 B plus 64 B of tables), `astro_floor`
(148 B) and `astro_lround` (168 B) replace them. No libm stack frames are on the resource-read
chains.
