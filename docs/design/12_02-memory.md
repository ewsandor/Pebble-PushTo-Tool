[Design index](../DESIGN.md) · [§12 Performance, Memory and Power Budgets](12_00-performance-memory-and-power-budgets.md)

# 12.2 Memory (flint, the tightest required platform: 64 KB code + heap)

The original estimate of ~46 KB for a 64 KB watch was low. The table compares the pre-change
all-logging, non-LTO build with release builds before and after enabling LTO. These measurements
use Pebble SDK 4.44 and its post-link memory report:

| Platform | RAM limit | All logs, no LTO | Release, no LTO | Release, LTO | LTO saving | Release free heap |
|---|---:|---:|---:|---:|---:|---:|
| flint | 64 KB | 62,564 B | 58,020 B | 56,484 B | 1,536 B | 9,052 B |
| basalt | 64 KB | 62,456 B | 57,912 B | 56,376 B | 1,536 B | 9,160 B |
| diorite | 64 KB | 62,456 B | 57,912 B | 56,376 B | 1,536 B | 9,160 B |
| chalk | 64 KB | 62,136 B | 57,600 B | 56,048 B | 1,552 B | 9,488 B |
| emery | 128 KB | 62,612 B | 58,076 B | 56,540 B | 1,536 B | 74,532 B |
| gabbro | 128 KB | 62,572 B | 58,028 B | 56,476 B | 1,552 B | 74,596 B |

Separately, compared with the pre-change full-accuracy Flint build, `.text` decreased from
58,840 B to 54,992 B, a measured saving of **3,848 B** (SDK 4.44). The SDK's memory report shows
3,848 B more free heap at load on Flint.

Compiling out log calls and their diagnostic timing arguments saves 4,536–4,544 B on every
platform. Release-only `-flto -fno-fat-lto-objects` saves a further 1,536–1,552 B, including
1,536 B on flint, so the SDK 4.44 toolchain's LTO support is retained. The SDK linker continues
to use `-Wl,--gc-sections`; the debug flavor stayed non-LTO until Favorites (below).

Separately, removing the watch About screen and catalog-credit strings reduced the Flint `.text`
from 58,840 B to 57,328 B and `.bss` from 2,800 B to 2,532 B. The SDK footprint fell by 1,788 B,
from 62,564 B to 60,776 B, and free heap at load increased from 2,972 B to 4,760 B. These
measurements are build- and SDK-specific. The effect of the fixed TT−UTC offset change in the
current branch has not yet been measured for this configuration.

Object types on the banner (issue #4; release, LTO, SDK 4.44, against the previous commit):
text+data+bss grows on flint from 58,480 B to 58,844 B (+364 B), on diorite from 58,372 B to
58,736 B (+364 B) and on emery from 64,168 B to 64,516 B (+348 B), mostly the 16 type label
strings; `.data` grows by 64 B for their pointers and `Catalog` is 2 B larger. The catalog pack
shrinks from 18,894 B to 18,738 B, because type labels are no longer stored as names.

Satellite positions in release builds (#107, emery and gabbro; release, LTO, SDK 4.44): `.text`
61,817 B → 73,103 B on emery (+11,286 B) and 61,748 B → 73,042 B on gabbro (+11,294 B), `.data`
+20 B, `.bss` +368 B; free heap 64,999 B → 53,325 B (emery) and 65,028 B → 53,346 B (gabbro), mostly
SGP4 (it was linked only in debug builds before). Flint grows by about 150 B `.text` and 20 B
`.data` (new strings and the `TEST_PREVIEW` log line), free heap 7,697 B → 7,527 B; the other 64 KB
platforms have 7,635 to 7,984 B free (`tools/check_heap.py` passes). Stack (`-fstack-usage`, emery
and gabbro): the deepest static chain is unchanged at 1,156 B (the ephemeris path); the satellite
chains are shorter: `astro_sgp4_init` 712 B from `main` (about 804 B with its `sincos` tail),
`astro_sgp4_propagate` 616 B. The satellite path is in `noinline` `calculate_satellite` and
`catalog_satellite_position` so it does not add to the ephemeris chain. A satellite redraws every
second (the position changes with the 1 s minimum refresh), a small power cost for as long as one
is selected.

Satellite pass search (#107 part 2; release, LTO, SDK 4.44), text+data+bss in bytes, before and
after: emery 73,343 + 604 + 4,056 to 79,061 + 636 + 4,428 (+6,122 in total; free heap 53,069 to
46,947 B), gabbro 73,282 + 604 + 4,096 to 79,056 + 636 + 4,468 (free heap 53,090 to 46,912 B),
flint 54,393 + 352 + 3,444 to 54,429 + 384 + 3,444 (+68 B, free heap 7,347 to 7,279 B, 4,111 B above
the `tools/check_heap.py` threshold; the satellite-only state, such as the 32 B of footer
alternatives in `ScreenState`, is compiled out of the 64 KB platforms), basalt and diorite free
heap 7,455 to 7,387 B, chalk 7,812 to 7,744 B. Most of the emery and gabbro growth is `passes.c`,
the pass formatter and the coordinator. Stack (`-fstack-usage`, release, emery and gabbro): the
deepest new chain is `pass_callback` > `prv_bisect` > `prv_sample` > `astro_sgp4_propagate`
at 772 B (the app's share; PebbleOS frames add 400 to 700 B, so
about 1.5 KB at most, under the 2 KB budget), `pass_start` > `satellite_load` >
`astro_sgp4_init` 668 B, and `canvas_update` 376 B on emery and 392 B on gabbro (the footer
fit, `draw_round_event` > `fit_event` > `text_width`). The deepest chain overall is still the
ephemeris path (`main` 1,164 B, 1,156 B before).

Peak of the pass, the maximum elevation on the footer and the peak alert (release, LTO, SDK 4.44),
text+data+bss in bytes, before and after: emery 79,725 + 636 + 4,452 to 80,847 + 640 + 4,516
(+1,190), gabbro 79,704 + 636 + 4,492 to 80,850 + 640 + 4,556 (+1,214), flint 54,501 + 384 + 3,444
to 54,513 + 388 + 3,452 (+24 B, the "max" string and a l10n entry; free heap 7,207 to 7,183 B, 4,015 B
above the `tools/check_heap.py` threshold), basalt and diorite free heap 7,315 to 7,291 B. Stack
(`-fstack-usage`, release, emery and gabbro): the deepest new chain is `pass_callback` >
`prv_bisect` > `prv_sample` > `astro_sgp4_propagate` at 780 B (772 B before; the top phase runs
`prv_golden` > `prv_sample`, the same depth), `pass_footer` 328 B and `pass_alert_poll` 96 B; the
deepest chain overall is unchanged (`main` 1,164 B).

Deep space in the app (#125, phone records, catalog states, error envelope, geosynchronous footer; release,
LTO, SDK 4.44), text+data+bss in bytes, before (2f7d381) and after: emery 93,846 + 656 + 4,892 to 94,155
+ 652 + 4,908 (+321), gabbro 93,825 + 656 + 4,932 to 94,190 + 652 + 4,948 (+377), flint 54,746 + 404 + 3,460
to 54,735 + 400 + 3,460 (-15 B: the "Deep space" string is gone); free heap on the 64 KB platforms
7,049 B (basalt, diorite), 7,366 B (chalk) and 6,941 B (flint), all above the `tools/check_heap.py`
threshold, and no libm symbol is linked. Stack (`-fstack-usage`, release, emery and gabbro): the deepest chain
is unchanged at 1,284 B (`main`), `pass_callback` > `prv_bisect` > `prv_sample` >
`astro_sgp4_propagate` 956 B and `pass_start` 816 B; the geosynchronous phase (`prv_geo`) is
inlined into `prv_advance` at the same depth as the other phases.

Deep-space propagator, SDP4 (#125; release, LTO, SDK 4.44), text+data+bss in bytes, before (08311a0)
and after: emery 81,318 + 656 + 4,532 to 93,846 + 656 + 4,892 (+12,888; free heap 44,566 to
31,678 B), gabbro 81,297 + 656 + 4,572 to 93,825 + 656 + 4,932 (free heap 44,547 to 31,659 B). The
64 KB platforms are byte-identical (satellites are compiled out there), and no libm symbol is
linked anywhere. The `.text` is Vallado's deep-space code in soft-float; `.bss` +360 B is the larger
static `AstroSgp4State` (608 B). Frames (`-fstack-usage`, emery): `astro_sgp4_propagate` 344 B
(320 before), `prv_dspace` 240, `prv_dpper` 152, `prv_secular` 80, and at initialization
`prv_init_near` and `prv_init_deep` 304 each (in turn), `prv_deep_body` 232 and `prv_deep_half_day`
208. `prv_dspace` is called from `astro_sgp4_propagate` after `prv_secular` returns, so the two
are never stacked (that saved 88 B). The deepest chain overall is now the satellite position,
`main` > ... > `catalog_satellite_position` > `astro_sgp4_propagate` > `prv_dspace` > `astro_sincos`,
1,284 B (1,164 B before, the ephemeris path), with no system call below it; the chains to
`resource_load_byte_range` (512 B) and `__indirect_call` (944 B) are unchanged.

Display precision from an estimated error (#103) adds `accuracy.c` (the error estimate, refresh
rule and label decision), the per-axis error state and the label text. Measured against `main`
89c2e0d (release, LTO, SDK 4.44): flint `.text` 49,856 B → 51,880 B (+2,024 B), `.data` +48 B,
`.bss` +92 B, so text+data+bss grows from 54,228 B to 56,392 B (+2,164 B); the free heap falls by
the same amount (the other platforms grow by 2,092–2,220 B). Stack (`-fstack-usage`, flint): the
deepest ephemeris chains are unchanged, because the error calculation (`calculate_error`, an
80 B frame) is a separate `noinline` function that runs after the position calculation, and
`canvas_update` grows from 256 B to 272 B.

GCC 14.2.1 `-fstack-usage` reports were byte-for-byte identical between the release non-LTO
control and LTO builds on all platforms. In particular, `search_moving_event` uses 320 B,
`sample_height` 96 B, `astro_next_event` 160 B, and `astro_ephemeris_position` 608 B; the moving
rise/set search's reported C frames did not grow with LTO. Catalog navigation uses shared scratch
storage for its candidate and search result to avoid overflowing the small app stack during
ephemeris calculations.

PebbleOS gives a native app only a 2,048 B task stack (including the MPU guard), and syscalls such
as `resource_load_byte_range` run privileged on that same stack. An overflow inside a syscall is a
kernel fault that reboots the whole watch rather than ending the app (issue #66). The ephemeris
reads were the deepest path: a release stack high-water probe (firmware painted below `main`)
measured 1,872 B on basalt and 1,840 B on emery while scrolling the Solar System list after a
location update; padding the read by 192 B made the basalt emulator hard-fault and reboot. To keep
frames small, `astro_ephemeris_position` is split into `noinline` per-body helpers, the Pluto read
buffer holds 2 terms, `step_may_be_slow` and `init` are `noinline`, and the draw scratch buffers
in `main_window.c` are static. Static worst-case depth down to the read call dropped from 1,416 B
to 944 B from the navigation handler (basalt); measured peaks fell to 1,672 B (basalt) and 1,704 B
(emery), and a 320 B pad on the read no longer reboots (peak 1,984 B). Release `.text` grew by
704 B (flint, +56 B `.bss`). Keep new frames on these paths small and re-measure after changes.

The same overflow made a running app stop answering, or the watch reset, after a live UTC change
([#71](https://github.com/ewsandor/Pebble-PushTo-Tool/issues/71)): the minute tick then
recalculates the position uncached, and the firmware read ran into the stack guard (on Basalt,
the stack is 0x20018020–0x20018800, just below the app image; the fault was reported while
saving the app's context). On top of the changes above, the horizontal-coordinate,
elevation-filter and fixed-object helpers are `noinline`, so their locals are not live during the
reads. That lowers static depth to the read by another 88–112 B (release basalt: minute tick
912 B to 800 B, navigation 968 B to 880 B) for about 100 B of `.text`. The `live-clock-change`
emulator case is no longer quarantined on any platform or mode.

Pebble SDK 4.44 linked `.text` sizes after this change were 58,904 B (basalt), 58,584 B
(chalk), 58,904 B (diorite), 59,056 B (emery), 59,008 B (flint), and 59,016 B (gabbro).
No production C source changed, so the Moon-table change has a measured `.text` delta of 0 B;
the reduction is entirely in the generated resource.

The Flint emulator logged **2,908 B free heap after startup**. The pre-resource-move baseline was
2,016 B free at load and 820 B after startup; moving the Moon and Pluto tables from compiled C
arrays into `ephemeris.bin` recovered about 2.9 KB at load. These measurements are build- and
firmware-specific. The 64 KB targets have a tight heap budget; further growth requires measurement.

| Resources | Measured size |
|---|---|
| `catalogs.bin` | 18,892 B |
| `ephemeris.bin` (VSOP87D + Moon/Pluto coefficients + 4 × 46 minor-body records, version 3) | 28,700 B (109,120 B before #116) |
| `app_resources.pbpack` (all registered app resources, including icons; Pebble SDK 4.44) | 52,684 B (133,104 B before #116) |
| Pebble resource limit | 256 KB |

Libm-free `exp`/`log`/`log10` on the 64 KB targets: under `ASTRO_LOW_MEMORY`, `astro_exp`,
`astro_log` and `astro_log10` (`astro.c`) replace newlib's `exp`, `log`, `log10`, so
`__ieee754_exp/log/log10`, `__math_uflow` and `__math_oflow` are no longer linked on flint, basalt,
chalk and diorite (verified with `arm-none-eabi-nm`). Emery and Gabbro wrapped the real libm
functions unchanged until issue #120, which uses the replacements on every platform (below). They serve the refraction pressure and every magnitude calculation, including
the minor-planet H-G phase function. The replacements use exponent-bit manipulation, an
`atanh` series for `log` and a ln 2 range reduction plus a Taylor polynomial for `exp`. Host
sweeps (`test/astro/test_math.c`) against libm observed: `log`/`log10` max scaled error 4.4e-16
over 1e-300..1e300 and 1.1e-16 absolute on [0.5, 2]; `exp` max relative error 4.4e-16 over
[-708, 709.7]; refraction pressure 2.3e-13 hPa over -500..12000 m; `5*log10(r*Δ)` 3.6e-15 mag;
H-G phase term 2.7e-15 mag. Release `.text` (SDK 4.44) before to after: flint 55,440 B to
53,592 B (-1,848 B), basalt 55,336 B to 53,488 B, diorite 55,336 B to 53,488 B, chalk 54,976 B to
53,128 B (each -1,848 B); emery 59,232 B and gabbro 59,112 B are unchanged (libm wrappers only).
The new functions are leaf functions with 40 B frames that run only for magnitude and refraction,
not under the ephemeris resource reads, so the critical stack path does not grow.
The removed libm code was about 2.6 KB; the replacements are about
0.6 KB. Compiling out the minor-planet code is tracked separately (#83).

**Own range-reduced sin/cos/tan (issue #27).** The app no longer links newlib's `sin`, `cos`
or `tan`. These pull in `__ieee754_rem_pio2`, `__kernel_rem_pio2`, `__kernel_sin`, `__kernel_cos`,
their tables and `scalbn`, an arbitrary-size argument reduction the app never needs.
`astro_sincos`, `astro_sin`, `astro_cos` and `astro_tan` in `astro.c` use a Cody-Waite reduction
and Taylor polynomials (maximum absolute error 1.1e-16 against libm for |x| <= 1e5; host test
`test_sincos`). Inverse functions and `sqrt` remained libm until issue #120 (below). Measured with Pebble SDK 4.44 release
builds, before (commit 64725f8, which includes the `exp`/`log` change above) and after:

| Platform | `.text` before | `.text` after | Saving | Free heap at load before | after |
|---|---:|---:|---:|---:|---:|
| flint | 53,592 B | 49,160 B | 4,432 B | 7,580 B | 12,012 B |
| basalt | 53,488 B | 49,056 B | 4,432 B | 7,688 B | 12,120 B |
| diorite | 53,488 B | 49,056 B | 4,432 B | 7,688 B | 12,120 B |
| chalk | 53,128 B | 48,696 B | 4,432 B | 8,040 B | 12,472 B |
| emery | 59,232 B | 54,696 B | 4,536 B | 67,484 B | 72,020 B |
| gabbro | 59,112 B | 54,576 B | 4,536 B | 67,564 B | 72,100 B |

Rise/set times and positions are unchanged within 3e-13 degrees on the full dump comparison. The
§12.1 trig-cost estimates are unchanged. The build workflow fails if a libm trig symbol is linked
again. Static stack analysis (`pebble-stack` skill, release LTO, basalt and emery): the deepest
chain to the ephemeris resource read stays at 856 B. The Pluto series calls `astro_sin` and
`astro_cos` separately because `astro_sincos`'s out-parameters added 16 B to `pluto_heliocentric`,
whose frame is live under that read. The deepest chain overall grows by 80 B (936 B to 1,016 B on
basalt) where `spherical_vector` calls `astro_cos`. No syscall runs below it, and the libm frames
it replaces were not counted by the analysis.

**Catalog IDs and flags (issue #100).** Selection memory keyed by catalog ID, the pack format 1
migration, the `BYPASS_FILTERS` checks and the `TEST_CATALOG_FLAGS` hook add **about 290 B** to
the release RAM footprint (SDK 4.44, measured on top of #103; flint 56,392 B to 56,688 B, free
heap at load 9,144 B to 8,848 B; emery 62,072 B to 62,360 B). About 180 B of it is the migration
in `init()` and `selection.c`, about 56 B the filter bypass, 36 B the test hook. Static stack
analysis (release LTO, basalt and emery) is unchanged: `find_object` keeps its 120 B frame
because the flag is read where it is tested instead of being kept in a local, so the deepest
chains stay at 1,016 B (basalt) and 1,040 B (emery), and the chain to the ephemeris read at 856 B.

**Hidden catalogs (issue #102).** The hidden-ID list (`visibility.c`), the directory accessor and
the Select skipping add **1,000 B** to the release footprint on flint (text +968 B, bss +32 B;
56,688 B to 57,688 B; diorite and emery grow by the same amount). Its largest locals are two
34-byte buffers in code reached from `init()` and the AppMessage handler, not from the position or
text-drawing paths.

**SGP4 satellite propagator (issue #105).** Measured against `main` 7fc0894 (release, LTO,
SDK 4.44), without `TEST_SGP4`, the propagator is unreferenced and LTO drops it. The only change
in the release image is the `astro_horizontal` parallax fix (§7.11): flint `.text` 53,200 B to
53,232 B (+32 B, `.data` 528 B and `.bss` 4,016 B unchanged), free heap at load 7,792 B to 7,760 B;
emery 58,896 B to 58,928 B, free heap 67,648 B to 67,616 B. With `TEST_SGP4` (the real cost of
SGP4, plus the hook's log formatting) emery grows to `.text` 68,496 B, `.bss` 4,280 B (+9,840 B;
free heap 67,616 B to 57,776 B). **The flint build does not link**: the `APP` region overflows
by 1,936 B (basalt and diorite 1,828 B, chalk 1,452 B), that is the cost is about 9.7 KB against
7,760 B free. In the build with the hook, `astro_sgp4_init` is 4,336 B, `astro_sgp4_propagate`
2,276 B, `prv_secular` 840 B and `prv_cbrt` 292 B (7.7 KB of soft-float code), the state 248 B of
`.bss`. **Decision (#105): satellites are emery and gabbro only**; `SATELLITE_PLATFORMS`
leaves out flint, basalt, chalk and diorite. Moving `astro_sgp4_init` (and `prv_cbrt`, used only
there) to the phone was considered: it would save about 4.6 KB, leaving about 5 KB on the watch and
flint at about 2.7 KB free at load, below the 3,168 B heap gate before any element storage, pass
search or UI (#106, #107). It would also split one algorithm between C and JavaScript with a
shared state layout to keep in step. #83 and #30 together free at most about 2.4 KB. The hook's flint run therefore used a stripped build (hook, SGP4 and an empty
window, 17,624 B). Free heap after startup (debug, flint emulator, 7fc0894 to this change): the
debug at-load free heap is 2,892 B to 2,860 B, the startup log reports 1,772 B to 1,740 B, so the
startup allocation is 1,120 B in both. `tools/check_heap.py` (CI, after the release build) fails
when flint's free heap at load, computed from the ELF and cross-checked with the SDK's memory
report, drops below 1,120 B + 2,048 B margin = **3,168 B**, and warns within 1 KB above it
(flint is now 4,592 B above). Time per `astro_sgp4_propagate` call (100 calls per minute tick, ISS
elements, `time_ms`, 1 ms resolution, emulator timing is indicative only): flint 60 to 100 µs
(mean about 76 µs over 5 ticks), emery 70 to 120 µs (mean about 85 µs over 6 ticks). Stack
(`-fstack-usage`, release LTO): `astro_sgp4_propagate` 312 B plus `prv_secular` 88 B and
`astro_sincos` 40 B, `astro_sgp4_init` 304 B; the deepest chain through the hook is
`tick`(16) > `test_sgp4_tick`(304) > `astro_sgp4_propagate`(312) > `prv_secular`(88) >
`astro_sin`(16) > `astro_sincos`(40) > `astro_wrap`(16) = 792 B, with no syscall below
`propagate`. The hook is `noinline` because inlined into `tick` its 304 B frame sat under the
ephemeris reads (`tick` 304 B, ephemeris chain 1,064 B against 776 B now); the ephemeris chains
are otherwise unchanged (776 B from `tick`, 992 B from `main`, flint).

**Phone catalogs (#101): emery and gabbro only.** With the code built for every platform, flint
`.text` grew 53,232 B to 57,632 B (+4,400 B), `.data` 528 B to 808 B and `.bss` 4,016 B to
4,060 B, and free heap at load fell from 7,760 B to 3,036 B (-4,724 B, against the issue's target
of about 1,500 B): the cache about 2.2 KB with 280 B of state, the protocol handler about 0.9 KB,
`catalog.c` 0.7 KB, the app's loading and timer logic about 0.8 KB. That is 132 B under the
3,168 B heap gate, and the debug build did not link on flint (`APP` overflowed by 2,056 B).
**Decision: phone catalogs are built for emery and gabbro only** (`PHONE_CATALOG_PLATFORMS`,
§8.8).

Measured again on the merge with `main` b741fc2 (catalog pack version 3, object type on the
banner; release, LTO, SDK 4.44). The 64 KB platforms carry the phone code only as the shared
`catalog.c` structure and the write-only-on-change fixes in `selection.c` and the filter notice:
free heap at load, `main` alone then with this branch:

| Platform | `main` b741fc2 | with #101 | Change | Debug with #101 |
|---|---:|---:|---:|---:|
| flint | 6,636 B | 6,432 B | -204 B | 1,476 B |
| diorite, basalt | 6,744 B | 6,540 B | -204 B | 1,584 B |
| chalk | 7,104 B | 6,900 B | -204 B | 2,096 B |
| emery | 66,500 B | 61,620 B | -4,880 B | 56,600 B |
| gabbro | 66,588 B | 61,700 B | -4,888 B | 56,808 B |

All six debug builds link. Sections with #101: flint `.text` 54,376 B, `.data` 624 B, `.bss`
4,104 B; emery `.text` 64,432 B, `.data` 872 B, `.bss` 4,148 B; gabbro `.text` 64,312 B, `.data`
872 B, `.bss` 4,188 B. `tools/check_heap.py` passes on flint (3,264 B above the 3,168 B gate;
the object type feature of `main` took 916 B of the 1,120 B drop from the 7,552 B in the table
below). Stack (`-fstack-usage`, release LTO, measured with the code built in): `select_click` to
`resource_load_byte_range` is 352 B on flint and basalt (`select_click`(0) > `cycle_catalog`(24) >
`select_catalog`(72) > `find_object`(120) > `catalog_object`(40) > `read_string`(72) >
`catalog_resource_read`(24)) and 448 B on emery (`select_click`(0) > `cycle_catalog`(16) >
`load_hold_done`(32) > `load_ended`(16) > `open_catalog`(32) > `select_catalog`(56) >
`find_object`(120) > `catalog_object`(48) > `read_string`(64) > `read_blob`(40) >
`catalog_resource_read`(24)), the same as to `load_chunk` because `load_chunk` replaces
`catalog_resource_read` frame for frame. The ephemeris read chain (`__indirect_call`) from
`select_click` is 888 B on flint and 944 B on emery (928 B from `load_hold_done`), and 976 B and
960 B from `main`; the deepest chain overall (Moon apparent place) is 1,064 B from `select_click`
and 1,152 B from `main` on flint, 1,144 B and 1,160 B on emery. The cache reads use one static
128-byte buffer, so no frame grew.

**Truncated, compact ephemeris (issue #116).** Measured against `main` 972b374 (release, LTO,
SDK 4.44). The resource shrinks from 109,120 B to 28,700 B and `app_resources.pbpack` from
133,104 B to 52,684 B on every platform (§8.3). The float32 decoding (`f32()`, `vsop_batch()`,
`__aeabi_f2d`, 66 B) adds 208 B of `.text` on every platform; `.data` and `.bss` are unchanged:

| Platform | `.text` before | after | `.data` | `.bss` | Free heap at load before | after |
|---|---:|---:|---:|---:|---:|---:|
| flint | 53,232 B | 53,440 B | 528 B | 4,016 B | 7,760 B | 7,552 B |
| emery | 58,928 B | 59,136 B | 520 B | 4,008 B | 67,616 B | 67,408 B |
| basalt, diorite | 53,128 B | 53,336 B | 528 B | 4,012 B | 7,868 B | 7,660 B |
| chalk | 52,752 B | 52,960 B | 528 B | 4,020 B | 8,236 B | 8,028 B |
| gabbro | 58,768 B | 58,976 B | 520 B | 4,048 B | 67,736 B | 67,528 B |

`tools/check_heap.py` passes on flint, 4,384 B above the 3,168 B gate. The debug flint build has
2,660 B free at load (2,860 B before). Stack (`-fstack-usage`, release LTO, flint, emery and
basalt): `vsop` 232 B to 224 B (the term loop moved to the `noinline` `vsop_batch`, 48 B, which
runs between reads, not under them; the read buffer stays 96 B), `pluto_heliocentric` 224 B to
208 B (three 28-byte rows in an 84-byte buffer), `minor_elements` 96 B to 72 B; `f32` is a
`noinline` 8 B leaf called between reads (it saves 48 B of `.text` against inlining).
`astro_ephemeris_position` stays 88 B; from it down to `catalog_resource_read` the deepest chain
falls from 608 B to 592 B, and the deepest chain to the read (`__indirect_call`) from 856 B to
840 B from `navigation_pressed` (976 B from `main`); the planet (`vsop`) and Pluto chains now
tie at that depth. The deepest chain overall (Moon
apparent place, 1,016 B on flint, 1,040 B on emery) is unchanged.

**No libm on any platform (issue #120).** `src/c/astro/astro_math.[ch]` is the only home of math
functions; no app source includes `<math.h>`. `astro_sqrt` (fdlibm `e_sqrt.c`, bit by bit, correctly
rounded), `astro_atan2` (fdlibm `e_atan2.c` and `s_atan.c`: the 0.5/1/1.5/∞ breakpoints and the
11-coefficient polynomial; the constants match newlib's `libm.a` bit for bit), `astro_floor`
(exact), `astro_lround` (C99 `lround`; NaN gives 0 and out-of-range results saturate, as the
watch's conversion did) replace newlib's `sqrt`, `atan2`, `atan`, `floor` and `lround`;
`astro_fmin`, `astro_fmax`, `astro_fabs`, `astro_isfinite` and `astro_isnan` are inline built-ins
(C99 NaN rules), so `__fpclassifyd` is gone; and `astro_exp`, `astro_log` and `astro_log10` now
serve emery and gabbro too. With them go `__errno`, `_impure_data`, `_impure_ptr` and `__sf`
(stdio state pulled in by the libm errno wrappers), which were `.data` and `.bss`. `arm-none-eabi-nm`
finds none of `libm.a`'s global symbols, nor those four, in any of the 6 ELFs of the release,
debug and `--test-sgp4` builds. Host tests (`test_math`, both builds): `astro_sqrt` bit-identical
to libm on 2.4·10⁷ random doubles over every exponent and 4·10⁶ squares and their neighbours;
`astro_atan2` within 1 ulp of glibc over random bit patterns and all special cases identical
(sign of zero included), 1.46 ulp at most against `atan2l`; `astro_floor` and `astro_lround`
identical to libm on random bit patterns and exhaustively around every integer and half-integer
of ±2·10⁶ and around powers of two up to 2⁶²; `asin`/`acos` within 4.5·10⁻¹⁶ rad. The end-to-end
comparison is in §7.9. Release, LTO, SDK 4.44, against `main` a3f596b:

| Platform | `.text` before | after | `.data` before | after | `.bss` before | after | Free heap at load before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| flint | 54,376 B | 54,005 B | 624 B | 296 B | 4,104 B | 3,792 B | 6,432 B | 7,443 B |
| basalt, diorite | 54,272 B | 53,901 B | 624 B | 296 B | 4,100 B | 3,788 B | 6,540 B | 7,551 B |
| chalk | 53,904 B | 53,536 B | 624 B | 296 B | 4,108 B | 3,796 B | 6,900 B | 7,908 B |
| emery | 64,432 B | 61,522 B | 872 B | 548 B | 4,148 B | 3,848 B | 61,620 B | 65,154 B |
| gabbro | 64,312 B | 61,405 B | 872 B | 548 B | 4,188 B | 3,888 B | 61,700 B | 65,231 B |

On flint, newlib's `sqrt`, `__ieee754_sqrt`, `atan2`, `__ieee754_atan2`, `atan`, `floor`, `lround`,
`fmin`, `fmax` and `__fpclassifyd` were 2,380 B of `.text` plus 64 B of `atan` tables; `astro_sqrt` (248 B), `astro_atan2`
and its `atan` kernel (424 + 760 B plus 64 B of tables), `astro_floor` (148 B) and `astro_lround`
(168 B) replace them. Emery and gabbro also drop newlib's `exp`/`log`/`log10` (about 2.6 KB).
`tools/check_heap.py` passes on flint, 4,275 B above its gate; the debug flint build has 2,420 B
free at load (1,476 B before). Stack (`pebble-stack` static analysis, release LTO, flint and
emery): the chains to the resource reads are unchanged (to `__indirect_call` 840 B from
`navigation_pressed` and 976 B/960 B from `main`; to `resource_load_byte_range` 352 B/392 B). The
deepest chain overall (Moon apparent place) reads 20 B deeper, 1,036 B on flint and 1,060 B on
emery, only because `astro_wrap` now calls `astro_floor` (20 B) where newlib's `floor` counted as
0 B; no syscall runs below it. Folding the three light-time loops in `ephemeris.c` into one
function was measured and rejected: the chain to `__indirect_call` grew from 840 B to 1,016 B (a
shared frame with the minor-planet elements sits above `vsop`). Folding the two Moon series loops
into one grew `moon_position`, live under the Moon reads, from 280 B to 288 B, so it was also
rejected.

**Code-bloat cleanup, part 2 (issue #120).** Dead code is gone (`UI_ANIMATIONS`,
`STR_ALTITUDE_UNKNOWN`, `catalog_sync_deinit`, `location_altitude_known`, `catalog_is_phone`,
`catalog_short_title`, `catalog_dir_title`, the SDK template leftovers in `wscript`), and shared
code has one home each: `src/c/util/bytes.h` (little-endian readers), `util/timer.h`
(`cancel_timer`), `util/format.[ch]` (fixed-point formatting), `services/persist_keys.h` and the
`LocationError` codes in `location.h`. The UI snapshots shrank (§9.3): `.bss` falls by 480 B on
flint because the three `ScreenState` copies went from 376 + 2 × 664 B to 3 × 416 B and the status
reason is a pointer. Release, LTO, SDK 4.44, against `main` 85e20f8:

| Platform | `.text` before | after | `.data` before | after | `.bss` before | after | Free heap at load before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| flint | 54,005 B | 53,578 B | 296 B | 304 B | 3,792 B | 3,312 B | 7,443 B | 8,342 B |
| basalt, diorite | 53,901 B | 53,474 B | 296 B | 304 B | 3,788 B | 3,308 B | 7,551 B | 8,450 B |
| chalk | 53,536 B | 53,117 B | 296 B | 304 B | 3,796 B | 3,316 B | 7,908 B | 8,799 B |
| emery | 61,522 B | 61,075 B | 548 B | 556 B | 3,848 B | 3,376 B | 65,154 B | 66,065 B |
| gabbro | 61,405 B | 60,982 B | 548 B | 556 B | 3,888 B | 3,416 B | 65,231 B | 66,118 B |

Stack (`pebble-stack` static analysis, release LTO, flint and emery) is unchanged: every chain
to `__indirect_call` and to `resource_load_byte_range` has the same depth as before, and
`canvas_update` stays at 336 B.

**Smaller logs, Solar System cache and screen state (issue #120).** (A) Release builds keep only error logs and
no longer store their text: an error prints `ASTRO_ERROR` (or `ASTRO_ERROR <code>`) after the SDK's
`file.c:line` (§5.5), which removes about 50 message strings. (B) Debug builds pass an empty file
name and line 0, which removes the file-name strings and line arguments. (C) The Solar System cache
is unchanged: lossy entries failed §7.9, and a flag repack (48 B) was not kept. (D) The label, azimuth and elevation move into the main-screen side of the
`ScreenState` union (§9.3): each of the three buffers shrinks from 416 B to 288 B (`.bss` −384 B),
and `update_display` grows by 48 B. Release, LTO, SDK 4.44, against `main` 10574ce
(text/data/bss; free heap at load after each step):

| Platform | Before | After (A, B, D) | Free heap before | A + B | + C (not kept) | Final (A, B, D) |
|---|---:|---:|---:|---:|---:|---:|
| flint | 53,578/304/3,312 B | 50,911/304/2,928 B | 8,342 B | 11,105 B | 11,153 B | 11,393 B |
| basalt, diorite | 53,474/304/3,308 B | 50,807/304/2,924 B | 8,450 B | 11,213 B | 11,261 B | 11,501 B |
| chalk | 53,117/304/3,316 B | 50,442/304/2,932 B | 8,799 B | 11,562 B | 11,610 B | 11,858 B |
| emery | 61,075/556/3,376 B | 58,345/556/2,992 B | 66,065 B | 68,875 B | 68,915 B | 69,179 B |
| gabbro | 60,982/556/3,416 B | 58,244/556/3,032 B | 66,118 B | 68,928 B | 68,968 B | 69,240 B |

Debug (non-LTO), free heap at load, before → final: flint 3,160 → 3,584 B; basalt and diorite
3,268 → 3,692 B; chalk 3,748 → 4,172 B; emery 60,912 → 61,360 B; gabbro 61,072 → 61,536 B.
B saves only 64–96 B of `.text`: each call still passes a file-name pointer and a line number, now
to one shared empty string and 0. Stack (`pebble-stack` static analysis, release LTO, flint and
emery) is unchanged from 10574ce: 840 B to `__indirect_call`, 352/392 B to
`resource_load_byte_range`, deepest chain 1,036/1,060 B; `canvas_update` falls to 272 B.

**Satellite elements (issue #106).** Measured against `main` a3f596b, before the libm removal (#120) (release, LTO, SDK 4.44):

| Platform | `.text` before | `.text` after | `.data` + `.bss` before | `.data` + `.bss` after |
|---|---:|---:|---:|---:|
| emery | 64,432 B | 64,752 B (+320 B) | 5,020 B | 5,016 B |
| gabbro | 64,312 B | 64,624 B (+312 B) | 5,060 B | 5,056 B |
| flint | 54,376 B | 54,424 B (+48 B) | 4,728 B | 4,728 B |

The debug build on emery grows from 69,120 B to 79,472 B of `.text` (+10,352 B: SGP4 and the
stub) and `.bss` by 256 B (the 248 B state); flint debug grows by 208 B of `.text` (the l10n
label and the shared catalog changes only). The satellite code is compiled out on flint: only the
l10n label (+14 B) and the blob-0-only freshness change remain. Stack (static frames, emery,
`-fstack-usage`): `catalog_satellite_elements` 64 B, `catalog_extra_read` 48 B and
`catalog_satellite_decode` 48 B (release does not call them yet); `elements_hold_done` 16 to
24 B and the request path 100 B down to `resource_load_byte_range`. The debug stub path from the
timer is `elements_hold_done` 24 + `debug_log_satellite` 288 + `debug_satellite_apparent` 160 +
`astro_sgp4_propagate` 320 = 792 B of app frames (plus OS), not under a resource read; through
`catalog_satellite_elements` and the persist read it is about 660 B. The release deepest chain
(`deferred_step` to `resource_load_byte_range`, 416 B) is unchanged.

**Favorites (#7).** The issue's budget was about 1 to 1.5 KB on flint; the list code
(`favorites.c`), the per-object provider in `catalog.c`, the coordinator's long-press, empty
state and message handling, and the settings key cost **about 3.4 KB** on flint (release). The
first version cost 3.6 KB and left 2,844 B of free heap at load, under the
3,168 B gate, until #120 (above) freed about 5 KB. Measured on the Favorites branch merged with
`main` f0861b4, and again merged with `main` 6ac1fb8 (satellite elements, #106) (release, LTO,
SDK 4.44):

| | `main` f0861b4 | with Favorites | `main` 6ac1fb8 | with Favorites | Gate |
|---|---:|---:|---:|---:|---:|
| flint release, free heap at load | 11,393 B | 7,839 B | 11,259 B | 7,697 B | 3,168 B |
| flint debug (LTO), free heap at load | | about 3,040 B | | 2,868 B | none |

The debug build of every 64 KB platform now uses `-flto -fno-fat-lto-objects` (`wscript`,
`LOW_MEMORY_PLATFORMS`), as release builds do, because the non-LTO debug build no longer fits
with Favorites; emery and gabbro debug stay non-LTO. The Favorites state is 264 B of entries and
a 64 B change buffer on flint (`.bss`), plus the scratch `Catalog` for the source catalog; the
stored lists are compared by checksum, so no function holds a stored-list buffer on the stack.

Stack (`pebble-stack` static analysis, release LTO, flint and emery). The deepest chain that reaches a
resource read, `resource_load_byte_range`, was 528 B on emery on `main`; reading an object
through Favorites (`favorites_object` to `catalog_open` and `catalog_object`) adds 72 to 80 B to
it. The deepest chain overall is unchanged or shallower than before Favorites: 1,140 B on flint.
`favorites.c` has no stack buffer over 4 bytes (the entries and changes are static).
