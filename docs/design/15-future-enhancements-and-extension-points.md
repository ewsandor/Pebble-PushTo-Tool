[Design index](../DESIGN.md)

# 15. Future Enhancements and Extension Points

| Enhancement | Work needed |
|---|---|
| Equatorial and other coordinate displays | Expose the relevant computed coordinates through the app state, then add a display mode and settings. |
| Custom catalogs (CSV/JSON import) | Build-time CSV catalogs are supported; user import needs a file-selection/transfer flow, validation, storage, and a way to register imported catalogs on the watch. |
| Observation plans, custom lists | Reuse the reference format and `favorites_object()` resolution of Favorites (§8.9) for list rows that refer to built-in objects; there is no virtual-catalog API. |
| Dynamic catalogs / current minor-planet elements | Add a companion data-fetch and transfer flow, with explicit cache and offline behavior. Built-in calculations run on the watch and fetch no positions. |
| Artificial satellites (TLE) | Implemented (SGP4 and SDP4 §7.11, element transfer §8.3 and §8.8, pass search §7.12, display §9.6). No further work planned. |
| More localizations | Expand the English string table and translate the Clay settings content; there are no locale-specific catalog strings. |
| Physical performance and power measurements | Measure the soft-float astronomy and rise/set paths, memory headroom, battery use and long-running display behavior on supported hardware. |
| More display or input options | Extend the existing platform-specific canvas layout and Pebble button handling; no abstract controller action layer exists. |
