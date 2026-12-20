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

The implementation has distinct UI, service, catalog and astronomy modules, but the original
separate application-controller, layout, banner-layer, resource-reader and provider modules were
not created. `src/c/pebble_pushto_tool.c` coordinates app state, navigation, timers,
calculations and service callbacks. The astronomy files are portable C and do not
include `pebble.h`.

```
┌───────────────────────────────────────────────────────────────────┐
│ APPLICATION COORDINATION   src/c/pebble_pushto_tool.c              │
│ state · navigation · tick/event/location callbacks · timers         │
├───────────────────────────────────────────────────────────────────┤
│ UI                         src/c/ui/main_window.c                   │
│ custom canvas · layouts · banners                                   │
├───────────────────────────────────────────────────────────────────┤
│ SERVICES                   src/c/services/                          │
│ settings · location · English strings                              │
├───────────────────────────────────────────────────────────────────┤
│ CATALOG                    src/c/catalog/catalog.c                  │
│ catalog pack decoding · fixed/solar-system record dispatch          │
├───────────────────────────────────────────────────────────────────┤
│ ASTRONOMY                  src/c/astro/                             │
│ coordinates · ephemeris · events · refraction · rise/set             │
│ portable C; no Pebble headers                                        │
└───────────────────────────────────────────────────────────────────┘
                      │ resource reads
                      ▼
             catalogs.bin / ephemeris.bin
```

The watch coordinator depends directly on the modules it orchestrates:

| From | Uses |
|---|---|
| `src/c/pebble_pushto_tool.c` | `main_window`, settings, location, catalog API, astronomy API, Pebble timer/messaging/backlight APIs |
| `ui/main_window.c` | screen-state struct, localization strings, Pebble graphics/layer/window APIs |
| `catalog/catalog.c` | catalog pack resource reader and astronomy ephemeris functions |
| `astro/ephemeris.c` | bounded callback-based reads from the ephemeris resource |

## 5.3 Module responsibilities

| Module | Responsibility | Key API (sketch) |
|---|---|---|
| `src/c/pebble_pushto_tool.c` | `main()` and app coordinator: loads settings/resources, retains selection and calculation state, handles button/tick/AppMessage/connection events, filters, banners, flashlight and rise/set scheduling | `main()`, internal init/deinit and event handlers |
| `src/c/ui/main_window.c` | Draws the main screen and temporary banners in a custom canvas, and loads icons | `ui_init()`, `ui_update()` |
| `src/c/services/settings.c` | Settings defaults, validation, persistence and updates from AppMessage | `settings_load()`, `settings_apply()` |
| `src/c/services/location.c` | Persisted fix, request lifecycle, timeout/retry/hourly timers, connection handling and warning state | `location_init()`, `location_request()`, `location_observer()` |
| `src/c/services/l10n.c` | Small English string table | `l10n(StringId)` |
| `src/c/catalog/catalog.c` | Reads catalog directory/records on demand, decodes fixed/body entries, dispatches to fixed-object or solar-system calculations | `catalog_init()`, `catalog_open()`, `catalog_object()`, `catalog_apparent()` |
| `src/c/astro/astro_math.c` | The only math functions in app code (no `libm`): `sqrt`, `atan2`, `asin`/`acos`, sin/cos/tan, exp/log/log10, `floor`, `lround`, angle wrap; inline `fmin`/`fmax`/`fabs`/`isfinite`/`isnan` and the angle constants in `astro_math.h` | `astro_sqrt()`, `astro_atan2()`, `astro_sincos()`, ... |
| `src/c/astro/astro.c` | Julian dates, ΔT, sidereal time, fixed-object apparent place, horizontal coordinates, parallax and refraction; shared constants (J2000, AU, Earth radius) in `astro.h` | `astro_*()` |
| `src/c/astro/ephemeris.c` | VSOP87D, Moon, Pluto and minor-body calculations from a callback-read binary resource | `astro_ephemeris_init()`, `astro_ephemeris_position()` |
| `src/c/astro/events.c` | Rise/set calculation and moving-object search/interpolation | `astro_next_event()` |

## 5.4 Source tree (implemented)

```
Pebble-PushTo-Tool/
├── docs/DESIGN.md
├── README.md, CREDITS.md, LICENSE, LICENSES/
├── package.json, package-lock.json, wscript
├── catalogs/                         ← CSV data and catalogs.json registration order
├── ephemeris/
│   ├── vsop87d/                       ← committed compressed VSOP87D inputs
│   ├── meeus/                         ← committed Moon and Pluto term CSVs
│   └── minor_planets.csv              ← committed JPL Horizons elements
├── tools/                             ← catalog/ephemeris builders and source fetchers
├── resources/generated/               ← generated packs and catalog credit files
├── resources/icons/                   ← platform-size status/flashlight icons
├── src/c/
│   ├── pebble_pushto_tool.c            ← main entry point and application coordinator
│   ├── test_sgp4.[ch]                  ← TEST_SGP4 measurement hook (compiles to nothing by default)
│   ├── ui/main_window.[ch]
│   ├── services/{location,settings,selection,l10n}.[ch]
│   ├── catalog/catalog.[ch]
│   └── astro/{astro,events,ephemeris,accuracy,sgp4}.[ch]
├── src/pkjs/
│   ├── index.js                        ← location/weather, Clay lifecycle and AppMessage
│   └── config.js                       ← Clay settings layout and help text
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
  every message, errors with the prefix `ASTRO_ERROR`, without the file name and line (`pebble
  logs` shows `:0>`); a module can opt back in with `#define ASTRO_LOG_FILE_LINE` before it
  includes the header. Release builds print only errors and drop their text: `ASTRO_ERROR`, or
  `ASTRO_ERROR <code>` for `ASTRO_LOG_CODE` (an AppMessage, dictionary or persist result), after
  the SDK's `file.c:line`, which identifies the call. Every message text in `src/c` is unique
  (`test/tools/test_log_messages.py`), so a debug line names its call site. The emulator runner
  detects errors by the `ASTRO_ERROR` marker in both builds.
