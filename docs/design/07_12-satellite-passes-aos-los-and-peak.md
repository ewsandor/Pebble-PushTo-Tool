[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.12 Satellite passes: AOS, LOS and peak (issue #107)

`src/c/astro/passes.[ch]` (emery and gabbro, `ASTRO_SATELLITES`) finds the next acquisition (AOS) and
loss (LOS) of signal of the selected satellite and the time and elevation of the pass's maximum, and `pebble_pushto_tool.c` shows them in the footer
(§9.4, §9.6). No Pebble headers; tested on the host (`test/astro/test_passes.c`).

* **Elevation.** The SGP4 position (TEME, km) is rotated about the z axis by GMST (Meeus ch. 12,
  the polar motion and the equation of the equinoxes are far below 1 s of pass time) into the Earth
  fixed frame and compared with the observer on the `astro.c` ellipsoid (a = 6378.14 km, b/a =
  0.99664719): the sine of the elevation is `(r_sat - r_obs) . up / |r_sat - r_obs|`. The horizon
  is the geometric 0 degrees (no refraction, no site horizon), the usual AOS/LOS definition and
  the one Skyfield's `find_events(altitude_degrees=0)` uses. The search works on the sine, so no
  trigonometry is needed per sample.
* **Resumable.** `astro_pass_begin(search, sgp4, elements, age_limit_days, observer, start_jd_utc)`
  and `astro_pass_step(search, max_evaluations)` (true when done). The state is one
  `AstroPassSearch` (about 330 B) that points at the static `AstroSgp4State`; there is no heap
  allocation. A step makes at least one evaluation, so the caller bounds the work per timer slice.
  Phases: scan, peak refinement, AOS bisection, LOS scan, LOS bisection, top (the maximum).
* **Steps.** Samples are 60 s apart while the elevation is above -15 degrees. Below that the step
  grows with the depth, 4 s per degree (continuous with 60 s at 15 degrees) capped at 600 s,
  because a satellite cannot climb faster than about 0.25 degrees per second at the horizon
  (and its elevation changes more slowly the lower it is). A local maximum of three samples above
  -2 degrees is refined by a golden-section search (2 start points and 5 shrink steps) for a peak
  above the horizon, which is how a short pass that falls between two 60 s samples is still found.
  The AOS and LOS brackets are the sample interval ends (always below the horizon) and are bisected
  to at most 1 s; the reported time is the middle of the last bracket. The LOS of a pass that is
  already in progress is found by a 60 s scan. Missed-pass limit: by construction and by a Python
  prototype with random sites and synthetic orbits (ISS-like and high-eccentricity, 48 h each), no
  pass with a peak of 0.5 degrees or more is missed; passes that peak lower than 0.5 degrees may be
  (the prototype without the peak refinement missed 8 at below 0.5 degrees, none above). The
  reference test requires every pass of 0.5 degrees or more to be found.
* **Result.** `AstroPass`: `ABOVE` (LOS only: the satellite is above the horizon now), `NEXT` (AOS
  and LOS), `NONE` (no pass in the window), `NEVER_RISES` or `GEOSYNCHRONOUS` (below), plus the
  window length searched.
  `FAILED` marks propagation errors (decayed or invalid elements). `ABOVE` and `NEXT` also carry
  `peak_jd_utc` and `max_elevation` (radians, geometric) and `peak_passed` (see **Peak**).
* **Peak.** Once the LOS is bisected, the `top` phase runs a golden-section search for the
  maximum elevation on [AOS, LOS] (for `ABOVE`: [start, LOS]); the elevation over one pass has a
  single maximum, so the method is valid. It narrows the interval to 0.1 s
  (`TOP_RESOLUTION_S`) and reports the higher of the last two points: 20 to 21 evaluations
  for the passes of the reference (2 start points, then 0.618 per step from 600 s down to 0.1 s;
  about 26 for a pass of 6 h),
  in the same slices as the rest (resumable, with the same state: the golden-section fields of
  the peak refinement are reused, one more phase and no new fields beyond the result). The
  interval is that narrow because a pass near the zenith has a sharp top (about 1 degree of
  elevation per second), where a 2 s bracket would put the maximum elevation off by degrees,
  while the flat top of a low pass costs nothing. A pass under way whose maximum is at the start
  of the search (already descending: the best point is within `TOP_AT_START_S` = 2 s of it) sets
  `peak_passed`: its true maximum is behind and a cheap search cannot recover it, so the footer
  shows no maximum and there is no peak alert. A pass under way with the peak ahead is reported
  as for `NEXT`. Against Skyfield's culmination (same elements, 264 culminations of the 2 x 3 x
  48 h reference, `test_passes`): the worst difference is 0.11 s in time and 0.0008 degrees in
  elevation (the tolerances are 2 s and 0.01 degrees, the display's resolution). Skyfield's
  altitude here is geometric (no refraction: `altaz()` without a temperature and pressure), so
  the frames are compared as they are for the AOS and LOS: Skyfield's nutation and polar motion
  against the watch's GMST-only rotation (below 0.002 degrees, §7.11) and WGS84 against the Meeus
  ellipsoid are inside the difference measured. The reference file gained a `peak_t_s` column
  (the culmination event's time); it was regenerated with the pinned packages and the other
  columns are unchanged.
* **Window.** 48 h (`ASTRO_PASS_WINDOW_DAYS`) from the start, cut at the element age limit (§7.9,
  `epoch + limit`) so no time is predicted from elements that are too old; the cut length is
  reported (`window_days`) and printed in the footer text for `NONE` ("No pass within the next 30h").
  A pass that straddles the window end gets its LOS beyond the end. A full empty 48 h search
  takes about 1,280 evaluations (each is one SGP4 propagation plus the rotation, about 130 us on
  the emery emulator); a pass is usually found in 25 to 160 (the peak adds 20 to 21 of them).
* **Never rises.** Before searching, `astro_pass_latitude_limit()` compares the observer's latitude
  with the highest latitude from which the orbit can be seen: inclination i' (folded to at most 90
  degrees, retrograde `180 - i`) plus `acos(support / r_apogee)` plus a 0.25 degree margin, where
  `support = a * sqrt(cos^2(lat) + (b/a)^2 sin^2(lat))` and the apogee radius comes from the Kozai
  mean motion (`a = (mu/n^2)^(1/3)`, via `exp`/`log` because libm is not linked) and the
  eccentricity. The margin makes the check conservative, so a "Never rises" is always right and a
  satellite near the limit is searched (and reports `NONE`): the Hubble Space Telescope (28.5
  degrees, 540 km) reaches about 50.05 degrees north, the limit is 50.3.
* **Geosynchronous orbits (#125).** A geosynchronous-class orbit (0.9 to 1.1 rev/day and
  e < 0.1, `astro_sat_is_geosynchronous`; geostationary and inclined) rises and sets, or not, on
  a one-day cycle that the 48 h scan would walk through with 1,300 evaluations to say nothing.
  After the latitude check (which still ends the search with `NEVER_RISES` for the high
  latitudes the orbit cannot reach, 81.3 degrees plus the inclination), `astro_pass_begin` starts
  a `GEO` phase that `astro_pass_step` resumes like any other: 24 elevation samples evenly over one
  sidereal day (1436.07 min, `ASTRO_PASS_GEO_PERIOD_S`) from the start, counted as evaluations. If
  every sample is above +0.5 degrees the result is `GEOSYNCHRONOUS`; if every sample is below
  -0.5 degrees it is `NEVER_RISES` (a site more than 81.3 degrees of longitude from a
  geostationary satellite, say, but inside the latitude limit); otherwise the normal search
  continues from the start, so an inclined geosynchronous orbit that crosses the horizon (or comes
  within 0.5 degrees of it) gets a real AOS and LOS. The 0.5 degree margin covers the sampling: the
  samples are 15 degrees of orbital phase apart, so one is at most 7.5 degrees (pi / 24) of phase
  from the extremum, and with an elevation swing of A degrees over a day it misses the extremum by
  at most `A (1 - cos(pi / 24))`, which is below 0.1 degree for A of up to 10 degrees (an
  inclination of up to about 10 degrees). `GEOSYNCHRONOUS` and the sampled `NEVER_RISES` give no
  pass alerts, and are not repeated every 10 minutes like the other results (the answer does not
  change with the clock). One residual case: an orbit that stays above the horizon but comes within
  0.5 degrees of it has no LOS to find, so the normal search runs to its limit (the window plus
  6 h, about 3,265 evaluations) and ends `FAILED` (no footer text). Other deep-space orbits (GPS
  at 12 h, Molniya) take the normal search; the cost per evaluation is in §12.1.
* **Accuracy against Skyfield.** `tools/generate_satellite_reference.py --passes-output` writes
  `test/astro/data/satellites/skyfield_passes_2026-12-12.csv`: Skyfield AOS, LOS and peak times
  for the ISS and Hubble over 48 h from the reference epoch at Kitt Peak, Greenwich and Sydney
  (same elements and the same SGP4 as the app, so only the pass logic is compared). In both
  builds `test_passes` finds all 128 events of passes peaking at 0.5 degrees or higher, with no
  extras, the worst difference being 0.56 s (the tolerance is 2 s), with slices of 1, 7, 49 and 343
  evaluations (resumability), and Hubble at Greenwich is `NEVER_RISES`. A mutation that uses
  400 s steps without the peak refinement makes it fail.
* **Coordinator.** The search runs from `pebble_pushto_tool.c` in timer slices of 150 evaluations
  (`PASS_EVALUATIONS_PER_SLICE`, 13 to 14 ms each on the emery emulator (19 to 23 ms in the first
  measurement); slices of 40 for a deep-space orbit, `PASS_EVALUATIONS_PER_SLICE_DEEP`, see
  §12.1; a full search is nine slices and 1,284 evaluations, with a 1 ms gap between them so buttons and animations are
  served). The first slice waits 300 ms after the selection. It is deferred while a transition or
  a banner covers the screen (the same rule as the rise/set sampling, §12.1), and restarted when
  the object, the location, the element record or the settings change. The footer follows the
  `show_event` setting, and there is no search while the elements are missing, loading or too old
  (§9.7). A `GEOSYNCHRONOUS` result shows "Geosynchronous" in the footer (by analogy with "Circumpolar"
  for a fixed object: it does not rise or set, for another reason), `NEVER_RISES` shows "Never rises". The result is kept
  while the same orbit is shown: at AOS the footer changes to the stored LOS without a new search,
  at LOS a new search starts, and the search is repeated every 10 minutes (new elements, a drifted
  location) and at the end of the window of a `NONE` result. A running search never replaces the
  shown result until it finishes, except after LOS. Static `s_pass_*` state in the coordinator is
  about 340 B.
* **Pass alerts.** With the "Pass alerts" setting (`CFG_PASS_ALERTS`, default on) the watch vibrates
  when the AOS countdown of the shown pass crosses 5 minutes and 1 minute (`vibes_short_pulse`)
  and at the AOS (`vibes_long_pulse`); nothing at LOS. `pass_alert_poll` in the coordinator runs at
  every refresh and minute tick. It tracks the pass only while the satellite is on the main screen:
  the main window is the app's top window (`ui_main_window_is_top`; a banner over it does not
  count), the current catalog is the satellite catalog, the pass result is valid and of kind `NEXT`
  (so it is the pass searched for the shown object: a new object, location or setting calls
  `pass_cancel`, which drops the tracking) and `show_event` is on. Otherwise the tracking is reset.
  The decision is `pass_alert_check` (`util/pass_alert.[ch]`, no Pebble headers, tested by
  `test/astro/test_pass_alert.c`): it keeps the clock and AOS of the previous check and fires a
  threshold only when the remaining time to the AOS went from above it to at or below it between
  two checks 1 to 3 s apart (`PASS_ALERT_MAX_GAP_S`) of the same pass (AOS within 30 s), once per
  pass. So opening the app, selecting the satellite, a new search or a clock set (forward, backward
  or by a few seconds, which also breaks the 1 to 3 s gap) never gives a catch-up vibration, and a
  check that comes late (more than 3 s after the last) misses the alert rather than firing it late.
  **Peak alert.** A fourth alert, at the peak of the pass (`peak_jd_utc`): a double pulse of 80,
  120 and 80 ms (`vibes_enqueue_custom_pattern`, on, off, on), subtler than the AOS pulses. It
  follows the same rules (the shown satellite only, a crossing between two checks 1 to 3 s apart,
  once per pass, the setting, Quiet Time) and is independent of the AOS alerts: the tracking also
  runs for a pass found under way (`ABOVE`, which has no AOS) whose peak is ahead, so a satellite
  selected after its AOS and before its peak still alerts at the peak, and nothing runs for a pass
  whose peak is behind. `pass_alert_check` takes the AOS and the peak as optional times
  (`NULL`: none); the peak names the pass when both checks have one (within 30 s), so the repeated
  search, which finds a pass under way as `ABOVE` with the same peak, keeps the alerts already
  given; otherwise the AOS does. The result is `PASS_ALERT_PEAK` (the debug log says "Pass alert:
  peak"). While the peak is less than an hour ahead the refresh runs every second
  (`pass_change_ms`), also when the LOS countdown shown is `h:mm` (a pass over an hour long), so a
  crossing is seen within a second; in the usual case the LOS countdown is `m:ss` and does it
  already.
  Quiet Time (`quiet_time_is_active()`, SDK 4.44) and the setting off suppress the vibration; the
  crossing is still consumed and the debug build logs "Pass alert %d s skipped". No extra timer:
  inside the last hour the footer's refresh (`pass_change_ms`) already wakes at every second
  boundary, and the three thresholds are all inside that hour, so an alert is at most about 1 s
  late (the clock is whole seconds: it fires at the first second at or after the threshold). Only
  emery and gabbro compile it; the setting is stored on every platform and ignored elsewhere.
