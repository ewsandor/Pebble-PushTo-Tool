[Design index](../DESIGN.md)

# 2. Requirements

Status: ✅ implemented, ⚠️ implemented with a limitation or partial deviation, 🔮 future.
Where the implementation differs from the approved intent, the Status column records the difference.

## 2.1 Platform

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| PLT-1 | Support Pebble Time 2 (**emery**), Pebble 2 Duo (**flint**) and Pebble Round 2 (**gabbro**) | ✅ | §9 |
| PLT-2 | Gabbro may reduce secondary fields, but always shows Az/Alt | ✅ | §9.4 |
| PLT-3 | Older models are best effort and must not impact the required models | ⚠️ basalt, chalk and diorite supported; aplite not supported | §3.2 |
| PLT-4 | Watchapp written in C | ✅ | §5 |

## 2.2 Astronomy Core

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| AST-1 | All calculations run on the watch, with no phone round-trips | ✅ | §7 |
| AST-2 | Meeus algorithms preferred; references cited in the code and in this document | ✅ | §7, §16 |
| AST-3 | Use hardware acceleration and SDK lookup tables where appropriate | ⚠️ neither is usable: the SDK ABI is soft-float, and the SDK trig lookups are not accurate enough | §3.1 |
| AST-4 | Flag hardware limitations early | ✅ | §3 |
| AST-5 | Algorithm complexity matches the display resolution (0.01°) | ✅ | §7.9 |
| AST-6 | Astronomy core reusable as a library | ✅ portable C99, no `pebble.h` | §5.3 |
| AST-7 | Support minor-planet positions through 2036 using a precomputed element table; default spacing is 60 days and configurable at build time | ✅ | §7.5 |
| AST-8 | Apply atmospheric refraction by default; use elevation-derived pressure and standard temperature unless an unexpired local weather reading is enabled | ✅ | §7.7 |

## 2.3 Catalogs

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| CAT-1 | Use reliable public data, prefer institutional sources, minimize sources where practical, and use community sources only when institutional data is unavailable; credit all sources | ✅ | §13 |
| CAT-2 | **Solar System**: the Sun first, then the major planets by distance (the Moon takes Earth's place; Pluto counts as major), then the minor planets by distance | ✅ | §8.5 |
| CAT-3 | **Brightest Stars**: the 100 brightest stars, brightest first | ✅ | §8.5 |
| CAT-4 | **Messier**: the 110 objects, in order M1…M110 | ✅ | §8.5 |
| CAT-5 | **IAU Constellations**: the centers of all 88 | ✅ | §8.5 |
| CAT-9 | **RASC Finest NGC**: the 110-object visual observing list | ✅ | §8.5 |
| CAT-10 | **Caldwell**: the 109 objects of Moore's list, hidden by default (selectable in settings) | ✅ | §8.5 |
| CAT-6 | Catalogs stored on the watch if they fit | ✅ packed on watch; 18,781-byte catalog pack | §8.3 |
| CAT-7 | Extendable: a catalog file plus a registration step | ✅ CSV + one line in `catalogs.json` | §8.2 |
| CAT-8 | Custom lists: up to four user lists of known and own objects, pasted or loaded in the phone settings (emery and gabbro; favorites: §8.9) | ✅ | §8.8, §10.1 |

## 2.4 Display

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| DSP-1 | Az/Alt in a large, high-contrast font in the center of the screen | ✅ | §9 |
| DSP-2 | Degrees with at least 0.1° resolution; finer resolution optional where it fits and is accurate | ✅ 0.1° or 0.01° | §9.6 |
| DSP-3 | Az/Alt is always displayed | ✅ | §9 |
| DSP-4 | An error placeholder is shown when the value is unknown | ✅ `---.-°` | §9.7 |
| DSP-5 | Configurable secondary fields: local time, object ID/name, only the next rise or set, magnitude and optional local temperature | ✅ abbreviated or omitted on smaller screens | §9 |
| DSP-6 | Refresh rate derived from the displayed precision and the object's apparent motion (1 s to 1 min); no user setting | ✅ | §6.2 |
| DSP-7 | Measure azimuth clockwise from true North (0°) through East (90°) | ✅ | §1, §7.6 |
| DSP-8 | Format local and rise/set times using the watch's 12/24-hour setting | ✅ | §9.6 |

## 2.5 Location and Time

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| LOC-1 | Observer position from the phone's GPS through standard Pebble mechanisms | ✅ PebbleKit JS geolocation with the `Location` permission | §3.5, §6.4 |
| LOC-2 | Position refreshed at launch and every hour | ✅ | §6.4 |
| LOC-3 | A standard Pebble icon shows when time or position is unknown | ✅ PebbleOS and Rebble icons | §9.7 |
| LOC-4 | Manual location overrides GPS; off by default; defaults to Greenwich; latitude, longitude and elevation are editable, with a "Use last phone GPS fix" control | ✅ | §10.1 |
| LOC-5 | Provide a map/pin picker for manual location if practical | ⚠️ not provided; manual coordinates are available through LOC-4 | §3.5 |
| LOC-6 | Long-press Down forces a GPS refresh (on a satellite it also refreshes its orbital elements, §8.8) | ✅ | §9.9 |
| LOC-7 | Keep using the persisted location fix until a fresh fix arrives | ✅ | §6.5 |
| LOC-8 | When local weather is enabled, use the weather location for the observer (the current location, else a saved location within 50 km), honor the plugin's `validUntilMs` or expire the reading after 3 h if absent; resubscribe at each GPS refresh | ✅ | §3.5, §7.7 |
| TIM-1 | Use the watch clock, synchronized by the Pebble mobile app, as observer time | ✅ | §3.4 |

## 2.6 UX

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| UX-1 | Single purpose, no clutter | ✅ | §9 |
| UX-2 | Black on white by default, with an invert option | ✅ | §9.8 |
| UX-3 | Use Pebble system fonts only; display Az/Alt in the largest practical, readable font | ✅ per-platform LECO font ladder | §9.5 |
| UX-4 | Red backlight by default where supported (configurable) | ⚠️ emery only (white LED on other models) | §3.3 |
| UX-5 | Option to dim the backlight | 🔮 future; no SDK brightness control | §3.3, §15 |
| UX-6 | Down = next object, Up = previous object, Select = next catalog | ✅ | §9.9 |
| UX-7 | On a change of object or catalog, briefly show the catalog title and the selected object's ID and name in large text (can be turned off) | ✅ | §9.3 |
| UX-8 | Filters set on the phone: minimum altitude and limiting magnitude | ✅ | §8.6 |
| UX-9 | Configure the app in the Pebble mobile app, with an "Advanced" section | ⚠️ implemented with Clay and an explicit Save action, not a bundled `configPage` | §3.5, §10.1 |
| UX-10 | en_US by default; use a localization mechanism | ⚠️ English string lookup exists; SDK locale-framework integration and additional locales are not implemented | §11 |
| UX-11 | Long-press Select toggles a configurable timed flashlight (1, 2, 5 or 10 min; default 5 min). Enabled by default on emery, disabled elsewhere | ✅ white light on non-emery models | §6.8, §9.9 |

## 2.7 Non-functional (in priority order)

| ID | Requirement | How it is addressed |
|---|---|---|
| NFR-1 | Stable | Host unit tests for the astronomy core; bounded resource reads; no dynamic allocation in hot paths; versioned persisted structs |
| NFR-2 | Maintainable, extendable and modular | Separate UI, services, catalog, ephemeris and portable astronomy modules; orchestration remains in `src/c/pebble_pushto_tool.c` |
| NFR-3 | Human-readable code | Descriptive names; `prv_`/`s_` naming conventions; Doxygen headers cover the astronomy core |
| NFR-4 | Well documented | This document, header documentation, README and CREDITS |
| NFR-5 | Minimal | No background worker, timeline or AppGlance; Clay is used for the configuration UI |
| NFR-6 | Use standard Pebble infrastructure | AppMessage, PebbleKit JS geolocation, persistent storage and Light API |
| NFR-7 | Dependencies listed | §13 |
| NFR-8 | Open source | MIT-licensed application code with source acknowledgements in the app and repository |
