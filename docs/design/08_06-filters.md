[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.6 Filters (UX-8)

* **Minimum elevation** (default **On, 0° = the horizon**, range −10°…+60°) and **minimum
  brightness, i.e. limiting magnitude** (default **Off**, range −2…+15).
* The elevation filter is on by default, so it is the first item on the settings page.
  At any configured elevation threshold, the first successful search after installation that
  skips an object for elevation shows "Some catalog objects were filtered. Adjust filters in the
  Pebble app." followed by "Scroll to continue."
  The notice stays until the user scrolls up or down, which reveals the selected object without
  advancing again. Acknowledgement is saved across launches; if the app exits first, the notice
  reappears on launch.
* Filters apply only **while cycling**. The currently selected object is never hidden or switched
  automatically while the user is looking at it.
* Objects without a magnitude (constellations) always pass the magnitude filter.
* In a catalog with the `BYPASS_FILTERS` flag (§8.3) neither filter applies, and no filter notice
  or banner is shown while cycling it. The flag is for objects the user chose on purpose
  (Favorites, §8.9) and for satellites (§8.8), which are usually below the horizon. The Advanced
  setting "Apply filters to Favorites" (`CFG_FILTER_LISTS`, default off) makes the watch ignore
  the flag for Favorites, so the filters apply there as in any other catalog. It concerns
  Favorites only: satellites and any future catalog with the flag keep skipping the filters. The
  emulator case `ui-filter-bypass` sets the flag on a loaded catalog through the
  `TEST_CATALOG_FLAGS` test message (§10.2).
* If the location is unknown, the elevation filter cannot be evaluated, so it is ignored and a
  banner says so.
* The search wraps around the catalog at most once. If nothing matches, the app shows a "No objects
  match filters" banner and keeps the current selection.
* Search time depends on how many candidates the filters reject and which positions need computing.
  The coordinator logs the search duration. Emulator timings do not guarantee watch performance.
