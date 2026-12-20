[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.6 Filters (UX-8)

* **Minimum elevation** (default **On, 0° = the horizon**, range −10°…+60°) and **minimum
  brightness, i.e. faintest magnitude** (default **Off**, range −2…+15).
* Because the elevation filter is on by default, it is the first item on the settings page.
  At any configured elevation threshold, the first successful search after installation that
  skips an object for elevation shows "Some catalog objects were filtered. Adjust filters in the
  Pebble app." followed by "Scroll to continue."
  The notice remains until the user scrolls up or down, revealing the selected object without
  advancing again. Acknowledgement is saved across app
  launches; if the app exits before acknowledgement, the notice reappears on launch.
* Filters apply only **while cycling**. The currently selected object is never hidden or switched
  automatically while the user is looking at it.
* Objects without a magnitude (constellations) always pass the magnitude filter.
* In a catalog with the `BYPASS_FILTERS` flag (§8.3) neither filter applies, and no filter notice
  or banner is shown while cycling it. It is meant for objects the user chose on purpose
  (Favorites) and for satellites, which are usually below the horizon. Favorites is
  the one built-in catalog that sets it (§8.9), and the phone's satellite catalog sets it too
  (§8.8); the Advanced setting "Apply filters to Favorites" (`CFG_FILTER_LISTS`, default
  off) makes the watch ignore the flag for Favorites, so the filters apply there as in any other
  catalog. The setting concerns Favorites only: satellites and a future catalog with the flag (a
  custom list, #8) keep skipping the filters unless the code asks for it too. The emulator case
  `ui-filter-bypass` sets it on a loaded catalog through
  the `TEST_CATALOG_FLAGS` test message (§10.2).
* If the location is unknown, the elevation filter cannot be evaluated, so it is ignored and a
  banner says so.
* The search wraps around the catalog at most once. If nothing matches, the app shows a "No objects
  match filters" banner and keeps the current selection.
* Search time depends on how many candidates the filters reject and which positions need computing.
  The coordinator logs search duration; the emulator checks are not a physical-watch performance
  guarantee.
