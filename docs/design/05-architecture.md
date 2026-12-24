[Design index](../DESIGN.md)

# 5. Architecture

## 5.1 System context

```mermaid
flowchart LR
    subgraph Sources["Committed build inputs"]
        CATCSV[("catalogs/*.csv<br/>catalogs.json")]
        EPHCSV[("VSOP87D, Meeus<br/>and Horizons data")]
        TOOLS["tools/build_catalogs.py<br/>tools/build_ephemeris.py"]
        CATCSV --> TOOLS
        EPHCSV --> TOOLS
    end
    subgraph Phone["Phone - Pebble mobile app"]
        GPS[("Phone geolocation")]
        PKJS["PebbleKit JS<br/>src/pkjs/index.js"]
        CLAY["Clay layout<br/>src/pkjs/config.js"]
        LS[("localStorage")]
        WEATHER[("Optional weather plugin")]
        GPS --> PKJS
        CLAY -->|"Save response"| PKJS
        PKJS --- LS
        WEATHER --> PKJS
    end
    subgraph Watch["Pebble watch - C app"]
        APP["src/c/pebble_pushto_tool.c<br/>application coordinator"]
        UI["UI: main_window.c"]
        SERVICES["Services: settings, location, l10n"]
        CATALOG["catalog.c<br/>on-demand resource reads"]
        ASTRO["Portable C astronomy<br/>astro.c, events.c, ephemeris.c"]
        RES[("Catalog and ephemeris<br/>resource packs; icons")]
        PST[("Persistent settings,<br/>location and selections")]
        RTC[("Watch clock, UTC")]
        APP --> UI
        APP --> SERVICES
        APP --> CATALOG
        APP --> ASTRO
        CATALOG --> RES
        ASTRO --> RES
        APP --- PST
        RTC --> APP
    end
    TOOLS -->|"generated packs"| RES
    PKJS <-->|"AppMessage over Bluetooth"| APP
    DATA[("Public source data")] -.->|"curated inputs committed to repository"| EPHCSV
```

## 5.2 Watch module architecture (layered)

The app has distinct UI, service, catalog and astronomy modules. `src/c/pebble_pushto_tool.c`
coordinates app state, navigation, timers, calculations and service callbacks; it is the only
controller, and layout, banners, resource reading and catalog providers sit inside the UI and
catalog modules. The astronomy files are portable C and do not include `pebble.h`. Modules
that depend on neither (`src/c/util/`) are shared headers and helpers.

```
┌───────────────────────────────────────────────────────────────────┐
│ APPLICATION COORDINATION   src/c/pebble_pushto_tool.c              │
│ state · navigation · tick/event/location callbacks · timers         │
├───────────────────────────────────────────────────────────────────┤
│ UI                         src/c/ui/main_window.c                   │
│ custom canvas · layouts · banners                                   │
├───────────────────────────────────────────────────────────────────┤
│ SERVICES                   src/c/services/                          │
│ settings · location · selection · visibility · English strings     │
├───────────────────────────────────────────────────────────────────┤
│ CATALOG                    src/c/catalog/                           │
│ catalog pack decoding · record dispatch · phone catalogs · favorites│
├───────────────────────────────────────────────────────────────────┤
│ ASTRONOMY                  src/c/astro/                             │
│ coordinates · ephemeris · events · refraction · rise/set · SGP4      │
│ portable C; no Pebble headers                                        │
└───────────────────────────────────────────────────────────────────┘
                      │ resource reads
                      ▼
             catalogs.bin / ephemeris.bin
```

The watch coordinator depends directly on the modules it orchestrates:

| From | Uses |
|---|---|
| `src/c/pebble_pushto_tool.c` | `main_window`, services, catalog API, astronomy API, `util/`, Pebble timer/messaging/backlight APIs |
| `ui/main_window.c` | screen-state struct, localization strings, Pebble graphics/layer/window APIs |
| `catalog/catalog.c` | catalog pack resource reader, phone-catalog cache and astronomy functions (ephemeris, SGP4) |
| `astro/ephemeris.c` | bounded callback-based reads from the ephemeris resource |

## 5.3 Module responsibilities

| Module | Responsibility | Key API (sketch) |
|---|---|---|
| `src/c/pebble_pushto_tool.c` | `main()` and app coordinator: loads settings/resources, retains selection and calculation state, handles button/tick/AppMessage/connection events, filters, banners, flashlight and rise/set scheduling | `main()`, internal init/deinit and event handlers |
| `src/c/ui/main_window.c` | Draws the main screen and temporary banners in a custom canvas, and loads icons | `ui_init()`, `ui_update()` |
| `src/c/services/settings.c` | Settings defaults, validation, persistence and updates from AppMessage | `settings_load()`, `settings_apply()` |
| `src/c/services/location.c` | Persisted fix, request lifecycle, timeout/retry/hourly timers, connection handling and warning state | `location_init()`, `location_request()`, `location_observer()` |
| `src/c/services/l10n.c` | Small English string table | `l10n(StringId)` |
| `src/c/services/selection.c` | Selection memory keyed by permanent catalog ID (§8.7) | `selection_active()`, `selection_object()`, `selection_save()` |
| `src/c/services/visibility.c` | Which catalogs Select cycles through; applies the hidden-catalog list from the phone (§8.7) | `visibility_load()`, `visibility_shown()`, `visibility_step()` |
| `src/c/services/persist_keys.h` | Every persist key and the free ranges (§10.3) | key constants |
| `src/c/catalog/catalog.c` | Reads catalog directory/records on demand, decodes fixed/body entries, dispatches to fixed-object or solar-system calculations | `catalog_init()`, `catalog_open()`, `catalog_object()`, `catalog_apparent()` |
| `src/c/catalog/catalog_cache.c` | Phone-held catalogs cached in persist storage: directory and slot chunks (§8.8) | `catalog_cache_init()`, `catalog_dir_get()`, `catalog_dir_apply()` |
| `src/c/catalog/catalog_sync.c` | Watch side of the phone catalog transfer: stop-and-wait messages answered by acknowledgements (§8.8, §10.2) | `catalog_sync_init()`, `catalog_sync_start()`, `catalog_sync_elements()` |
| `src/c/catalog/favorites.c` | Favorites list kept in RAM and mirrored to persist storage (§8.9) | `favorites_init()`, `favorites_deinit()` |
| `src/c/astro/astro_math.c` | The only math functions in app code (no `libm`): `sqrt`, `atan2`, `asin`/`acos`, sin/cos/tan, exp/log/log10, `floor`, `lround`, angle wrap; inline `fmin`/`fmax`/`fabs`/`isfinite`/`isnan` and the angle constants in `astro_math.h` | `astro_sqrt()`, `astro_atan2()`, `astro_sincos()`, ... |
| `src/c/astro/astro.c` | Julian dates, ΔT, sidereal time, fixed-object apparent place, horizontal coordinates, parallax and refraction; shared constants (J2000, AU, Earth radius) in `astro.h` | `astro_*()` |
| `src/c/astro/ephemeris.c` | VSOP87D, Moon, Pluto and minor-body calculations from a callback-read binary resource | `astro_ephemeris_init()`, `astro_ephemeris_position()` |
| `src/c/astro/events.c` | Rise/set calculation and moving-object search/interpolation | `astro_next_event()` |
| `src/c/astro/accuracy.c` | Displayed-error estimate that drives the adaptive refresh interval and the error label (§6.2, §7.9) | `astro_error_estimate()` |
| `src/c/astro/sgp4.c` | SGP4/SDP4 propagator and TEME-to-equatorial conversion for satellites; compiled only with `ASTRO_SATELLITES` (§7.11) | `astro_sgp4_init()`, `astro_sgp4_propagate()` |
| `src/c/astro/passes.c` | Satellite AOS/LOS/peak search as a resumable state machine run in short slices (§7.12) | `astro_pass_begin()`, `astro_pass_step()` |
| `src/c/util/` | Shared helpers: `bytes.h` little-endian readers, `timer.h` `cancel_timer`, `format.[ch]` fixed-point formatting, `pass_alert.[ch]` pass-alert threshold decisions (§7.12) | `pass_alert_check()` |
| `src/c/logging.h` | `ASTRO_LOG` and `ASTRO_LOG_CODE` macros (§5.5) | |
| `src/c/test_sgp4.[ch]` | SGP4 measurement hook, enabled only by a `TEST_SGP4` build and otherwise compiled to nothing | `test_sgp4_init()`, `test_sgp4_tick()` |

## 5.4 Source tree (implemented)

```
Pebble-PushTo-Tool/
├── docs/DESIGN.md, docs/design/
├── README.md, CREDITS.md, LICENSE, LICENSES/
├── package.json, package-lock.json, wscript
├── catalogs/                         ← CSV data and catalogs.json registration order
├── ephemeris/
│   ├── vsop87d/                       ← committed compressed VSOP87D inputs
│   ├── meeus/                         ← committed Moon and Pluto term CSVs
│   └── minor_planets.csv              ← committed JPL Horizons elements
├── tools/                             ← catalog/ephemeris builders and source fetchers
├── resources/generated/               ← generated packs and catalog credit files (created by the build)
├── resources/icons/                   ← platform-size status/flashlight icons
├── src/c/
│   ├── pebble_pushto_tool.c            ← main entry point and application coordinator
│   ├── logging.h
│   ├── test_sgp4.[ch]                  ← TEST_SGP4 measurement hook (compiles to nothing by default)
│   ├── ui/main_window.[ch]
│   ├── services/{location,settings,selection,visibility,l10n}.[ch], persist_keys.h
│   ├── catalog/{catalog,catalog_cache,catalog_sync,favorites}.[ch]
│   ├── astro/{astro,astro_math,events,ephemeris,accuracy,sgp4,passes}.[ch]
│   └── util/{bytes.h,timer.h,format.[ch],pass_alert.[ch]}
├── src/pkjs/
│   ├── index.js                        ← location/weather, Clay lifecycle and AppMessage
│   ├── config.js                       ← Clay settings layout and help text
│   ├── catalog_phone.js, catalog_blob.js ← phone-held catalogs and their transfer (§8.8)
│   ├── favorites.js                    ← favorites master list (§8.9)
│   ├── ngc.js                          ← NGC/IC list (§8.8)
│   ├── lists.js, list_parser.js, list_fields.js ← custom lists and their page controls (§8.8)
│   └── satellites.js                   ← orbital-element fetch (§8.8)
└── test/
    ├── astro/                          ← host C tests, including JPL Horizons and SGP4 vectors (data/)
    ├── tools/                          ← Python builder/fetcher tests
    └── pkjs/                            ← companion JavaScript tests
```

## 5.5 Coding conventions

* C99 with the SDK's warnings-as-errors (`-Wall -Wextra -Werror`).
* SDK style: `prv_` prefix for file-local (`static`) functions and `s_` for file-local state. Each
  module has a public prefix (`astro_`, `ephem_`, `catalog_`, `location_`, …).
* Every astronomy function has a Doxygen header giving units and the source reference, for example
  `/** ... @ref Meeus Ch. 13, eq. 13.5–13.6 */`.
* Inside `astro/`, angles are radians; inputs and outputs in degrees use `*_deg` names. Longitude
  is **east-positive** throughout. Meeus uses west-positive, and every conversion point documents
  this.
* No heap allocation in `astro/`. The app allocates only at window load.
* Logging goes through `ASTRO_LOG` and `ASTRO_LOG_CODE` (`src/c/logging.h`). Debug builds print
  every message (errors with the prefix `ASTRO_ERROR`) without the file name and line (`pebble
  logs` shows `:0>`). On the `ASTRO_LOW_MEMORY` platforms the `ASTRO_ERROR` marker is passed
  once as the file name instead (`ASTRO_ERROR:0> Could not ...`), which saves 12 B per error
  message. A module can opt in with `#define ASTRO_LOG_FILE_LINE` before it includes
  the header. Release builds print only errors and drop their text: `ASTRO_ERROR`, or
  `ASTRO_ERROR <code>` for `ASTRO_LOG_CODE` (an AppMessage, dictionary or persist result), after
  the SDK's `file.c:line`, which identifies the call. Every message text in `src/c` is unique
  (`test/tools/test_log_messages.py`), so a debug line names its call site. The emulator runner
  detects errors by the `ASTRO_ERROR` marker in both builds.
