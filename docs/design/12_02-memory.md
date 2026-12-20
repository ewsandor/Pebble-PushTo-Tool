[Design index](../DESIGN.md) · [§12 Performance, Memory and Power Budgets](12_00-performance-memory-and-power-budgets.md)

# 12.2 Memory (flint, the tightest required platform: 64 KB code + heap)

All figures are Pebble SDK 4.44 release builds with LTO unless stated otherwise, and are build- and
firmware-specific. The 64 KB platforms have a tight heap budget, so measure after any growth.

**Build flags.**

Release builds compile out log calls and their diagnostic timing arguments (4,536-4,544 B on every
platform) and use `-flto -fno-fat-lto-objects` (a further 1,536-1,552 B, including 1,536 B on
flint). The SDK linker uses `-Wl,--gc-sections`. The debug build of every 64 KB platform also uses
LTO (`wscript`, `LOW_MEMORY_PLATFORMS`) because the non-LTO debug build does not fit with
Favorites; emery and gabbro debug stay non-LTO. The table shows the effect of the flags (SDK
post-link memory report):

| Platform | RAM limit | All logs, no LTO | Release, no LTO | Release, LTO | LTO saving | Release free heap |
|---|---:|---:|---:|---:|---:|---:|
| flint | 64 KB | 62,564 B | 58,020 B | 56,484 B | 1,536 B | 9,052 B |
| basalt | 64 KB | 62,456 B | 57,912 B | 56,376 B | 1,536 B | 9,160 B |
| diorite | 64 KB | 62,456 B | 57,912 B | 56,376 B | 1,536 B | 9,160 B |
| chalk | 64 KB | 62,136 B | 57,600 B | 56,048 B | 1,552 B | 9,488 B |
| emery | 128 KB | 62,612 B | 58,076 B | 56,540 B | 1,536 B | 74,532 B |
| gabbro | 128 KB | 62,572 B | 58,028 B | 56,476 B | 1,552 B | 74,596 B |

GCC 14.2.1 `-fstack-usage` reports are byte-for-byte identical between non-LTO and LTO release
builds on all platforms (for example `search_moving_event` 320 B, `sample_height` 96 B,
`astro_next_event` 160 B, `astro_ephemeris_position` 608 B). Catalog navigation uses shared
scratch storage for its candidate and search result to avoid overflowing the small app stack
during ephemeris calculations.

**Heap gate.**

`tools/check_heap.py` (CI, after the release build) fails when flint's free heap at load, computed
from the ELF and cross-checked with the SDK's memory report, drops below the startup allocation
(1,120 B) plus a 2,048 B margin, **3,168 B**. It warns within 1 KB above the gate.

**Resources.**

| Resource | Measured size |
|---|---|
| `catalogs.bin` | 18,892 B |
| `ephemeris.bin` (VSOP87D + Moon/Pluto coefficients + 4 × 46 minor-body records, version 3) | 28,700 B |
| `app_resources.pbpack` (all registered app resources, including icons) | 52,684 B |
| Pebble resource limit | 256 KB |

The truncated, compact ephemeris is described in §8.3. Moving the Moon and Pluto tables from
compiled C arrays into `ephemeris.bin` recovered about 2.9 KB of free heap at load on flint.

**App stack.**

PebbleOS gives a native app only a 2,048 B task stack (including the MPU guard), and syscalls such
as `resource_load_byte_range` run privileged on that same stack. An overflow inside a syscall is a
kernel fault that reboots the whole watch rather than ending the app. The ephemeris reads are the
deepest path. A release stack high-water probe (firmware painted below `main`) measured 1,872 B on
basalt and 1,840 B on emery while scrolling the Solar System list after a location update, and
padding the read by 192 B made the basalt emulator hard-fault and reboot.

Measures to keep frames small on these paths:

- `astro_ephemeris_position` is split into `noinline` per-body helpers.
- The Pluto read buffer holds 2 terms.
- `step_may_be_slow` and `init` are `noinline`.
- The draw scratch buffers in `main_window.c` are static.
- The horizontal-coordinate, elevation-filter and fixed-object helpers are `noinline`, so their
  locals are not live during the reads.

Together these lowered the static worst-case depth to the read call from 1,416 B to 944 B from the
navigation handler (basalt) and cost about 800 B of release `.text`. Measured peaks are 1,672 B
(basalt) and 1,704 B (emery), and a 320 B pad on the read no longer reboots (peak 1,984 B). After a
live UTC change the minute tick recalculates the position uncached, which previously ran the
firmware read into the stack guard (on basalt the stack is 0x20018020-0x20018800, just below the
app image); the `live-clock-change` emulator case is not quarantined on any platform or mode. Keep
new frames on these paths small and re-measure after changes.

**Footprint of the 64 KB and emery builds.**

Release, LTO, after the libm removal, the code-size cleanup and the log and screen-state changes
below (before Favorites); text/data/bss in bytes:

| Platform | `.text` | `.data` | `.bss` | Free heap at load |
|---|---:|---:|---:|---:|
| flint | 50,911 | 304 | 2,928 | 11,393 B |
| basalt, diorite | 50,807 | 304 | 2,924 | 11,501 B |
| chalk | 50,442 | 304 | 2,932 | 11,858 B |
| emery | 58,345 | 556 | 2,992 | 69,179 B |
| gabbro | 58,244 | 556 | 3,032 | 69,240 B |

The sections below give the cost of each later feature; flint's current free heap at load is 7,697 B
(see Favorites).

**Feature costs.**

**Object types on the banner.**

`text+data+bss` grows by 364 B on flint and diorite and 348 B on emery, mostly the 16 type label
strings; `.data` grows by 64 B for their pointers and `Catalog` is 2 B larger. The catalog pack
shrinks by 156 B (to 18,738 B) because type labels are no longer stored as names.

**Display precision from an estimated error.**

`accuracy.c` (the error estimate, refresh rule and label decision), the per-axis error state and
the label text add 2,164 B to flint (`.text` +2,024 B, `.data` +48 B, `.bss` +92 B); the free heap
falls by the same amount, and the other platforms grow by 2,092-2,220 B. Stack (flint): the deepest
ephemeris chains are unchanged, because `calculate_error` (80 B frame) is a separate `noinline`
function that runs after the position calculation; `canvas_update` grows from 256 B to 272 B.

**Catalog IDs and flags.**

Selection memory keyed by catalog ID, the pack format 1 migration, the `BYPASS_FILTERS` checks and
the `TEST_CATALOG_FLAGS` hook add **about 290 B** to the release RAM footprint: about 180 B for the
migration in `init()` and `selection.c`, 56 B for the filter bypass and 36 B for the test hook.
`find_object` keeps its 120 B frame because the flag is read where it is tested instead of being
kept in a local, so the deepest chains are unchanged.

**Hidden catalogs.**

The hidden-ID list (`visibility.c`), the directory accessor and the Select skipping add **1,000 B**
to the release footprint on flint (`.text` +968 B, `.bss` +32 B); diorite and emery grow by the same
amount. The largest locals are two 34-byte buffers in code reached from `init()` and the AppMessage
handler, not from the position or text-drawing paths.

**Truncated, compact ephemeris.**

The resource shrinks from 109,120 B to 28,700 B and `app_resources.pbpack` from 133,104 B to
52,684 B on every platform (§8.3). The float32 decoding (`f32()`, `vsop_batch()`, `__aeabi_f2d`,
66 B) adds 208 B of `.text` on every platform; `.data` and `.bss` are unchanged. Stack (flint, emery
and basalt):

- `vsop` is 224 B. The term loop is in the `noinline` `vsop_batch` (48 B), which runs between reads,
  not under them; the read buffer stays 96 B.
- `pluto_heliocentric` is 208 B (three 28-byte rows in an 84-byte buffer) and `minor_elements` 72 B.
- `f32` is a `noinline` 8 B leaf called between reads; it saves 48 B of `.text` against inlining.
- `astro_ephemeris_position` is 88 B. From it down to `catalog_resource_read` the deepest chain is
  592 B, and the deepest chain to the read (`__indirect_call`) is 840 B from `navigation_pressed`
  (976 B from `main`). The planet (`vsop`) and Pluto chains tie at that depth.
- The deepest chain overall (Moon apparent place) is 1,016 B on flint and 1,040 B on emery.

**No libm on any platform.**

`src/c/astro/astro_math.[ch]` is the only home of math functions; no app source includes
`<math.h>`, and `tools/check_libm.py` fails the build workflow if a libm symbol is linked.
`arm-none-eabi-nm` finds none of `libm.a`'s global symbols, nor `__errno`, `_impure_data`,
`_impure_ptr` or `__sf` (stdio state pulled in by the libm errno wrappers, which were `.data` and
`.bss`), in any of the 6 ELFs of the release, debug and `--test-sgp4` builds.

| Function | Replaces | Implementation |
|---|---|---|
| `astro_sincos`, `astro_sin`, `astro_cos`, `astro_tan` | `sin`, `cos`, `tan` | Cody-Waite reduction and Taylor polynomials; no `__ieee754_rem_pio2`, `__kernel_rem_pio2`, kernels, tables or `scalbn` (arbitrary-size reduction the app never needs) |
| `astro_exp`, `astro_log`, `astro_log10` | `exp`, `log`, `log10` | Exponent-bit manipulation; `atanh` series for `log`; ln 2 range reduction plus Taylor polynomial for `exp` |
| `astro_sqrt` | `sqrt` | fdlibm `e_sqrt.c`, bit by bit, correctly rounded |
| `astro_atan2` | `atan2`, `atan` | fdlibm `e_atan2.c` and `s_atan.c`: the 0.5/1/1.5/∞ breakpoints and the 11-coefficient polynomial; constants match newlib's `libm.a` bit for bit |
| `astro_floor` | `floor` | Exact |
| `astro_lround` | `lround` | C99; NaN gives 0 and out-of-range results saturate, as the watch's conversion did |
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

The end-to-end comparison is in §7.9. The §12.1 trig-cost estimates are unchanged.

Size: removing newlib's `exp`/`log`/`log10` (about 2.6 KB, replaced by about 0.6 KB) saves
1,848 B of `.text` on the 64 KB platforms. Removing `sin`/`cos`/`tan` saves 4,432 B of `.text` on
the 64 KB platforms and 4,536 B on emery and gabbro. On flint, newlib's `sqrt`, `__ieee754_sqrt`,
`atan2`, `__ieee754_atan2`, `atan`, `floor`, `lround`, `fmin`, `fmax` and `__fpclassifyd` were
2,380 B of `.text` plus 64 B of `atan` tables; `astro_sqrt` (248 B), `astro_atan2` and its `atan`
kernel (424 + 760 B plus 64 B of tables), `astro_floor` (148 B) and `astro_lround` (168 B) replace
them.

Stack: the new `exp`/`log` functions are leaf functions with 40 B frames that run only for
magnitude and refraction, not under the ephemeris resource reads. The Pluto series calls
`astro_sin` and `astro_cos` separately because `astro_sincos`'s out-parameters add 16 B to
`pluto_heliocentric`, whose frame is live under that read. `astro_wrap` calls `astro_floor` (20 B),
so the deepest chain overall (Moon apparent place) is 1,036 B on flint and 1,060 B on emery; no
syscall runs below it. The chains to the resource reads are 840 B to `__indirect_call` from
`navigation_pressed` (976 B / 960 B from `main`) and 352 B / 392 B to `resource_load_byte_range`.

Two merges were measured and rejected. Folding the three light-time loops in `ephemeris.c` into one
function grew the chain to `__indirect_call` from 840 B to 1,016 B (a shared frame with the
minor-planet elements sits above `vsop`). Folding the two Moon series loops into one grew
`moon_position`, live under the Moon reads, from 280 B to 288 B.

**Code-size cleanup, logs and screen state.**

- Dead code is gone (`UI_ANIMATIONS`, `STR_ALTITUDE_UNKNOWN`, `catalog_sync_deinit`,
  `location_altitude_known`, `catalog_is_phone`, `catalog_short_title`, `catalog_dir_title`, the SDK
  template leftovers in `wscript`).
- Shared code has one home each: `src/c/util/bytes.h` (little-endian readers), `util/timer.h`
  (`cancel_timer`), `util/format.[ch]` (fixed-point formatting), `services/persist_keys.h` and the
  `LocationError` codes in `location.h`.
- Release builds keep only error logs and do not store their text: an error prints `ASTRO_ERROR`
  (or `ASTRO_ERROR <code>`) after the SDK's `file.c:line` (§5.5), which removes about 50 message
  strings.
- Debug builds pass an empty file name and line 0, which removes the file-name strings and line
  arguments. This saves only 64-96 B of `.text`, because each call still passes a file-name pointer
  and a line number, now to one shared empty string and 0.
- The label, azimuth and elevation live in the main-screen side of the `ScreenState` union (§9.3),
  so each of the three snapshot buffers is 288 B and the status reason is a pointer. `update_display`
  grows by 48 B.
- The Solar System cache is unchanged: lossy entries failed §7.9, and a flag repack (48 B) was not
  kept.

Stack is unchanged: every chain to `__indirect_call` and to `resource_load_byte_range` keeps its
depth, and `canvas_update` is 272 B.

**Favorites.**

The issue's budget was about 1 to 1.5 KB on flint. The list code (`favorites.c`), the per-object
provider in `catalog.c`, the coordinator's long-press, empty state and message handling, and the
settings key cost **about 3.4 KB** on flint (release). The state is 264 B of entries and a 64 B
change buffer (`.bss`), plus the scratch `Catalog` for the source catalog; stored lists are
compared by checksum, so no function holds a stored-list buffer on the stack.

| Flint, free heap at load | Without Favorites | With Favorites | Gate |
|---|---:|---:|---:|
| Release | 11,259 B | 7,697 B | 3,168 B |
| Debug (LTO) | | 2,868 B | none |

Stack: reading an object through Favorites (`favorites_object` to `catalog_open` and
`catalog_object`) adds 72 to 80 B to the deepest chain that reaches `resource_load_byte_range`
(528 B on emery without it). The deepest chain overall is 1,140 B on flint. `favorites.c` has no
stack buffer over 4 bytes (the entries and changes are static).

**SGP4 satellite propagator (emery and gabbro only).**

Without `TEST_SGP4` the propagator is unreferenced in release and LTO drops it. With the test hook
(the real cost of SGP4 plus the hook's log formatting), emery grows by 9,840 B (`.text` 68,496 B,
`.bss` 4,280 B; free heap 67,616 B to 57,776 B). **The flint build does not link**: the `APP`
region overflows by 1,936 B (basalt and diorite 1,828 B, chalk 1,452 B), because the cost of about
9.7 KB exceeds the 7,760 B free. In the hook build `astro_sgp4_init` is 4,336 B,
`astro_sgp4_propagate` 2,276 B, `prv_secular` 840 B and `prv_cbrt` 292 B (7.7 KB of soft-float
code), and the state is 248 B of `.bss`.

**Decision: satellites are emery and gabbro only**; `SATELLITE_PLATFORMS` leaves out flint, basalt,
chalk and diorite. Moving `astro_sgp4_init` (and `prv_cbrt`, used only there) to the phone was
considered: it would save about 4.6 KB, leaving about 5 KB on the watch and flint at about 2.7 KB
free at load, below the 3,168 B heap gate before any element storage, pass search or UI. It would
also split one algorithm between C and JavaScript with a shared state layout to keep in step.
Compiling out the minor-planet code (#83) and #30 together free at most about 2.4 KB. The hook's
flint run therefore used a stripped build (hook, SGP4 and an empty window, 17,624 B).

Time per `astro_sgp4_propagate` call (100 calls per minute tick, ISS elements, 1 ms resolution;
emulator timing is indicative only): flint 60 to 100 µs (mean about 76 µs over 5 ticks), emery 70 to
120 µs (mean about 85 µs over 6 ticks).

The test hook is `noinline`: inlined into `tick`, its 304 B frame sat under the ephemeris reads
(ephemeris chain 1,064 B against 776 B), so the ephemeris chains stay at 776 B from `tick` and 992 B
from `main` (flint).

**Phone catalogs (emery and gabbro only).**

With the code built for every platform, flint `.text` grew by 4,400 B, `.data` from 528 B to 808 B
and `.bss` from 4,016 B to 4,060 B, and free heap at load fell from 7,760 B to 3,036 B (-4,724 B,
against a target of about 1,500 B): the cache about 2.2 KB with 280 B of state, the protocol handler
about 0.9 KB, `catalog.c` 0.7 KB, the app's loading and timer logic about 0.8 KB. That is 132 B under
the 3,168 B heap gate, and the debug build did not link on flint (`APP` overflowed by 2,056 B).
**Decision: phone catalogs are built for emery and gabbro only** (`PHONE_CATALOG_PLATFORMS`, §8.8).

The 64 KB platforms carry only the shared `catalog.c` structure and the write-only-on-change fixes
in `selection.c` and the filter notice, which cost 204 B of free heap. Free heap at load with the
phone catalog code (release; debug in the last column):

| Platform | Release | Debug |
|---|---:|---:|
| flint | 6,432 B | 1,476 B |
| diorite, basalt | 6,540 B | 1,584 B |
| chalk | 6,900 B | 2,096 B |
| emery | 61,620 B | 56,600 B |
| gabbro | 61,700 B | 56,808 B |

All six debug builds link. The phone code on emery and gabbro costs 4,880 B and 4,888 B of free heap.

Stack (`-fstack-usage`, release LTO, code built in): `select_click` to `resource_load_byte_range`
is 352 B on flint and basalt (`select_click`(0) > `cycle_catalog`(24) > `select_catalog`(72) >
`find_object`(120) > `catalog_object`(40) > `read_string`(72) > `catalog_resource_read`(24)) and 448 B
on emery (`select_click`(0) > `cycle_catalog`(16) > `load_hold_done`(32) > `load_ended`(16) >
`open_catalog`(32) > `select_catalog`(56) > `find_object`(120) > `catalog_object`(48) >
`read_string`(64) > `read_blob`(40) > `catalog_resource_read`(24)). The chain to `load_chunk` is the
same, because `load_chunk` replaces `catalog_resource_read` frame for frame. The ephemeris read
chain (`__indirect_call`) from `select_click` is 888 B on flint and 944 B on emery (928 B from
`load_hold_done`), and 976 B and 960 B from `main`. The deepest chain overall (Moon apparent place)
is 1,064 B from `select_click` and 1,152 B from `main` on flint, 1,144 B and 1,160 B on emery. The
cache reads use one static 128-byte buffer, so no frame grew.

**Satellite elements.**

Release `.text` grows by 320 B on emery, 312 B on gabbro and 48 B on flint; `.data` + `.bss` is
unchanged (emery 5,016 B, gabbro 5,056 B, flint 4,728 B). The satellite code is compiled out on
flint: only the l10n label (+14 B) and the blob-0-only freshness change remain. Stack (emery,
`-fstack-usage`): `catalog_satellite_elements` 64 B, `catalog_extra_read` 48 B and
`catalog_satellite_decode` 48 B; `elements_hold_done` is 24 B and the request path is 100 B down to
`resource_load_byte_range`. The deepest release chain to a resource read (`deferred_step` to
`resource_load_byte_range`) is 416 B.

**Satellite positions, pass search and deep space (emery and gabbro).**

Costs on emery and gabbro (text+data+bss), measured as each step was added; flint is unaffected
beyond the small items noted.

| Step | Emery | Gabbro | Notes |
|---|---:|---:|---|
| Satellite positions in release (SGP4 near-earth) | `.text` +11,286 B | `.text` +11,294 B | `.data` +20 B, `.bss` +368 B; free heap 53,325 B (emery), 53,346 B (gabbro) |
| Pass search | +6,122 B | +6,178 B | Mostly `passes.c`, the pass formatter and the coordinator; free heap 46,947 B (emery), 46,912 B (gabbro) |
| Peak of the pass, maximum elevation on the footer, peak alert | +1,190 B | +1,214 B | |
| SDP4 deep-space propagator | +12,888 B | +12,888 B | Vallado's deep-space code in soft-float; `.bss` +360 B for the larger static `AstroSgp4State` (608 B); free heap 31,678 B (emery), 31,659 B (gabbro) |
| Deep space in the app (phone records, catalog states, error envelope, geosynchronous footer) | +321 B | +377 B | |

The 64 KB platforms are unaffected by SDP4 (satellites are compiled out) and carry no libm symbol.
After deep space, flint is 54,735 + 400 + 3,460 B and free heap at load is 6,941 B (flint),
7,049 B (basalt, diorite) and 7,366 B (chalk), all above the `tools/check_heap.py` threshold. The
satellite-only state, such as the 32 B of footer alternatives in `ScreenState`, is compiled out of
the 64 KB platforms. The pass search added 68 B to flint and the peak feature 24 B (the "max"
string and a l10n entry).

Stack (`-fstack-usage`, release, emery and gabbro):

- The satellite path is in `noinline` `calculate_satellite` and `catalog_satellite_position`, so it
  does not add to the ephemeris chain.
- The deepest chain overall is the satellite position, `main` > ... > `catalog_satellite_position`
  > `astro_sgp4_propagate` > `prv_dspace` > `astro_sincos`, 1,284 B, with no system call below it.
  The chains to `resource_load_byte_range` (512 B) and `__indirect_call` (944 B) are shorter.
- `pass_callback` > `prv_bisect` > `prv_sample` > `astro_sgp4_propagate` is 956 B (the top phase
  runs `prv_golden` > `prv_sample`, the same depth) and `pass_start` is 816 B. PebbleOS frames add
  400 to 700 B, so about 1.5 KB at most, under the 2 KB budget.
- `pass_footer` is 328 B and `pass_alert_poll` 96 B. `canvas_update` is 376 B on emery and 392 B on
  gabbro (the footer fit, `draw_round_event` > `fit_event` > `text_width`).
- SDP4 frames (emery): `astro_sgp4_propagate` 344 B, `prv_dspace` 240, `prv_dpper` 152,
  `prv_secular` 80, and at initialization `prv_init_near` and `prv_init_deep` 304 each (in turn),
  `prv_deep_body` 232 and `prv_deep_half_day` 208. `prv_dspace` is called from
  `astro_sgp4_propagate` after `prv_secular` returns, so the two are never stacked (this saves
  88 B). The geosynchronous phase (`prv_geo`) is inlined into `prv_advance` at the same depth as
  the other phases.

A selected satellite redraws every second (its position changes with the 1 s minimum refresh), a
small power cost for as long as one is selected.
