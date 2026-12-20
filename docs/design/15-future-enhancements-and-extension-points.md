[Design index](../DESIGN.md)

# 15. Future Enhancements and Extension Points

| Enhancement | Work needed |
|---|---|
| Equatorial and other coordinate displays | Expose the relevant computed coordinates through the app state, then add a display mode and settings. |
| Custom catalogs (CSV/JSON import) | Build-time CSV catalogs are supported now; user import needs a file-selection/transfer flow, validation, storage, and a way to register imported catalogs on the watch. |
| Observation plans, custom lists | Reuse the reference format and `favorites_object()` resolution of Favorites (§8.9) for list rows that refer to built-in objects; no virtual-catalog API exists today. |
| Dynamic catalogs / current minor-planet elements | Add a companion data-fetch and transfer flow, with explicit cache and offline behavior. Current built-in calculations are on-watch and do not fetch positions. |
| Artificial satellites (TLE) | SGP4 (§7.11, #105), the transfer of CelesTrak elements to the watch (§8.3, §8.8, #106) and the display (#107 part 1: positions in release builds, the element-age error, the age limit, element states) are done; deep-space orbits (SDP4, the deep error envelope and the geosynchronous footer, #125) are done; the next-pass search and the AOS/LOS footer (§7.12, §9.6, #107 part 2) are done. |
| More localizations | Expand the English string table and translate the Clay settings content; no locale-specific catalog strings exist yet. |
| Physical performance and power measurements | Profile the soft-float astronomy and rise/set paths, memory headroom, battery use and long-running display behavior on supported hardware. |
| More display or input options | Extend the existing platform-specific canvas layout and Pebble button handling; no abstract controller action layer exists. |
