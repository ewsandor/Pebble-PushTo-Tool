# PushTo Tool — Design and As-Built Document

| | |
|---|---|
| **Status** | Implemented baseline; hardware field validation remains outstanding |
| **Version** | 0.2 |
| **Author** | Sandor Laboratories |
| **License** | Application code: MIT; source acknowledgements: §13 |

Version 0.1 was the reviewed implementation plan. Version 0.2 retains its requirements and
design rationale, but updates architecture, settings, resource formats, measurements and
verification to match the implemented 0.1.0 application. Differences and remaining limitations are
identified explicitly; this is an as-built record, not a change to the original product goals.

---

## Table of Contents

1. [Purpose and Scope](#1-purpose-and-scope)
2. [Requirements](#2-requirements)
3. [Platform Constraints](#3-platform-constraints)
4. [Implementation Decisions](#4-implementation-decisions)
5. [Architecture](#5-architecture)
6. [Behavior and Sequence Diagrams](#6-behavior-and-sequence-diagrams)
7. [Astronomy Algorithms](#7-astronomy-algorithms)
8. [Catalog System](#8-catalog-system)
9. [User Interface](#9-user-interface)
10. [Configuration, Messaging and Persistence](#10-configuration-messaging-and-persistence)
11. [Localization](#11-localization)
12. [Performance, Memory and Power Budgets](#12-performance-memory-and-power-budgets)
13. [Dependencies, Data Sources and Attribution](#13-dependencies-data-sources-and-attribution)
14. [Verification Status](#14-verification-status)
15. [Future Enhancements and Extension Points](#15-future-enhancements-and-extension-points)
16. [References](#16-references)

---

## 1. Purpose and Scope

PushTo Tool is a Pebble watchapp for **visual astronomy in the field with an
altitude–azimuth mount**, such as a Dobsonian telescope. The user selects a
catalog object; the watch continuously displays
its **azimuth and elevation** for the observer's location and current time. The user points the
telescope with an azimuth **setting circle** and an **inclinometer**.

The app does one thing: it tells the user where to point. Everything else is secondary.

### 1.1 Glossary

| Term | Meaning |
|---|---|
| Az | Azimuth, measured in this app from **true North (0°) through East (90°)**, range 0–360°. |
| El | Elevation (altitude) above the horizon, −90°…+90°. Refraction is applied by default. |
| RA/Dec | Right ascension / declination (equatorial coordinates). |
| J2000 | Standard epoch/equinox, JD 2451545.0 (TT). |
| JD / JDE | Julian Day (UT) / Julian Ephemeris Day (TT). |
| ΔT | TT − UT (≈ 69 s in 2026). |
| LST/GAST | Local Sidereal Time / Greenwich Apparent Sidereal Time. |
| PKJS | PebbleKit JS: the app's JavaScript component, which runs inside the Pebble mobile app. |
| Settings page | Clay-generated configuration opened by PebbleKit JS through the app configuration event; settings are submitted with Save. |
| Meeus | Jean Meeus, *Astronomical Algorithms*, 2nd ed. (1998). Cited as `[Meeus Ch. N]`. |
| Flashlight | The backlight held on for a fixed time, toggled by long-pressing Select (UX-11). |

---

## 2. Requirements

Requirement status indicates current implementation: ✅ implemented, ⚠️ implemented with a
limitation or partial deviation, 🔮 future. The tables record the current state; the approved
design intent is retained where it differs.

### 2.1 Platform

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| PLT-1 | Support Pebble Time 2 (**emery**), Pebble 2 Duo (**flint**) and Pebble Round 2 (**gabbro**) | ✅ | §9 |
| PLT-2 | Gabbro may reduce secondary fields, but always shows Az/El | ✅ | §9.4 |
| PLT-3 | Older models are best effort and must not impact the required models | ⚠️ basalt, chalk and diorite supported; aplite not supported | §3.2 |
| PLT-4 | Watchapp written in C | ✅ | §5 |

### 2.2 Astronomy Core

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| AST-1 | All calculations run on the watch, with no phone round-trips | ✅ | §7 |
| AST-2 | Meeus algorithms preferred; references cited in the code and in this document | ✅ | §7, §16 |
| AST-3 | Use hardware acceleration and SDK lookup tables where appropriate | ⚠️ neither is usable: the SDK ABI is soft-float, and the SDK trig lookups are not accurate enough | §3.1 |
| AST-4 | Flag hardware limitations early | ✅ | §3 |
| AST-5 | Algorithm complexity matches the display resolution (≥ 0.1°) | ✅ | §7.9 |
| AST-6 | Astronomy core reusable as a library | ✅ portable C99, no `pebble.h` | §5.3 |
| AST-7 | Support minor-planet positions through 2036 using a precomputed element table; default spacing is 60 days and configurable at build time | ✅ | §7.5 |
| AST-8 | Apply atmospheric refraction by default; use elevation-derived pressure and standard temperature unless an unexpired local weather reading is enabled | ✅ | §7.7 |

### 2.3 Catalogs

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| CAT-1 | Use reliable public data, prefer institutional sources, minimize sources where practical, and use community sources only when institutional data is unavailable; credit all sources | ✅ | §13 |
| CAT-2 | **Solar System**: the Sun first, then the major planets by distance (the Moon takes Earth's place; Pluto counts as major), then the minor planets by distance | ✅ | §8.5 |
| CAT-3 | **Brightest Stars**: the 100 brightest stars, brightest first | ✅ | §8.5 |
| CAT-4 | **Messier**: the 110 objects, in order M1…M110 | ✅ | §8.5 |
| CAT-5 | **IAU Constellations**: the centers of all 88 | ✅ | §8.5 |
| CAT-9 | **RASC Finest NGC**: the 110-object visual observing list | ✅ | §8.5 |
| CAT-6 | Catalogs stored on the watch if they fit | ✅ packed on watch; 14,665-byte catalog pack | §8.3 |
| CAT-7 | Extendable: a catalog file plus a registration step | ✅ CSV + one line in `catalogs.json` | §8.2 |
| CAT-8 | Future: imported files, observation plans, dynamic catalogs (favorites: §8.9) | 🔮 extension points defined | §15 |

### 2.4 Display

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| DSP-1 | Az/El in a large, high-contrast font in the center of the screen | ✅ | §9 |
| DSP-2 | Degrees with at least 0.1° resolution; finer resolution optional where it fits and is accurate | ✅ 0.1° or 0.01° | §9.6 |
| DSP-3 | Az/El is always displayed | ✅ | §9 |
| DSP-4 | An error placeholder is shown when the value is unknown | ✅ `---.-°` | §9.7 |
| DSP-5 | Configurable secondary fields: local time, object ID/name, only the next rise or set, magnitude and optional local temperature | ✅ abbreviated or omitted on smaller screens | §9 |
| DSP-6 | Refresh rate derived from the displayed precision and the object's apparent motion (1 s to 1 min); no user setting | ✅ | §6.2 |
| DSP-7 | Measure azimuth clockwise from true North (0°) through East (90°) | ✅ | §1, §7.6 |
| DSP-8 | Format local and rise/set times using the watch's 12/24-hour setting | ✅ | §9.6 |

### 2.5 Location and Time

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

### 2.6 UX

| ID | Requirement | Status | Design ref |
|---|---|---|---|
| UX-1 | Single purpose, no clutter | ✅ | §9 |
| UX-2 | Black on white by default, with an invert option | ✅ | §9.8 |
| UX-3 | Use Pebble system fonts only; display Az/El in the largest practical, readable font | ✅ per-platform LECO font ladder | §9.5 |
| UX-4 | Red backlight by default where supported (configurable) | ⚠️ emery only (white LED on other models) | §3.3 |
| UX-5 | Option to dim the backlight | 🔮 future; no SDK brightness control | §3.3, §15 |
| UX-6 | Down = next object, Up = previous object, Select = next catalog | ✅ | §9.9 |
| UX-7 | On a change of object or catalog, briefly show the catalog title and the selected object's ID and name in large text (can be turned off) | ✅ | §9.3 |
| UX-8 | Filters set on the phone: minimum elevation and faintest magnitude | ✅ | §8.6 |
| UX-9 | Configure the app in the Pebble mobile app, with an "Advanced" section | ⚠️ implemented with Clay and an explicit Save action, not the proposed bundled `configPage` | §3.5, §10.1 |
| UX-10 | en_US by default; use a localization mechanism | ⚠️ English string lookup exists; SDK locale-framework integration and additional locales are not implemented | §11 |
| UX-11 | Long-press Select toggles a configurable timed flashlight (1, 2, 5 or 10 min; default 5 min). Enabled by default on emery, disabled elsewhere. | ✅ white light on non-emery models | §6.8, §9.9 |
### 2.7 Non-functional (in priority order)

| ID | Requirement | How it is addressed |
|---|---|---|
| NFR-1 | Stable | Host unit tests for the astronomy core; bounded resource reads; no dynamic allocation in hot paths; versioned persisted structs |
| NFR-2 | Maintainable, extendable and modular | Separate UI, services, catalog, ephemeris and portable astronomy modules; orchestration remains in `src/c/pebble_pushto_tool.c` |
| NFR-3 | Human-readable code | Descriptive names and SDK `prv_`/`s_` conventions; not all proposed Doxygen headers were added |
| NFR-4 | Well documented | This document, header documentation, README and CREDITS |
| NFR-5 | Minimal | No background worker, timeline or AppGlance; Clay is used for the configuration UI |
| NFR-6 | Use standard Pebble infrastructure | AppMessage, PebbleKit JS geolocation, persistent storage and Light API |
| NFR-7 | Dependencies listed | §13 |
| NFR-8 | Open source | MIT-licensed application code with source acknowledgements in the app and repository |

---

## 3. Platform Constraints

Constraints are based on SDK 4.44 documentation, platform definitions, build flags and emulator
probe builds.

| Platform | Display | Shape | Colors | App RAM (code + heap) | Backlight | Support |
|---|---|---|---|---|---|---|
| **emery** (Pebble Time 2) | 200×228 | rect | 64 | 128 KB | **RGB** (`PBL_RGB_BACKLIGHT`) | Required |
| **flint** (Pebble 2 Duo) | 144×168 | rect | B/W | 64 KB | White LED | Required |
| **gabbro** (Pebble Round 2) | 260×260 | round | 64 | 128 KB | White LED | Required |
| basalt (Pebble Time) | 144×168 | rect | 64 | 64 KB | White LED | Best effort |
| chalk (Pebble Time Round) | 180×180 | round | 64 | 64 KB | White LED | Best effort |
| diorite (Pebble 2) | 144×168 | rect | B/W | 64 KB | White LED | Best effort |
| aplite (Pebble) | 144×168 | rect | B/W | **24 KB** | White LED | **Not supported** |

### 3.1 ⚠️ No hardware floating point (AST-3)

* The SDK compiles every platform with `-mcpu=cortex-m3 -mthumb`, a soft-float ABI, so the FPU on
  flint, emery and gabbro is not used. Forcing FPU flags would depend on undocumented firmware
  behavior, and these FPUs are single-precision only.
* `libm` is linked by default. Double-precision `sin`, `cos`, `tan`, `asin`, `acos`, `atan2`,
  `fmod`, `sqrt` and `floor`, including the soft-float routines, were estimated at **about 14 KB**
  of code. The implemented app's complete measured footprint is substantially larger; see §12.2.
* The SDK trig lookups were measured on the emulator against double-precision `libm`:

  | Function | Max error |
  |---|---|
  | `sin_lookup` / `cos_lookup` | ≈ 0.0014° |
  | `atan2_lookup` | **0.22°** |
  | Equatorial → horizontal using lookups | **El 0.23°, Az·cos(El) 0.22°** |

  A 0.1° display needs a computational error below 0.05°, so the lookups are not used (D-1). They
  would not save meaningful power either: about 17 µs per tick with `libm`.
* The astronomy core therefore uses double-precision soft-float math. Since issue #120 it links
  no `libm` function on any platform: `src/c/astro/astro_math.[ch]` is the only home of math
  functions (§12.2). The caching pipeline (§7.1) keeps the CPU cost negligible, and no work is
  offloaded to the phone.

### 3.2 ⚠️ Aplite not supported (PLT-3)

Aplite has 24 KB for code and heap and is not in `targetPlatforms`. Basalt, chalk and diorite are
supported, but their measured remaining heap is limited; see §12.2. Their inclusion does not
change the required emery, flint or gabbro targets.

### 3.3 ⚠️ Backlight (UX-4, UX-5, UX-11)

* Only **emery** has an RGB backlight (`PBL_RGB_BACKLIGHT`). The other models have white LEDs, so a
  red tint is not possible on them.
* The Light API (`light_enable_interaction`, `light_enable`, `light_set_color_rgb888`,
  `light_set_system_color`) has **no brightness control and cannot suppress the backlight**. On
  white-LED models only the system settings can disable or dim it.
* On emery the tint is **Red** (default) or **System**. The tint code is compiled only for `PBL_RGB_BACKLIGHT`, and the settings
  page shows the tint only for emery.
* The flashlight (§6.8) uses `light_enable()` with an `AppTimer` and works on every platform. On
  non-emery models it is white, which affects dark adaptation, so it is disabled by default there.
  The app always calls `light_enable(false)` when it exits.

### 3.4 Time source (TIM-1)

* The time source is the **watch clock** (`time()`, UTC), which the Pebble mobile app keeps synced
  with the phone.
* A typical clock error of ≤ 1 s is ≤ 0.004° of sky rotation (§7.9).
* A clock earlier than 2000-01-01 is treated as unset: Az/El shows `---.-°` and the Alarm clock icon
  is displayed.

### 3.5 PebbleKit JS, permissions and settings page (LOC-1, LOC-2, LOC-4, LOC-5, UX-9)

* PebbleKit JS (PKJS) runs only while the watchapp is open, and on iOS its timers do not fire while
  the Pebble mobile app is suspended. The **watch therefore drives the hourly location refresh**
  with an `AppTimer` and a request message (D-9).
* `navigator.geolocation.getCurrentPosition` may return the last known phone position when it
  times out.
* **Permissions.** SDK 4.44 builds use manifest version 2, where an app can use only the
  permissions it declares in `package.json`. The app declares `Location` and an optional
  `Internet` permission limited to one domain:

  ```json
  "usesPermissions": [
    { "name": "Location",
      "reason": "To determine the observer's location and fetch local weather to correct for atmospheric refraction",
      "required": true },
    { "name": "Internet", "parameters": { "domains": ["celestrak.org"] },
      "reason": "To download orbital elements when satellites are turned on for supported watches", "required": false }
  ]
  ```

  * **Internet (satellites, #106).** Without `Internet` the phone cannot send anything out, so the
    app uses it only when the user turns on **Satellites** (emery and gabbro, §10.1). Each request
    carries a NORAD number only, never the location. Before a fetch batch PKJS calls
    `Pebble.permissions.query('Internet/celestrak.org')` when the API exists: `denied` makes no
    request (the settings page says "internet access off in the Pebble app"); `granted`,
    `prompt` and a missing API attempt the request, and a network or permission failure is a
    temporary failure that keeps the cached elements (§8.8). Declaring `Internet` may change how
    the Pebble mobile app treats `Location`: it can no longer assume that the app is offline, so
    the install-time prompt and the wording of the Location permission may differ. This has not
    been checked on a real phone.
  * Until the user answers a permission request, `getCurrentPosition` fails with
    `PERMISSION_DENIED`. The app treats this as temporary and retries (§6.4).
    `Pebble.permissions.query()` distinguishes "prompt" from "denied", and only "denied" is shown
    as "Location denied" on the watch.
  * Emulator testing: `pebble emu-permission Location --deny/--grant/--reset`.
  * **Weather permission and plugin.** The optional "Use local weather" setting subscribes to
    `weather/location` and `preferences/weather_location` through `Pebble.subscribeToSource`
    and picks the weather location for the observer (§7.7). Both sources need `Location`. This is separate from standard
    phone geolocation and depends on the Plugins preview being available and enabled. If the
    subscription API or permission is unavailable, no temperature is shown and refraction uses
    10°C. Invalid or expired readings are also discarded. Standard
    `navigator.geolocation.getCurrentPosition` remains the location mechanism; weather-plugin
    availability does not determine whether that API exists.
  * **Manual location (LOC-4, LOC-5).** No map picker is implemented. Editable latitude, longitude
    and elevation are stored in PKJS `localStorage`; a button can copy the last saved phone GPS fix
    into the fields. The page shows the stored `manual` flag inverted, as **Use phone GPS** (page
    key `USE_GPS`, on by default), so saved settings need no migration.
  * **Settings page (UX-9).** The implementation uses `@rebble/clay` 1.1.0, following the later
    decision to use Clay. `package.json` declares the configurable capability, not a `configPage`.
    `src/pkjs/index.js` handles `showConfiguration`, builds the layout from `src/pkjs/config.js`,
    opens it with `Pebble.openURL(clay.generateUrl())`, then reads the response on `webviewclosed`.
    The page has a **Save** action. PKJS validates and stores values in `localStorage`, sends
    watch-relevant settings over AppMessage, and responds to manual-location changes. Help text
    appears only where a control's behavior is not obvious from its label or visible on the watch
    (for example the magnitude scale, the Down long-press, refraction and the weather source).
    Sections, in order: Catalogs, Filters, Display, Backlight, Location (GPS or manual
    coordinates, then local weather, which shares the Location permission), Advanced, **Save**,
    then About with the catalog sources and terms collapsed in a `<details>` block. Items that
    depend on a toggle carry an `id` and are hidden while it is off (`REVEALED_BY` in the page
    script): the two filter sliders, flashlight duration, the advanced items, the manual
    coordinates (shown when GPS is off) and the GPS refresh note (shown when it is on). Clay still
    saves hidden items, so their values return with the toggle.

### 3.6 Fonts (UX-3)

Only the LECO numeric system fonts have monospaced digits together with `.` and `°`, so values do
not shift sideways as they change. Measured widths of `"359.9°"`: LECO 42 is 135 px and LECO 38 Bold
is 124 px. `FONT_KEY_BITHAM_42_BOLD` has proportional digits, and
`FONT_KEY_ROBOTO_BOLD_SUBSET_49` lacks `.` and `°`. The per-platform choice is in §9.5.

### 3.7 Buttons (UX-6, UX-11, LOC-6)

All gestures use the standard `window_single_click_subscribe` and `window_long_click_subscribe`
handlers (long-click delay 700 ms). With a long-click handler registered, the SDK delivers either
the single click or the long click, never both.

### 3.8 Storage and other limits

* Persistent storage is **1 MB per app** on flint, emery and gabbro (4 KB on older platforms). Each
  key costs about 12 B on top of its data (§8.8). Catalogs held on the phone (§8.8) are offered on
  emery and gabbro only, because their code does not fit the 64 KB platforms (§12.2).
* App resources can be up to **256 KB**.
* The SDK `snprintf` does not support `%f`, so numbers are formatted with fixed-point integer code
  (§9.6).

---

## 4. Implementation Decisions

Requirements are in §2; this section records implementation choices and rationale.

| ID | Implementation choice | Alternative | Rationale |
|---|---|---|---|
| D-1 | Double-precision soft-float math in `astro_math.c` (fdlibm `sqrt`/`atan2`, own range-reduced sin/cos/tan and exp/log), no `libm` | SDK lookups; fixed point; FPU; newlib `libm` | SDK lookup errors exceed the 0.1° display budget; `libm` links unused argument reduction, errno and stdio state; complete-app memory use is measured in §12.2. |
| D-2 | Truncated VSOP87D for Sun and planets [Meeus Ch. 32] | JPL approximate elements | JPL elements omit Pluto and have up to 0.17° error; the measured complete ephemeris resource is about 109 KB (§7.5). |
| D-3 | Meeus Ch. 47 abridged ELP-2000/82 for the Moon, with topocentric parallax | Lower-precision lunar model | About 10″ accuracy; parallax is essential for pointing (§7.5). |
| D-4 | Meeus Ch. 37 for Pluto | Keplerian elements | About 1″ accuracy within 1885–2099 (§7.5). |
| D-5 | Two-body Kepler propagation from JPL Horizons elements for minor planets (AST-7) | One element set per release; phone-supplied positions | A single set drifts by about 0.1° within months; a table supports on-watch computation (§7.5). |
| D-6 | Sæmundsson refraction model (AST-8) | No refraction; standard conditions | Corrects apparent altitude; pressure derives from elevation, with optional weather temperature (§7.7). |
| D-7 | Compile CSV catalogs into one packed binary resource | C arrays; on-watch JSON parsing | Keeps catalog data in resources and reads records on demand (§8.3). |
| D-8 | Two catalog provider kinds, dispatched by `catalog.c` | A generic function-table interface | Fixed and solar-system records share the catalog API; new kinds currently require C changes (§5.3, §8.4). |
| D-9 | Watch-driven location refresh (LOC-2) | PKJS `setInterval` | PKJS timers may be suspended on iOS (§3.5). |
| D-10 | PebbleOS and Rebble status icons from Pebble iconography | Custom icons | Uses established Pebble ecosystem icons (LOC-3, §9.7). |
| D-11 | LECO with a per-platform font ladder (UX-3) | Other system fonts; bundled font | Monospaced digits stay aligned without adding font resources (§3.6, §9.5). |

---

## 5. Architecture

### 5.1 System context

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

### 5.2 Watch module architecture (layered)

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

### 5.3 Module responsibilities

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

### 5.4 Source tree (implemented)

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

### 5.5 Coding conventions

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

---

## 6. Behavior and Sequence Diagrams

### 6.1 App startup

```mermaid
sequenceDiagram
    autonumber
    participant OS as PebbleOS
    participant M as src/c/pebble_pushto_tool.c
    participant S as settings
    participant BL as backlight
    participant L as location
    participant R as catalog.c
    participant UI as main_window
    participant JS as PKJS on phone

    OS->>M: launch
    M->>S: settings_load - load versioned struct or defaults
    M->>BL: backlight_apply - emery tint, flashlight OFF
    M->>R: catalog_init - validate catalog pack
    M->>M: open ephemeris resource and restore catalog/object selection
    M->>UI: ui_init - create main canvas
    M->>OS: open AppMessage, initialize location, subscribe connection and tick
    OS-->>JS: start PKJS
    JS->>JS: ready event, read settings from localStorage
    JS->>M: JS_READY and current settings
    M->>L: location_phone_ready - enable queued request
    L->>JS: REQ_LOCATION - fresh fix at every launch, LOC-2
    alt manual location enabled
        JS->>M: LOCATION with manual lat, lon, elevation
    else GPS
        JS->>JS: navigator.geolocation.getCurrentPosition
        JS->>M: LOCATION with lat, lon, elevation, accuracy
    end
    M->>L: location_process_message - persist fix, next request in 60 min
    L->>M: location changed callback
    M->>UI: render live Az/El
```

### 6.2 Adaptive refresh timer and minute tick

```mermaid
sequenceDiagram
    autonumber
    participant T as Pebble minute tick / refresh app_timer
    participant C as src/c/pebble_pushto_tool.c
    participant E as position cache and catalog API
    participant A as src/c/astro
    participant UI as main_window

    T->>C: minute tick, or refresh timer
    C->>E: calculate selected object's apparent place if cache expired
    alt satellite (no cache): SGP4 at every refresh, time with milliseconds
        E->>A: catalog_satellite_position (propagator state rebuilt only when the element record changes)
        A-->>E: apparent RA/Dec, range and element age
    else fixed object cache older than 3600 s, or solar cache older than 10/60 s
        E->>A: catalog_apparent / astro_ephemeris_position
        A-->>E: apparent RA/Dec, distance and magnitude
        E->>E: cache current position and keep per-object solar cache
    end
    C->>A: sidereal time, topocentric parallax, horizontal coordinates, refraction
    A-->>C: Az/El
    opt rise/set due - object/location/settings change or 10-minute refresh
        C->>A: astro_next_event, moving bodies use timer-sliced sampling if needed
    end
    A-->>C: Az/El and next event
    C->>UI: ui_update - redraw custom canvas
    C->>C: schedule next refresh timer
```

Refresh interval (issues #16, #103):

* The digits always have the resolution of the coordinate precision setting, `res` = 0.1° or 0.01°.
  The readout should stay within half a digit (`res / 2`) of the true value. Stars, planets and DSOs
  move at most about 0.25°/min (0.004°/s) in alt/az, but azimuth speeds up as 1/cos(El) near the
  zenith.
* Each recompute also evaluates the horizontal position at `now + 1 s` (positions are computed, not
  measured, so there is no noise to filter) and keeps the azimuth change (wrapped) and the altitude
  change as two separate rates `r`.
* For each axis, with the static error `s` (the §7.9 budget without the time-delay term of the
  refresh), `astro_refresh_ms()` allows a drift `d = max(res/2 − s, s/2)` and returns
  `T = 2·d / r`, clamped to 1–60 s and rounded down to whole seconds (60 s when `r` is zero). The
  drift error is `r·T/2`, the mean over an interval, as in the issue's table. When the static error
  leaves room, the interval spends it, so the total `s + r·T/2` is `res / 2`; when `s` is above `res / 3`
  the drift is `s / 2` and the total is `1.5·s`. The next `app_timer` fires after the shorter of the two
  axes' intervals.
* `astro_total_error(s, r, T)` is that total, and the caption label of §9.5 is shown when it exceeds
  `res / 2` or `s` exceeds `res / 3` (`astro_error_label()`, with hysteresis on `s`, because the
  total sits at `res / 2` whenever the refresh fills the budget).
* Typical results: about 12 s at 0.1° and 2–3 s at 0.01° for a star at mid elevation, 1 s near the
  zenith. With no location or no valid position the interval is 60 s.
* The OS `MINUTE_UNIT` tick refreshes the clock, weather expiry and rise/set checks, recomputes the
  position and reschedules the timer, so nothing wakes every second. Selecting an object or
  changing settings also recomputes and reschedules immediately.
* The legacy `refresh_seconds` settings byte is kept as reserved and ignored.
* While a satellite footer shows a countdown (§9.6) the refresh interval is also capped at the time
  to the next displayed change: every second while `m:ss` is shown, at the minute boundary
  (plus 15 ms of slack) while `h:mm` is shown. The clock forms (`AOS 21:34`) change on the minute
  tick. A satellite is redrawn every second anyway (§12.2), so this adds nothing there; it only
  matters if the position refresh is longer (it never is for a satellite that moves).
  A geosynchronous satellite does not move among the Earth-fixed directions: its axis rates are
  near zero, so `astro_refresh_ms` gives the 60 s maximum (measured on the emery emulator: a
  refresh every 60 s for GOES-like elements, 14 s for a GPS satellite, 1 s for the ISS) and nothing
  forces a shorter interval, since a `GEOSYNCHRONOUS` footer has no countdown to redraw.
* Satellites (#107) bypass the position cache (`position_validity` 0): every refresh runs SGP4
  (about 85 µs) on the time from `time_ms()`, whole seconds would put the position up to 7 km (a
  degree near the zenith) off, and the rate comes from a second propagation at `now + 1 s`, because
  a satellite moves among the stars. The 1 s minimum interval stays even near the zenith: the
  error label grows instead (it may exceed 1°, best effort). `---.-°` is never caused by motion;
  it appears only for the reasons of §9.7 (no elements, elements too old). The
  propagator state is one static `AstroSgp4State` in `catalog.c`, rebuilt only when the object or
  its element record changes (the record's 40 bytes are compared), not on each call.

### 6.3 Object and catalog navigation (with filters and banner)

```mermaid
sequenceDiagram
    autonumber
    participant User
    participant App as src/c/pebble_pushto_tool.c
    participant Catalog as catalog.c
    participant Astro as src/c/astro
    participant Screen as main_window.c

    User->>App: Down click
    App->>Catalog: read candidate record
    loop each candidate, wrapping at most one full cycle
        Catalog->>App: fixed or solar-system object data
        App->>Astro: compute apparent place and elevation as needed
        App->>App: magnitude and minimum-elevation filter checks
    end
    alt match found
        Catalog-->>App: matching object
        App->>App: retain current selection, debounce persistent save
        opt banner enabled
            App->>Screen: show catalog, ID/name and ordinal for 1.5 s
        end
        App->>Screen: render
    else no object passes the filters
        App->>Screen: show "No objects match filters" notice
    end
```

Select (next catalog) and Up (previous object) follow the same flow.

### 6.4 Location refresh

```mermaid
sequenceDiagram
    autonumber
    actor U as User
    participant L as location on watch
    participant JS as PKJS
    participant G as Phone geolocation

    alt hourly AppTimer fires
        L->>L: state REQUESTING
    else user long-presses Down
        U->>L: location_request with force
        L->>U: short vibe and Updating location banner
    end
    L->>JS: REQ_LOCATION with force flag
    opt Use local weather on
        JS->>JS: unsubscribe, then subscribeToSource weather/location and preferences/weather_location again
    end
    alt manual mode
        JS-->>L: LOCATION with manual lat, lon, elevation
    else GPS mode
        JS->>G: getCurrentPosition - timeout 30 s, maximumAge 0 if forced, else 60 s
        alt success
            G-->>JS: coords
            JS-->>L: LOCATION with lat, lon, elevation, accuracy
            opt Use local weather on
                JS->>JS: pick the weather location again for the new fix
            end
        else permission pending or denied, or timeout
            JS-->>L: LOC_ERROR with code
        end
    end
    alt LOCATION received
        L->>L: state FIX, persist the fix
        L->>L: schedule next request in 60 min
    else error, no reply in 45 s, or phone disconnected
        L->>L: keep last fix, STALE if older than 75 min, ERROR if none
        L->>L: retry with backoff 1, 2, 5, 10, 15 min
    end
    Note over L: On Bluetooth reconnect with a pending or failed request, retry immediately
```

### 6.5 Location state machine

```mermaid
stateDiagram-v2
    [*] --> MISSING: no persisted fix
    [*] --> ACQUIRING: persisted fix loaded; fresh fix not yet received
    MISSING --> ACQUIRING: launch / request
    ACQUIRING --> VALID: valid LOCATION message with known altitude
    ACQUIRING --> WARNING: valid fix without altitude
    ACQUIRING --> ERROR: error or timeout and no usable fix
    ACQUIRING --> WARNING: error or timeout while a fix exists
    VALID --> ACQUIRING: hourly timer or long-press Down
    VALID --> WARNING: fix older than 75 min
    WARNING --> ACQUIRING: retry timer, reconnect or long-press Down
    ERROR --> ACQUIRING: retry timer, reconnect or long-press Down
```

**Persisted fix (LOC-7).** A fresh fix is requested at every launch (LOC-2). Until it arrives, the
last persisted fix is used, so Az/El is shown immediately and the app keeps working when the phone
is out of range. While a request is pending, the Location icon is shown. A fix older than 75 minutes
or one without a known altitude is marked with the Warning icon; unknown GPS altitude is treated as
sea level. There is no separate 12-hour "Old location" state.

| State | Az/El | Status icon |
|---|---|---|
| MISSING / ACQUIRING (no fix) | `---.-°` | Location icon while requesting (shown steadily while requesting); otherwise location problem. Rect screens show a short reason. |
| ACQUIRING with a persisted fix | live from saved fix | Location icon until a new fix arrives |
| WARNING | live from saved fix | Warning icon; fix age > 75 min or GPS altitude unknown |
| VALID | live | No location icon |
| Clock before 2000-01-01 or invalid | `---.-°` | Alarm clock icon |

### 6.6 Configuration change

```mermaid
sequenceDiagram
    autonumber
    participant User
    participant PhoneApp as Pebble mobile app
    participant Page as Clay settings UI
    participant PKJS as PKJS index.js
    participant Watch

    User->>PhoneApp: open PushTo Tool settings
    PhoneApp->>PKJS: showConfiguration event
    PKJS->>Page: generate Clay layout and URL with current values
    User->>Page: edit settings, press Save
    Page->>PKJS: webviewclosed with form response
    PKJS->>PKJS: validate and store in localStorage
    PKJS->>Watch: AppMessage with changed CFG keys
    Watch->>Watch: settings_apply, persist, update refresh/backlight/event state
    opt manual location turned on or edited
        PKJS->>Watch: LOCATION with manual coordinates
    end
    opt switched back to GPS
        PKJS->>PKJS: getCurrentPosition, then send LOCATION
    end
    opt local weather turned on
        PKJS->>PKJS: query Location permission and attempt weather subscription
        PKJS->>Watch: WX_TEMP_DC and WX_EXPIRES if a valid reading arrives
    end
    opt manual coordinates changed with local weather on
        PKJS->>PKJS: pick the weather location again from the last updates
        PKJS->>Watch: WX_TEMP_DC and WX_EXPIRES, or WX_CLEAR if none within 50 km
    end
```

If the `Location` permission is `"prompt"`, the weather subscription may trigger the mobile app's
permission flow. A denied permission leaves the setting on, but PKJS skips the subscription and
sends `WX_CLEAR`, so refraction uses 10°C. The settings page shows a warning. Details are in §3.5.

### 6.7 UI modes

```mermaid
stateDiagram-v2
    [*] --> Main
    Main --> Banner: object or catalog changed, banner enabled
    Banner --> Main: 1.5 s timeout
    Banner --> Banner: Up, Down or Select click - navigate, restart timer
    Main --> [*]: Back - exit app, flashlight off
```

### 6.8 Flashlight (UX-11)

```mermaid
stateDiagram-v2
    [*] --> LightOff
    LightOff --> LightOn: long-press Select, flashlight enabled
    LightOn --> LightOff: long-press Select
    LightOn --> LightOff: timer expires
    LightOn --> LightOff: app exit or setting disabled
```

Long-pressing Select while the flashlight setting is disabled does nothing.

* **LightOff → LightOn:** `light_enable(true)`, start an `AppTimer` for the configured duration, short vibe.
* **LightOn → LightOff:** `light_enable(false)` and cancel the timer. A manual toggle also gives a short vibe.
* While the flashlight is on, the flashlight indicator (the PebbleOS Backlight icon, §9.7) is shown
  in the status row.
* Other buttons keep their normal functions while the flashlight is on.
* On emery, the light uses the configured tint.

---

## 7. Astronomy Algorithms

All algorithms are in `src/c/astro/`, use **double** precision, and cite their sources in the code.
Time arguments are **JD(UT)** for Earth rotation and **JDE(TT)** for ephemerides.

### 7.1 Pointing pipeline (two-rate)

The expensive part, the apparent RA/Dec, changes slowly. The app coordinator caches the selected
object's apparent position and uses a separate 14-entry solar-system cache (48 B entries, doubles
as computed, so a cache hit is bit-identical to the calculation; §7.9). After a Solar System
selection settles, an idle prefetch computes the positions of the next and previous catalog
entries (raw neighbours, filters not applied) into that cache, one per timer callback, so the next
single step is normally a cache hit. It starts 300 ms after the selection (100 ms without
animations) and waits (40 ms retries, computing nothing) during a screen transition, while the
rise/set job is still running, during a pending or `...` step and while a button is held. It runs
once per selection and stops quietly on any failure. The app recomputes
horizontal coordinates at the adaptive refresh interval (§6.2):

```mermaid
flowchart TB
    subgraph SLOW["Slow path - recomputed when stale"]
        S1["Catalog record: J2000 RA/Dec, proper motion<br/>or solar-system body"] --> S2["Geocentric apparent RA/Dec<br/>plus distance and magnitude"]
    end
    subgraph FAST["Fast path - every refresh"]
        F1["UTC from the watch clock to JD of UT"] --> F2["GAST, Meeus 12"]
        F2 --> F3["LST = GAST + east longitude"]
        F3 --> F4["Hour angle H = LST - RA"]
        F4 --> F5["Equatorial to horizontal, Meeus 13"]
        F5 --> F6["Topocentric parallax, Meeus 40"]
        F6 --> F7["Refraction, Meeus 16"]
        F7 --> F8["Az from North, El"]
    end
    S2 -->|"cached RA, Dec, distance"| F4
```

| Body type | Slow-path validity (recompute interval) | Worst-case motion in that interval |
|---|---|---|
| Stars, Messier, constellations | 60 min | < 0.0002° (nutation/aberration drift) |
| Sun, planets, Pluto, minor planets | 60 s | Sun ≈ 0.0007°; fastest planet (Mercury) < 0.0015° |
| Moon | 10 s | ≈ 0.0015° |

Selecting a different catalog object changes the current position cache. Observer changes do not
invalidate geocentric RA/Dec because observer parallax and horizontal coordinates are applied
afterward.

### 7.2 Time [Meeus Ch. 7, 10]

* `JD(UT) = 2440587.5 + unix_seconds / 86400`, using UTC in place of UT1. |DUT1| < 0.9 s, which
  is at most 0.004°.
* `JDE = JD(UTC) + (TT−UTC)/86400`, using a fixed TT−UTC offset of 69.184 s (TAI−UTC = 37 s,
  TT = TAI + 32.184 s). Leap seconds are intentionally not tracked: the most recent was inserted
  at the end of 2016-12-31, and none have been announced since. CGPM Resolution 5 (2026)
  establishes continuous UTC effective 2027-05-20, with maximum |UT1−UTC| of 3,600 s
  ([resolution](https://www.bipm.org/en/cgpm-2026/resolution-5)). Before then, an announced leap
  second in [IERS Bulletin C](https://hpiers.obspm.fr/iers/bul/bulc/bulletinc.dat) would require
  updating the offset. This is a live display, not a historical tool: historical dates are
  unsupported, setting the watch clock backwards is at the user's own risk, and dedicated tools are
  better suited to historical research.
* `T = (JDE − 2451545.0) / 36525` (Julian centuries). VSOP87 uses millennia, `τ = T/10`.

### 7.3 Sidereal time [Meeus Ch. 12]

* GMST from eq. 12.4 (the IAU 1982 expression in JD(UT)).
* GAST = GMST + Δψ·cos ε (equation of the equinoxes, using nutation from §7.4).
* LST = GAST + λ, with longitude λ east-positive. **Meeus uses west-positive longitude. The
  conversion is done once, in `astro_sidereal_local()`.**

### 7.4 Fixed objects: J2000 → apparent place

For stars, Messier objects and constellation centers:

1. **Proper motion** (linear; stars only): `α += μα*/cos δ · t` and `δ += μδ · t`, with t in years
   since J2000.0. The largest effect in the catalog is about 0.03° (α Cen).
2. **Precession**, rigorous ζ, z, θ [Meeus Ch. 21, eq. 21.2–21.4]. About 0.36° by 2026, so it is
   **mandatory**.
3. **Nutation** in longitude and obliquity (Δψ, Δε), using the low-precision 4-term form
   [Meeus Ch. 22, p. 144], good to about 0.5″. True obliquity ε from eq. 22.2.
4. **Annual aberration** [Meeus Ch. 23, eq. 23.3], using the Sun's true longitude from the
   low-precision formula [Meeus Ch. 25]. Up to 20″.
5. Nutation applied to α and δ [Meeus eq. 23.1].

On the 64 KB targets, `ASTRO_LOW_MEMORY` omits annual aberration and nutation corrections but
still computes mean obliquity for coordinate rotations. Host comparisons across four epochs and a
full-sky star grid observed a maximum 0.010370° difference (stars); the low-memory app therefore
uses 0.1° display precision even if the 0.01° option is selected. Emery and Gabbro retain the
full-accuracy path.

Annual parallax (< 1″) and light deflection by the Sun are ignored.

### 7.5 Solar-system bodies

| Body | Method | Reference | Expected accuracy |
|---|---|---|---|
| **Sun** | Earth's heliocentric L, B, R from VSOP87D, inverted, then FK5 correction, nutation and aberration (−20.4898″/R) | [Meeus Ch. 25 "higher accuracy", Ch. 32] | ~1″; truncation and storage add at most 0.002° (bound), measured 0.00003° |
| **Mercury … Neptune** | VSOP87D heliocentric L, B, R for the planet and for Earth → geocentric rectangular, with **light-time iteration**, FK5 correction, nutation and aberration | [Meeus Ch. 32, 33]; Bretagnon & Francou (1988) | ≤ 5″; truncation and storage add at most 0.002° (bound), measured ≤ 0.00012° |
| **Moon** | Meeus Ch. 47: the first 54 of 60 longitude/radius terms and 54 of 60 latitude terms, plus A1–A3 additive terms and the E eccentricity factor; the coefficient tables are stored in `ephemeris.bin` and streamed in batches of at most four | [Meeus Ch. 47]; coefficient transcription from Sonia Keys' MIT-licensed `meeus` implementation | ~10″ in longitude, ~4″ in latitude; truncation adds less than 0.002° in apparent position |
| **Pluto** | Periodic series (21 of the 43 rows, float32 coefficients), heliocentric J2000 → geocentric with light-time, then precession to the date; coefficients are stored in `ephemeris.bin` and streamed in batches of at most three | [Meeus Ch. 37]; coefficient transcription from Sonia Keys' MIT-licensed `meeus` implementation | ~1″; the dropped rows add at most 0.0018° (bound), measured 0.00035°. **Valid 1885–2099 only**; outside that range calculation returns unavailable. |
| **Vesta, Juno, Ceres, Pallas** | Two-body Kepler orbit from **JPL Horizons osculating elements** (a, e, i, Ω, ω, M as float32; the epoch follows from the table start and spacing), taken from a compile-time table with one element set **every 90 days for ~10 years** (2026–2036; the spacing is a build parameter). The set with the nearest epoch is used. Kepler's equation is solved by Newton iteration [Meeus Ch. 30], then J2000 ecliptic → equatorial, light-time, precession and nutation. | [Meeus Ch. 30, 33] | With at most 45 days from the epoch: 0.1″–0.6″ at the Horizons test dates; the element age adds up to 0.0012° (§7.9). After the table ends, accuracy decays (see below). |

`ASTRO_LOW_MEMORY` also omits nutation and annual aberration for solar-system apparent places;
mean obliquity remains in use. In the host comparison grid the maximum observed differences were
0.009872° for the Sun, 0.004859° for the Moon, 0.009757° for planets, 0.009480° for Pluto and
0.010179° for minor planets. Across the sky grid and all listed bodies the maximum was 0.010370°,
below the low-memory build's 0.1° display step. These are sampled maxima, not a bound for every
date or position. The sampled rise/set events changed by at most 42.19 seconds.

**Minor-planet element table.** Osculating elements describe the two-body orbit at one instant;
planetary perturbations (mainly Jupiter) make the real orbit drift from it, reaching about 0.1°
within months. `tools/fetch_ephemeris.py` takes element sets from JPL Horizons at a fixed spacing, and
`build_ephemeris.py` stores them in `ephemeris.bin` as six float32 values (a, e, i, Ω, ω, M; four
bodies × 46 epochs × 24 bytes = 4,416 bytes in the current build). The epoch is not stored: it is
the first epoch plus the index times the spacing. The fetch script accepts `--epoch-step-days`
(default **90**) and `--end-year` (default 2036). The spacing and epoch count are stored in the
resource header, so the watch does not need code changes when the table is rebuilt. 90 days keeps
the element-age error at half the spacing (45 days) at 0.0012°, so the static error stays below
`res/3` at 0.01° and no error label appears (§7.9); 120 days would save about 0.9 KB more and show
the label. float32 storage moves a position by at most 0.0003° (the builder checks every record at
its epoch and up to 45 days away, at the closest possible distance from Earth). The table stays in
resource flash. When a minor planet is selected, only the nearest 24-byte record is read with
`resource_load_byte_range`. Outside the table's epochs, the nearest endpoint is used and the
calculation is flagged/logged; the phone settings About page reports the nominal 2026–2036
coverage.

**Topocentric parallax** [Meeus Ch. 40] is applied in the fast path. It uses the observer's
ρ sin φ′ and ρ cos φ′ (from latitude and elevation, Ch. 11) and the body's distance Δ. It matters
mainly for the **Moon (up to ~1°)**. For the Sun and planets it is below 9″, but it is applied for
consistency.

**VSOP87 truncation and storage (issue #116).** `tools/build_ephemeris.py` reads the official
VSOP87D files (VizieR VI/81) and keeps only the terms that can change a displayed value, against
the 0.002° share of §7.9. For a planet the share is split into 0.001° for its own series and
0.001° for Earth's, and each half includes the float32 storage error (0.0001° of it):

* Errors are heliocentric L, B and R differences. L and B become a position error through an
  upper bound on the heliocentric distance r, the three axes are combined as a root-sum-square,
  and every error is divided by the body's smallest distance from Earth: Mercury 0.55, Venus
  0.26, Mars 0.37, Jupiter 3.9, Saturn 8.0, Uranus 17.3, Neptune 28.8 AU. Earth's series is
  judged at 0.26 AU (Venus, its closest user), which also covers the Sun at 0.98 AU.
* Terms are ranked by `|A|·τmax^n` (`|τ| ≤ 0.1` Julian millennia covers 1900–2100), over every
  axis and power of a body, and dropped smallest first. The smallest are dropped while their
  guaranteed bound (the sum of `|A|·τmax^n` per axis) stays within 0.0001°.
* The rest are dropped by a **sampled criterion**: the sum of the dropped terms is evaluated on a
  uniform grid over 1900–2100 with six points per period of the fastest term still in play
  (grid step 1.2 days for Mercury and Earth, 7–8 days for Venus and Mars, 15 days for Jupiter,
  Saturn and Uranus, 38 days for Neptune), and a term is dropped only while
  **2 × the sampled maximum** + the tail bound + the float32 share stays within the 0.001° half.
  The factor 2 covers peaks between grid points and dates that are not sampled.
* The builder then stores as doubles ("wide") the terms whose float32 rounding of A, B and
  C·τmax would move the position most, until the bound on the remaining float32 terms fits
  0.0001°.
* It prints, per planet, the counts, the sampled maximum, the criterion and, for information, the
  guaranteed bound of everything dropped. `--full-vsop` keeps every term as doubles (and every
  Pluto row) for the host reference resource.

This departs from the Moon's method (a guaranteed bound, below). The Moon drops a 6-row suffix of
a 60-row table, where the bound is cheap. A planet drops thousands of small terms whose phases
never line up, so the bound is 3–11 times the real error (table below) and would keep about
twice the terms. The sampled criterion is verified rather than assumed: the host regression
below checks every day of 1900–2100 against the full series.

| Body | Terms (before) | Wide | Sampled maximum (builder) | Criterion | Guaranteed bound | Daily maximum, 1900–2100 |
|---|---:|---:|---:|---:|---:|---:|
| Mercury | 137 (237) | 8 | 0.000399° | 0.000982° | 0.001280° | 0.000278° |
| Venus | 99 (149) | 3 | 0.000389° | 0.000930° | 0.001766° | 0.000402° |
| Earth | 156 (176) | 2 | 0.000393° | 0.000965° | 0.002195° | 0.000388° |
| Mars | 462 (436) | 5 | 0.000392° | 0.000969° | 0.003429° | 0.000391° |
| Jupiter | 217 (506) | 0 | 0.000387° | 0.000944° | 0.003197° | 0.000404° |
| Saturn | 329 (875) | 0 | 0.000393° | 0.000911° | 0.003818° | 0.000355° |
| Uranus | 273 (951) | 0 | 0.000400° | 0.000933° | 0.003423° | 0.000386° |
| Neptune | 94 (394) | 0 | 0.000369° | 0.000841° | 0.001771° | 0.000364° |
| **Total** | **1,767 (3,724)** | **18** | | | | |

All errors are at the body's closest distance (Earth at 0.26 AU). The daily maximum is the whole
stored series, float32 included, against the full series; it is at most 0.00002° above the
builder's sampled maximum (which leaves out float32) and well inside half the 0.001° share. The previous builder kept terms by a sampled 1″
heliocentric error with one amplitude cutoff per planet. A guaranteed-bound selection (tried
first for this issue) kept 3,669 terms and a 51,524-byte resource, and it was about 1.4 times
slower than before for Mars and the Sun on the emery emulator. Of the 67,956 bytes saved on VSOP
terms, about two thirds come from dropped terms and one third from the 12-byte float32 terms:
the wide terms are the L0 constant, the L1 mean motion and the large fast Mercury
terms (wide terms only for Mercury, Venus, Earth and Mars). Terms are **streamed** from the
resource into a 96-byte stack buffer (four wide or eight float32 terms per read), so RAM use does
not depend on series length. The format is in §8.3.

**Pluto rows.** Meeus table 37.A keeps the guaranteed bound: each row adds `A sin + B cos` to
longitude, latitude and radius, so `hypot(A, B)` bounds it exactly. With r ≤ 49.5 AU and a
distance of at least 28.6 AU over 1885–2099, 22 of the 43 rows can be dropped within the share
(bound 0.0018°, plus 0.00001° for Earth). The 21 kept rows are stored as float32 (28 bytes).
With only 43 rows the sampled criterion with its factor 2 would keep one row more (22), so it is
not used here.

The host regression `test/astro/test_vsop_truncation.c` compares the shipped resource with the
`--full-vsop` reference: daily heliocentric samples over 1900–2100 for every planet (the Sun is
Earth inverted), daily apparent and topocentric samples over 2026–2036 at Greenwich and in Chile
for the Sun, the planets and Pluto, and the next rise or set every 30 days at both sites. It
asserts 0.001° per heliocentric series and 0.002° per body. Max/RMS absolute differences
(apparent and topocentric agree to the printed digits):

| Body | Apparent and topocentric maximum | RMS | Rise/set maximum |
|---|---:|---:|---:|
| Sun | 0.000072° | 0.000027° | 0.02 s |
| Mercury | 0.000170° | 0.000047° | 0.04 s |
| Venus | 0.000262° | 0.000068° | 0.07 s |
| Mars | 0.000188° | 0.000047° | 0.05 s |
| Jupiter | 0.000203° | 0.000107° | 0.07 s |
| Saturn | 0.000324° | 0.000163° | 0.09 s |
| Uranus | 0.000147° | 0.000087° | 0.06 s |
| Neptune | 0.000181° | 0.000143° | 0.07 s |
| Pluto | 0.000355° | 0.000182° | 0.13 s |

**Moon-series truncation.** The same generator retains the first 54 rows of each Meeus Ch. 47
Moon table on every platform; the resource header carries the resulting counts, which
the runtime already uses for its streaming loops. The six-row suffix is omitted from both tables.
Across 1900–2100, the omitted absolute coefficient sums are bounded by 0.001578° in longitude
and 0.000805° in latitude after allowing for the largest E factor in that interval. Their
root-sum-square bound is 0.001772°, below the 0.002° all-platform decision threshold. The omitted
radius coefficient absolute sum is at most 9.923 km. Including the largest topocentric parallax
amplification at lunar perigee gives a conservative apparent-position bound below 0.00184°. We
retain all terms on no platform-specific path: the measured apparent-position error is well below
the 0.01° display step, and this avoids introducing a second build variant or shared macro.

The host regression compares the generated truncated resource with a full-series reference:
daily ecliptic samples cover 1900–2100; daily apparent and topocentric samples cover 2026–2036
at Greenwich and in Chile; next Moon rise/set events are compared every 30 days at both sites.
The date ranges correspond to the precision interval used for the VSOP series and the minor-body
element table, respectively. Max/RMS absolute differences were:

| Output | Maximum | RMS |
|---|---:|---:|
| Ecliptic longitude | 0.001566° | 0.000498° |
| Ecliptic latitude | 0.000724° | 0.000235° |
| Geocentric distance | 9.920 km | 6.235 km |
| Apparent position | 0.001488° | 0.000544° |
| Topocentric pointing | 0.001498° | 0.000544° |
| Topocentric altitude | 0.001412° | 0.000365° |
| Topocentric azimuth, below 89° altitude | 0.007650° | 0.000603° |
| Phase angle | 0.001490° | 0.000483° |
| Illumination fraction | 0.0000128 | 0.0000030 |
| Lunar magnitude | 0.000145 mag | 0.000044 mag |
| Moon rise/set time | 0.49 s | 0.14 s |

Azimuth is not compared near the zenith, where it is undefined/ill-conditioned. Rise/set sampling
uses two non-polar sites; grazing events near a polar boundary have no finite universal timing
bound. The sampled Moon phase and illumination changes are below watch display precision.

### 7.6 Equatorial → horizontal [Meeus Ch. 13]

```
tan A_s = sin H / (cos H · sin φ − tan δ · cos φ)     (A_s from South, Meeus)
sin h   = sin φ · sin δ + cos φ · cos δ · cos H
A_N     = (A_s + 180°) mod 360°                        (azimuth from North, DSP-7)
```

`atan2` resolves the quadrant. At the zenith (|h| > 89.99°) azimuth is undefined. In that case the
display keeps the last azimuth. The affected region is a 0.01° cap.

### 7.7 Atmospheric refraction [Meeus Ch. 16]

The Sæmundsson formula (eq. 16.4) converts true altitude to apparent altitude:
`R[′] = 1.02 / tan(h + 10.3/(h + 5.11))`, with h in degrees, for 1010 hPa and 10°C. It is scaled
for local conditions by `P/1010 × 283/(273 + T)` [Meeus Ch. 16, p. 107]:

* **Pressure P** is derived from the observer's elevation with the standard-atmosphere barometric
  formula, `P = 1013.25 · (1 − 2.25577·10⁻⁵ · h_m)^5.25588` hPa. At 1500 m this reduces refraction
  by about 16% (≈ 0.09° at the horizon).
* **Temperature T** is 10°C unless "Use local weather" is on. Then PKJS subscribes to the Plugins
  `weather/location` source (`Pebble.subscribeToSource`), reads `temperature` from the instance
  for the observer's location, and sends `WX_TEMP_DC` (in °C), `WX_TEMP_UNIT` (the unit the user
  chose for weather in the Pebble mobile app) and `WX_EXPIRES`. The same reading is shown in the
  status bar (§9.2).
  * **Which location.** `weather/location` serves one instance per weather location the user saved
    in the Pebble app, and can't be asked for coordinates. PKJS also subscribes to
    `preferences/weather_location`, whose instances share `instanceId`s and carry `latitude`,
    `longitude` (absent for the current-location entry) and `current`. It waits for both, then
    picks by `instanceId`: in GPS mode the entry with `current` true, else the saved location
    nearest the last GPS fix; in manual mode the saved location nearest the manual coordinates (the
    current-location entry is not used). A saved location counts only within 50 km
    (great-circle, haversine on a 6371 km sphere). With no match, a missing reading or an error
    from either source, PKJS sends `WX_CLEAR`. It picks again when either source updates, after
    each GPS fix and when the manual coordinates change; switching between GPS and manual
    resubscribes. A web weather service for the exact coordinates was not used: it would need
    another `Internet` domain and a third-party dependency.
  * **Refresh.** The weather plugin decides how often it sends updates (its
    `suggestedRefreshIntervalSec`); the SDK gives the subscriber no interval or force-refresh
    control. PKJS also unsubscribes and subscribes again at every location request (launch, hourly
    and long-press Down, §6.4), which gives the plugin a chance to send newer data.
  * **Expiry.** `WX_EXPIRES` is the update's `validUntilMs` converted to UTC seconds. If the update
    has no `validUntilMs`, PKJS uses the time of receipt plus 3 hours. The watch drops the reading
    once the watch clock passes `WX_EXPIRES`.
  Turning the option on first checks and, if needed, requests the `Location` permission that guards
  the source (§3.5). If the permission is missing or not yet granted, the source is unavailable, a
  read fails, or the reading has expired, refraction uses 10°C and the status bar shows
  no temperature. The weather source is part of the SDK's
  Plugins (Preview), so it requires plugins to be turned on in the Pebble mobile app.

Refraction is applied only for apparent altitudes above −1°. Below that, the object is not visible
and the uncorrected value is shown. It can be turned off under Advanced (AST-8).

### 7.8 Rise and set [Meeus Ch. 15]

* Standard altitudes h₀: stars and planets **−0.5667°**, Sun **−0.8333°**, Moon
  **0.7275·π − 0.5667°** (π = horizontal parallax).
* Fixed objects use the closed form `cos H₀ = (sin h₀ − sin φ sin δ)/(cos φ cos δ)`. A value > 1
  means the object **never rises**; a value < −1 means it is **circumpolar**.
* Moving bodies first use iterative refinement. If it does not converge or is near a polar
  boundary, the app samples seven positions at 8-hour spacing across 48 hours, using four-point
  Lagrange interpolation, then bisects a crossing to 30 s. The moving-body samples are calculated
  in separate short AppTimer callbacks to avoid one long blocking calculation.
* The display shows **only the next event after "now"** (rise or set, whichever comes first; during
  an observing session this is usually the set), within 48 h, in local time (§9.6). It is recomputed when the object changes, when the observer changes,
  every 10 minutes, and right after an event passes.

### 7.9 Accuracy budget vs. display resolution (AST-5, #103)

`src/c/astro/accuracy.c` turns the error sources below into an estimated error per axis. The app
uses it to choose the refresh interval (§6.2) and to show the error next to the caption (§9.5). The terms are added
linearly, so the result is an **upper-bound budget** for the displayed Az and El, not a statistical
confidence interval: independent errors rarely all reach their bound together. It excludes mount,
setting-circle and leveling errors, which often dominate in practice.

Per axis, in degrees of sky angle:

```
sky   = algorithm(path) + k·age² (minor planets) + atan(e_km(age) / range) (satellites) + location
El    = sky + 1.9 s · rate_el + refraction
Az    = sky / max(cos El, cos 89°) + 1.9 s · rate_az
satellites: the time term is 0.5 s · rate (watch clock) and sky gains 0.9 s · 0.0042 °/s (DUT1)
```

| Term | Value | Notes |
|---|---|---|
| Algorithm, per path | Constants below | 1.5 × the largest error measured against JPL Horizons (full build) |
| Minor-planet element age | `k·age²`, k = 6.1·10⁻⁷ °/day² | Age is `\|t − element epoch\|` in days, from the 90-day table (§7.5). Fitted on the shipped table against JPL Horizons element sets 5–45 days from each epoch (worst case 4.84·10⁻⁷, Ceres, with ×1.25 margin); the error grows as age², so a body at the middle of a 90-day span adds up to 0.0012° |
| Satellite element age | `atan(e_km / range)`, `e_km = 1 + 1·\|age\| + 0.3·age²` km | Age in days from the element epoch (either sign); range from the observer in km, at least 100 km (100 km if unknown). Envelope of SGP4 against JPL Horizons for the ISS and HST, 0.25–14 days (§7.11); every measured point is at most 0.67 of it. `astro_satellite_element_error_deg()`. It reaches 1° at 3.7 days for a satellite 500 km away and 7.6 days at 1500 km |
| Location | `acc/R_earth + acc/distance` (rad) | `acc` is the fix accuracy in metres (the phone sends 0 for a manual location, which counts as 30 m; clamped to 100 km): tilt of the local vertical plus topocentric parallax. The parallax term is zero for fixed objects |
| Refraction (El only) | 10% of the Saemundsson value + 0.003° | Only with the refraction correction on |
| Time (per axis) | 1.9 s × the axis rate | Watch clock 1 s plus neglected DUT1 0.9 s |
| Satellite element age, deep space (#125) | `atan(e_km / range)`, `e_km = 2 + 4·\|age\| + 0.4·age²` km | For orbits with a period of 225 minutes or more (SDP4, `AstroErrorInput.deep_space`, `astro_satellite_deep_element_error_deg()`). Envelope of SDP4 against JPL Horizons for GOES 18 and GOES 1, 0.25–14 days (§7.11.1): every measured point is at most 0.63 of it, the GOES 18 manoeuvre at about 6.5 days of element age included. `ASTRO_SAT_DEEP_ERROR_*` must match `DEEP_MODEL` in `tools/measure_satellite_age_error.py` |
| Time, satellites (#107) | 0.5 s × the axis rate, plus 0.9 s × 0.0042 °/s = 0.0038° in `sky` | A satellite's own motion is not slowed by DUT1: the 0.9 s of DUT1 (UT1 − UTC, neglected) turns only the Earth-fixed frame, at the Earth's rotation rate (360° / 86164.1 s = 0.004178 °/s, rounded up to 0.0042). As a `sky` term it goes into El as it is (conservative: the true effect is that rate times cos(latitude) times the azimuth factor) and into Az divided by the floored cos(El). The watch clock term, `ASTRO_SAT_CLOCK_ERROR_S` = 0.5 s, is a starting value: the Pebble SDK does not document how accurately the watch clock follows the phone's. It multiplies the satellite's rate, measured as the change over the next second (§6.2), up to about 1°/s |
| Azimuth scaling | ÷ cos(El), floored at cos 89° | Keeps the zenith finite |

Algorithm constants (degrees):

| Path | Full build | Low-memory build |
|---|---:|---:|
| Fixed objects | 0.00084 | 0.01225 |
| Sun | 0.00084 | 0.0117 |
| Planets | 0.00101 | 0.01175 |
| Moon | 0.00243 | 0.00778 |
| Pluto | 0.0007 | 0.01113 |
| Minor planets | 0.001 | 0.0122 |
| Satellites | 0.003 | 0.003 |

Satellites: the neglected aberration of the satellite's motion (at most 0.0015°, §7.11) plus the
neglected polar motion (about 10 m of observer position, 0.0014° at 400 km). TEME is the true
equator of date and the equation of the equinoxes cancels in the hour angle, so the low-memory
build adds nothing (satellites are compiled only for emery and gabbro). The element-age term is
usually far larger: at 500 km even fresh elements give 0.11°.

**Satellite age limit (#107).** The estimate above grows with element age, so a satellite
would flicker in and out of `---.-°` with the range during one pass if the limit were applied to
the live estimate. The limit uses the perigee height instead, so it depends on the elements only:
`astro_satellite_age_limit_days(perigee_km)` is the positive root of
`1 + age + 0.3·age² = tan(1°) · perigee_km` (km), where the element error seen from the perigee
height reaches 1° (`ASTRO_SAT_AGE_LIMIT_DEG`): 3.2 days for the ISS (perigee 415 km) and 3.8 days
for HST (520 km). The perigee height is `a(1 − e) − 6378.135 km` with `a = (μ / n²)^(1/3)` from
the Kozai mean motion and the WGS-72 constants of `sgp4.c` (`astro_satellite_perigee_km`, at least
100 km = `ASTRO_SAT_MIN_RANGE_KM`). When `|age|` exceeds the limit (either side of the epoch)
`catalog_apparent` returns no position and the screen shows `---.-°` with "Elements need refresh"
(§9.7). Below the limit the digits keep the user's precision setting and the error label shows the
estimate (it can be larger than the display step, up to about 1° at the perigee and more at long range:
best effort).

**Deep-space age limit (#125).** For a period of 225 minutes or more the limit is the root of the
deep envelope, `2 + 4·age + 0.4·age² = tan(1°) · perigee_km`, and at most 14 days
(`ASTRO_SAT_DEEP_AGE_CAP_DAYS`, the longest age measured; beyond it the envelope is an
extrapolation): `astro_satellite_deep_age_limit_days()`. A geosynchronous perigee (about 35,700 km)
gives a root of 35 days, so the cap applies; the root is below the cap only for a perigee under
about 7,800 km. At a range of 36,000 km the envelope is 0.003° at the epoch, 0.010° at 1 day,
0.079° at 7 days and 0.22° at 14 days, so a geosynchronous satellite's error label appears with
older elements and the cap leaves it at most 0.22° plus the other terms.

**Pipeline check (#107).** `test_satellite_reference` runs the watch's `astro_sgp4_init`,
`astro_sgp4_propagate`, `astro_satellite_equatorial` and `astro_horizontal` against Skyfield
(`EarthSatellite`, the same OMM numbers, geometric altitude and azimuth, UT1 = UTC because the
watch has no DUT1 and the estimator budgets it separately) for the ISS and HST at Kitt Peak and
Greenwich: 257 samples over 4 passes per site (HST never rises at Greenwich), from
`tools/generate_satellite_reference.py` (reference data committed in
`test/astro/data/satellites/skyfield_reference_2026-12-12.csv`, so CI does not need Skyfield).
The tolerance is the algorithm constant above (0.003°, azimuth scaled by 1 / max(cos El,
cos 89°) like the estimator does) plus 0.001° for implementation differences; both are the same
Vallado code and the observed maximum is 0.0002° (with Skyfield's real DUT1, 0.09 s, a near-zenith
pass would differ by 0.004°).

Since the truncated, compact ephemeris (issue #116) the measured maxima behind the full-build
constants are Sun 0.000559°, planets 0.000672°, Pluto 0.000461° (Horizons RA/Dec in
`test_horizons`, up from 0.0002°) and minor planets 0.000666° (before: 0.000552°, 0.000604°,
0.0002° and 0.000676°). The low-versus-full maxima of `test_accuracy.py` did not change.

The low-memory build (flint, basalt, chalk, diorite) omits nutation and aberration. Its constant is
1.1 × the sampled low-versus-full maximum (`test_accuracy.py`) plus the full-build constant, so it
bounds the error against the truth. The Horizons and ERFA tests assert the constants in both builds.

**Display resolution is the accuracy threshold.** The finest display resolution, 0.01°, is the
accuracy target for the algorithms and the data, not a scientific reference: a term or digit of
precision that cannot change a displayed value is dropped (issue #116). Dropped terms add up, so a
cut is budgeted as a total against this section, not per term. Truncation plus compact storage of
the ephemeris may move each solar-system body's topocentric position by at most **0.002°**
(planets and the Sun by a sampled criterion with a 2× margin, verified daily over 1900–2100;
Pluto and minor planets by a guaranteed bound, §7.5; the Moon's 54-row tables by 0.00184°).
That share would use 40% of the half digit at 0.01°. If it were all added to the static
error, at 0.01° a planet would refresh about every 1 s instead of every 2–3 s, and at 0.1° about
4% more often, with no error label and no change to the digits. The constants above are measured
rather than the share, and they grew by at most 0.0004° (Pluto), so the refresh intervals of
§6.2 are unchanged in practice (host check: planet path at 45°, 30 m location, rates
0.001–0.004°/s give the same intervals before and after).

Reference figures: the measured set is **max Az 0.00199°, max El 0.00140° across 66 cases**
(JPL Horizons test vectors, `test_horizons`); it is not a guarantee for every date or site, or for
real atmospheric conditions. The sources behind the constants are a star apparent place under 2″,
truncated VSOP87 planets under 5″ (truncation and storage under 0.002°), the Moon (Ch. 47) about
10″ with parallax corrected, and minor planets 1″–10″ within the table's range (§7.5).

**Math library (issue #120): at most 1·10⁻⁹°, measured 3·10⁻¹¹°.** `astro_math.c` replaced every
`libm` call (§12.2). `astro_sqrt` is correctly rounded (bit-identical to IEEE `sqrt`), `astro_floor`
and `astro_lround` are exact, and `astro_atan2` is fdlibm's (within 1 ulp; newlib's `atan2` on the
watch was the same code); emery and gabbro now also use the `astro_exp`/`astro_log` that the 64 KB
watches already used (about 1·10⁻¹⁵ relative). A one-off A/B dump of the base commit (host `libm`)
against the new sources, in both builds, over 1950–2100 (14,857 dates 3.7 days apart; Sun, Moon,
seven planets, Pluto, four minor planets and eleven fixed directions; eight observers including
latitudes 78°, −77.85°, 89.9° and −89.99°, elevations up to 11,999 m and temperatures −30 to
19 °C) measured: RA·cos Dec and Dec 7.6·10⁻¹³°, Az 2.8·10⁻¹¹° (largest near the zenith and the
poles), El 1.1·10⁻¹¹° with refraction, magnitude 1.8·10⁻¹³, rise/set 0 s over 192,496 events, and
SGP4 (Vallado's vectors) 3.6·10⁻¹² km in position and 3.6·10⁻¹⁵ km/s in velocity, 2·10⁻¹³° in a
satellite's Az/El. No formatted value changed: Az and El at 0.1° and 0.01°, the banner's whole
degrees, magnitudes at 0.1 and rise/set times to the minute. The term is negligible against the
0.002° ephemeris share and the constants above.

**Solar System cache (issue #120): no error.** The cache keeps every value as computed (§7.1).
Repacking only its flags (40 B entries) saved 48 B of heap and was not kept, for simpler code. A
float cache (RA, Dec, distance and magnitude as float32, 28 B entries) was measured and rejected:
float rounding is at most 1.37·10⁻⁵° in RA (ulp 2⁻²¹ rad for RA ≥ 4 rad), 3.4·10⁻⁶° in Dec,
6·10⁻⁸ relative in distance (6·10⁻⁸° of lunar parallax) and 9.5·10⁻⁷ in magnitude, but azimuth
divides the sky error by cos El. Against double entries over 1950–2100 (14,857 dates, the 14
Solar System entries, 12 observers, refraction on and off; 5·10⁶ samples per build) it moved Az by
up to 0.0088° (0.0032° below El 89°) and El by 1.4·10⁻⁵° in the full build (0.033° and 0.64° in the
low-memory build, where a perturbation crossed the refraction cut-off), and changed 1,776 azimuths
and 1,034 elevations at 0.01°, 208 and 97 at 0.1°, 24 banner degrees and 4 refresh intervals (full
build; the low-memory build is similar). A 32-bit fixed-point RA/Dec (float distance and magnitude)
stays below 7.5·10⁻⁵° in Az and 9.2·10⁻⁸° in El but still changed 19 (full) and 20 (low-memory)
values at 0.01° and one banner degree, so it was rejected too: any lossy entry
changes a displayed digit with a probability of about 2Δ/resolution per value. Rates, error
estimates and rise/set do not amplify the cache: rise/set samples call the ephemeris directly, and
the error estimate reads only the distance and the exact element age.

The displayed digits always have the resolution the user chose (§9.6); the budget does not change
them. It decides how often the position is recomputed (§6.2) and when the error is shown next to
AZ or EL (§9.5): `total = static + rate·T/2` above half the last digit means that the last digit
can be off by more than one unit. The label is an upper-bound budget, not a confidence interval,
and the last digit may change within it.

### 7.10 Magnitudes

| Body | Method | Reference |
|---|---|---|
| Fixed objects | Catalog V magnitude. Constellations have none, so the magnitude filter lets them pass. | Catalog source |
| Planets | Phase-angle formulas; Saturn includes ring tilt B [Meeus Ch. 45, ring B only] | [Meeus Ch. 41] |
| Moon | `m = −12.73 + 0.026·|ψ| + 4·10⁻⁹·ψ⁴` (ψ = phase angle in degrees) | Allen, *Astrophysical Quantities* |
| Sun | −26.74 | |
| Minor planets | IAU H, G system (H, G from the JPL Small-Body Database) | Bowell et al. (1989); [Meeus eq. 33.14] |

### 7.11 Satellites: SGP4 and SDP4 (issues #105, #125)

Satellite positions come from Vallado's SGP4 propagator [Vallado et al., AIAA 2006-6753]
(`astro/sgp4.[ch]`, WGS-72 constants, improved mode), near-Earth and, since #125, deep space
(SDP4), then reuse the fast path of §7.1 unchanged:

```
mean elements (numeric OMM fields) --astro_sgp4_init--> AstroSgp4State
minutes since epoch --astro_sgp4_propagate--> r, v in TEME (km, km/s)
r_TEME --astro_satellite_equatorial--> RA, Dec of date, distance (AU) --astro_horizontal--> az, el
```

* **Input.** `AstroSatElements` holds numbers only: epoch (JD, UTC), B* (1/earth radii),
  inclination, RAAN, eccentricity, argument of perigee, mean anomaly (rad) and Kozai mean motion
  (rad/min). The watch never parses TLE or OMM text: the phone converts CelesTrak OMM JSON to
  fixed-point ElementRecords (§8.3, §8.8) and `catalog_satellite_decode` turns a record back into
  these fields. Decoding changes positions by 1e-6° at most (ISS, 3 days, topocentric,
  `test_satellite_decode`), against a 0.001° requirement.
* **Display (#107).** `catalog_apparent` (and `catalog_satellite_position`, its satellite branch for
  callers that know the object) computes satellites in release builds wherever
  `astro_satellites_supported()`. One static `AstroSgp4State`, with the decoded elements and the
  age limit, is rebuilt only when the 40-byte element record read from blob 1 differs from the one
  it was built from (another satellite or newer elements). Element age (`jd_utc − epoch`) goes to
  `element_age_days` for the error estimate (§7.9). `catalog_satellite_state` tells why there is
  no position (no elements, too old) for the screen (§9.7).
* **Scope.** `astro_sgp4_init` returns false only for invalid elements (not finite, e outside
  [0, 1), mean motion not positive). Orbits with a period of 225 min or more (`2π / no_unkozai >=
  225`, Vallado's rule) use the deep-space model (§7.11.1). `astro_sgp4_propagate` returns 0 or
  Vallado's code: 1 mean eccentricity out of range, 2 mean motion < 0, 3 perturbed eccentricity
  out of range, 4 semi-latus rectum < 0, 6 decayed; and our own 7, a deep-space time more than
  10^5 min (69 days) from the epoch, where the resonance integral would take too many steps.
  `AstroSgp4State` is 608 B (31 doubles, two flags and the 352 B `AstroSgp4Deep`).
* **No libm.** Fractional powers are a Newton cube root (`prv_cbrt`)
  and integer products (`psisq^3.5 = psisq³·sqrt(psisq)`; `pow(xke/n, 2/3)` is stored once as
  `ao`), trig is `astro_sincos`, `sqrt` and `atan2` are `astro_sqrt` and `astro_atan2`, and angles
  wrap with `astro_wrap` (`astro_math.h`, issue #120).
* **TEME to RA/Dec of date.** `astro_satellite_equatorial` takes `RA = atan2(y, x)` and
  `Dec = atan2(z, hypot(x, y))` in TEME, and adds the equation of the equinoxes
  `Δψ·cos(ε)` (the same term as in `astro_local_sidereal`, so `H = GAST + λ − RA` is exactly the
  TEME-to-Earth-fixed rotation by GMST; both are 0 under `ASTRO_LOW_MEMORY`). There is no
  aberration and no precession: TEME is already the true equator of date, and the neglected
  aberration of a satellite (its velocity relative to the observer, about 7.7 km/s) is at most
  5 arcsec (0.0015°).
  The distance in AU feeds the Meeus ch. 40 parallax, which at LEO range (a satellite is a
  fraction of an earth radius from the observer) is large, 70° and more.
* **Parallax at LEO range.** Meeus eq. 40.3 as first written in `astro_horizontal` took
  `Dec' = atan2((sinδ − ρ sinφ' sinπ)·cosΔα, cosδ − ρ cosφ' sinπ cosH)`, which returns the
  antipodal declination when `cos Δα < 0` (Δα > 90°, which never happens for the Moon, π ≈ 1°). It
  now uses `atan2(sinδ − ρ sinφ' sinπ, hypot(parallax_y, parallax_x))`, which is identical when
  `cos Δα > 0`. Before the fix 1,214 of 20,000 random geometries at 6,700 to 7,500 km range were wrong by more
  than 0.01° (up to 168°); after it, `test_sgp4` agrees with a direct ECEF/ENU computation to 1e-12°.
* **Accuracy.** The implementation reproduces Vallado's reference vectors, all 33 cases
  (9 near-Earth, 24 deep space), to 8.4e-9 km and 5.0e-10 km/s (host test `test_sgp4`; the 69
  points of case 20413 more than 69 days from the epoch return error 7 instead, and case 33334,
  whose epoch row Vallado's driver prints despite error 3, returns 3) and agrees with the `sgp4`
  Python package, built from the same code, to 5.3e-8 km over 3,000 random near-Earth element
  sets and 6e-9 km over 20,000 random deep-space ones (geosynchronous, 12 h and 24 h resonance,
  Molniya-like and other orbits) out to 14 days (`test_sgp4_sweep.py`). The model error dominates and grows with the
  age of the elements. It was measured (issue #106, `tools/measure_satellite_age_error.py`, data
  in `test/astro/data/satellites/`): CelesTrak serves only current element sets, so the sets for
  the ISS (25544) and HST (20580), epochs 2026-12-11 and retrieved 2026-12-12, were propagated
  *backward* 0.25 to 14 days and compared with JPL Horizons, whose TLE-based trajectories join the
  published element sets near their own epochs (about 1 km). 4020 geocentric ICRF vectors
  (200-minute windows, more than two orbits, 1-minute steps) and 2770 airless az/el samples of
  passes above 0° at Greenwich and Kitt Peak (HST never rises at Greenwich). The error is almost
  all along-track (cross-track at most 2.8 km, radial 0.5 km at 14 days) and grows roughly as
  age²:

  | Age (d) | ISS km | HST km | Max sky angle (°) at range |
  |---:|---:|---:|---|
  | 0.25 | 0.23 | 0.09 | 0.026 at 488 km |
  | 1 | 0.24 | 0.14 | 0.032 at 577 km |
  | 2 | 0.44 | 0.24 | 0.073 at 716 km |
  | 3 | 1.17 | 0.61 | 0.126 at 443 km |
  | 4 | 1.23 | 1.99 | 0.155 at 605 km |
  | 5 | 1.56 | 3.98 | 0.546 at 419 km |
  | 7 | 9.48 | 12.2 | 1.61 at 451 km |
  | 10 | 21.2 | 27.8 | 2.99 at 421 km |
  | 14 | 15.3 | 35.9 | 3.14 at 625 km |

  (km: maximum over the window at that age; angle: maximum over passes within ±1 day, both
  satellites.) The bound `e_km = 1 + 1·|age| + 0.3·age²` keeps every vector at or below 0.67 of it
  and every topocentric sample below 0.66 of `atan(e_km / range)` (worst near 10 days). The 1 km
  constant stands for the SGP4 error at epoch, which a TLE-based reference cannot see. Implied
  ages: 1° ("no position", #107) at 3.7 days (500 km range) and 7.6 days (1500 km); 0.1° at 1.2
  days and 0.05° at 0.3 days at 1500 km, while at 500 km even fresh elements exceed 0.1° (0.11°).
  Limitations: backward propagation stands in for forward (drag-model error is similar both ways,
  but forward predictions also meet manoeuvres such as ISS reboosts, which no age model covers);
  the reference is itself TLE-based; two satellites, one element set each, one level of solar
  activity. Use fresh elements (hours to a day or two).
* **Build flag.** `ASTRO_SATELLITES` is defined for the platforms in `SATELLITE_PLATFORMS` in
  `wscript` (next to the `ASTRO_LOW_MEMORY` list): emery and gabbro only, because SGP4 does not
  fit the 64 KB platforms (§12.2). Removing a platform from the list compiles satellites out
  there: `sgp4.c` compiles to nothing. App code asks
  `astro_satellites_supported()` (`astro.h`), never the macro.
* **Measurement hook.** `pebble build -- --test-sgp4` defines `TEST_SGP4` (`src/c/test_sgp4.[ch]`).
  When satellites are supported, the app initializes a fixed ISS element set and, on each minute
  tick, propagates 100 times, logging ms per call and the alt/az for the current observer. Without
  the define, both hook calls compile to nothing.

#### 7.11.1 Deep space: SDP4 (issue #125)

Geosynchronous, navigation (12 h) and Molniya-type orbits use the deep-space part of the same
reference code: `dscom` and `dsinit` at initialization, `dspace` and `dpper` at each propagation.

* **Why SDP4.** The cheaper alternative, two-body or secular-J2 propagation of the published
  elements for geostationary objects only, was measured first against JPL Horizons (GOES 18 and
  GOES 1, ages 0 to 7 days, from the same element sets and Horizons vectors as the element-age
  measurement below; a one-off comparison, not kept as a test): two-body is 24 to 28 km
  off already at the epoch and 43 to 55 km at 7 days (0.07 to 0.09 degrees at 37,000 km), secular
  J2 19 to 116 km, SDP4 0.4 to 15 km. Published elements are SDP4's own mean elements (lunar-solar
  periodics removed), so another model starts with a large error; SDP4 also covers 12 h and
  Molniya orbits with no extra code.
* **Model.** Lunar and solar secular rates (dedt, didt, dmdt, domdt, dnodt) and long-period
  periodics (`dpper`, improved mode, with Lyddane's modification below 0.2 rad of inclination,
  which is the geosynchronous case), and the geopotential resonance terms for the one-day band
  (`irez` 1: 0.8 to 1.2 rev/day) and the half-day band with e >= 0.5 (`irez` 2), integrated by
  Euler-Maclaurin steps of 720 min. Deep-space orbits always take the simple drag branch.
* **Constant state.** Vallado's code caches the resonance integral (atime, xli, xni) in the
  satellite record. Here `astro_sgp4_propagate` keeps its `const` state and restarts the integral
  at the epoch on every call: the steps are the same 720 min steps, so the result is the same
  (the vectors and the sweep above), and the cost is one step per 12 h of element age (28 at 14
  days, each 3 or 10 `astro_sincos`). Times more than 10^5 min from the epoch return error 7.
* **Representation of the node.** Vallado's C++ code wraps the node with `fmod`, which keeps the
  sign, and `dpper`'s Lyddane branch mixes the node into the argument of perigee with a factor that
  is not 1, so a node wrapped into [0, 2π) instead gives a slightly different perigee. The node is
  wrapped with `prv_fmod_2pi` (sign-preserving) for every orbit; the near-Earth vectors are
  unchanged.
* **Initialization.** `dpper` at initialization changes nothing in the improved mode (its
  reference values are 0), so it is not called. Greenwich sidereal time at the epoch is Vallado's
  `gstime` (IAU 1982) on the UTC epoch.
* **Stack.** Vallado's `dscom` returns about 90 values. Here `prv_deep_body` runs one pass of its
  sun/moon loop and writes that body's 12 periodic coefficients (`AstroSgp4Deep.per`) and its
  share of the secular rates straight into the state, so nothing large is returned on the stack;
  the 12 h resonance coefficients are a separate `noinline` helper. Frames: see §12.2.
* **Against Skyfield.** `skyfield_reference_geo_2026-12-19.csv` (`generate_satellite_reference.py`)
  has GOES 18 at Kitt Peak and QO-100 (Es'hail 2) at Greenwich every 30 minutes over 48 hours;
  `test_satellite_reference` agrees to 0.000004 degrees (tolerance 0.004).
* **Element age.** `tools/measure_satellite_age_error.py` measures GOES 18 (station-kept) and
  GOES 1 (drifting, inclination 4 degrees) against Horizons, 0.25 to 14 days. The error is almost
  all along-track: GOES 1 stays below 6.5 km at 14 days; GOES 18 grows from 0.5 km to 15 km at 7
  days and 90 km at 14 days, because it manoeuvred about 6.5 days before the element epoch (a
  change of mean motion: the along-track error then grows about 10 km a day). The LEO envelope of
  §7.11 does not cover that (1.17 of it at 13.5 days), so deep-space orbits get their own envelope,
  `e_km = 2 + 4·|age| + 0.4·age²` (every point at or below 0.63 of it). A forward prediction meets
  manoeuvres the same way, so the manoeuvre stays in the data. The envelope and the 14 day age cap
  are used by §7.9; the display and the footer of these orbits are in §7.11, §7.12 and §9.7.

### 7.12 Satellite passes: AOS, LOS and peak (issue #107)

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

---

## 8. Catalog System

### 8.1 Concepts

* **Catalog**: an ordered list of objects with a title, for example "Messier".
* **Catalog ID**: a permanent 15-bit number derived from the catalog's slug (`# id:` header). It
  identifies a catalog wherever it is stored, so saved selections survive catalogs being added,
  hidden or reordered. The position in the pack is only the Select cycling order.
* **Catalog flags**: per-catalog behavior from the `# flags:` header (§8.3, §8.6).
* **Hidden catalog**: a catalog the user turned off in the settings. Select skips it (§8.7).
  Whether a catalog starts shown or hidden comes from its `# default:` header; the user's choice
  is kept by catalog ID on the phone and a list of hidden IDs is sent to the watch (§10.1, §10.2).
* **Provider tag**: identifies which calculation path handles the record: fixed objects,
  solar-system bodies or (phone catalog, emery and gabbro) satellites. This is a dispatch tag, not
  a generic provider interface. Another value, `favorites` (3), marks the Favorites catalog, which
  has no records of its own (§8.9).
* **Catalog pack**: a single binary resource (`RESOURCE_ID_CATALOGS`) that holds all built-in
  catalogs. It is generated at build time from the CSV files.

### 8.2 Adding a catalog (CAT-7)

1. Create `catalogs/my_catalog.csv`. It starts with metadata header lines, followed by the standard
   columns:

   ```csv
   # id: my_catalog
   # title: My catalog
   # short_title: Mine
   # default: shown
   # provider: fixed
   # source: <citation / URL>
   # license: <catalog metadata>
   id,name,ra_deg,dec_deg,pm_ra_mas_yr,pm_dec_mas_yr,mag,type
   X1,,11.0,85.33,,,8.1,open_cluster
   ```

   `id` is the catalog's permanent slug: 1–32 characters of `a-z`, `0-9` and `_`, starting with
   a letter. **Never change or reuse it**: the watch stores selections under the ID derived from
   it. The optional `# flags:` line lists catalog flags separated by spaces or commas
   (`bypass_filters`, `fast_mover`; §8.3). The optional `# default:` line is `shown` (the
   default when absent) or `hidden`: a catalog that is hidden by default is off on a new install
   until the user turns it on in the settings (§10.1). Any other value fails the build.
   The optional `# hide_types:` line lists object types (comma or space separated, names from
   §8.3) whose label the banner and main-screen label do not print, for catalogs where the
   label is redundant (`# hide_types: star` for Brightest Stars). Records keep their types; an
   unknown type name fails the build. A `solar_system` catalog has the columns
   `id,name,kind,index,type`, where `type` is an object type name.
   A fixed catalog may add a `hide_type` column: `1` hides that record's type line (§9.3), blank
   or absent shows it; any other value fails the build, as does `1` on a record with no name.
   A missing common name is left blank. The build rejects a fixed-catalog name that equals an
   object type label (case-insensitive), because the watch shows the label itself (§9.3).

2. **Register** it by adding one line to `catalogs/catalogs.json`. The order of this list is the
   order in which Select cycles through catalogs. Reordering it does not affect saved selections:

   ```json
   { "catalogs": [
       "sol_system.csv",
       "brightest_stars.csv",
       "messier.csv",
       "constellations.csv",
       "my_catalog.csv"
   ] }
   ```

3. Run `pebble build`. `wscript` calls `tools/build_catalogs.py`, which validates the data (ranges,
   duplicates, encoding, required header metadata, unique catalog IDs, known flags and object
   types, and names that equal a type label) and
   regenerates `resources/catalogs.bin` and `resources/generated/catalog_credits.json`, which
   lists each catalog's `id`, `title`, `short_title`, `default_shown`, `source` and `license` in
   pack order for the settings page.
   A catalog has at most 512 objects, because a favorite refers to an object by a 9-bit index
   (§8.9); the builder fails above that. The Favorites catalog (`provider: favorites`, no
   records) must be the only one of its kind and the **last** entry of the registry: the builder
   fails otherwise, and the list above shows it last, so Select reaches it after every other
   catalog. It also writes `resources/generated/catalog_index.json` (`tools/build_catalog_index.py`:
   per catalog, in pack order, its ID, slug, title and the `[id, name]` of every object), which
   the phone uses to name and re-map favorites (§8.9).
   **No C code changes are needed.** The source metadata also feeds the phone settings About page
   and `CREDITS.md`.

### 8.3 Binary pack format (version 3, little-endian, packed)

```
PackHeader       { char magic[4] = "ASCP"; uint8 version = 3; uint8 catalog_count; uint16 reserved; }
CatalogDirEntry  { uint32 offset; uint32 length; uint8 provider; uint8 flags; uint16 catalog_id; }  × catalog_count

  flags          bit 0 BYPASS_FILTERS: the elevation and magnitude filters do not apply (§8.6); set by
                       Favorites and by the phone's satellite catalog
                 bit 1 FAST_MOVER: objects can move quickly (satellites); set by the phone's
                       satellite catalog (§8.8); satellites bypass the position cache by their
                       provider (§6.2), no code path reads the bit itself
                 bit 2 HIDDEN_BY_DEFAULT: hidden from Select on a new install (`# default: hidden`, §8.7)
                 bits 3–7 reserved, 0
  provider       0 FIXED, 1 SOLAR_SYSTEM, 2 SATELLITE (phone catalogs on emery and gabbro only,
                 §8.8; a directory that holds provider 2 is dropped elsewhere), 3 FAVORITES
                 (built-in only; a phone directory may not use it). FAVORITES has a CatalogHeader
                 (titles) and no records: the watch takes the count from the list, which may be 0
                 (§8.9). A catalog holds at most 512 objects.
  catalog_id     FNV-1a 32-bit hash of the `# id:` slug (ASCII), folded to 15 bits:
                 (h ^ h >> 15 ^ h >> 30) & 0x7FFF. 1…0x7FFF for built-in catalogs; 0 is invalid
                 and 0x8000…0xFFFF are reserved for catalogs created on the phone (#101).

Catalog blob (at offset):
  CatalogHeader  { uint16 count; uint16 record_size; uint32 records_off; uint32 strings_off;
                   uint16 title_str; uint16 short_title_str;
                   uint16 hidden_types; uint16 default_object; }  (20 bytes)
  hidden_types   bit n set: the label of object type n is not printed (`# hide_types:`, §8.2)
  default_object 0 = none, else object index + 1: where the catalog opens when no selection is
                 saved (§8.7). Built-in catalogs and CSV phone catalogs write 0; the satellite
                 catalog points it at the ISS (NORAD 25544) when the list has it (§8.8). A value
                 above `count` is ignored. Older watches ignore the field (it was `reserved`).
  Records        record_size × count
  String table   UTF-8, NUL-terminated; referenced by uint16 offsets; no source-credit string

FixedRecord (20 bytes)            — provider = FIXED
  int32  ra_mas          J2000 RA in milliarcseconds  (0 … 1 296 000 000)
  int32  dec_mas         J2000 Dec in milliarcseconds (±324 000 000)
  int16  pm_ra_mas_yr    μα·cosδ (0 if n/a)
  int16  pm_dec_mas_yr   μδ      (0 if n/a)
  int16  mag_cmag        V magnitude × 100; INT16_MIN = unknown
  uint8  type            object type code (below)
  uint8  flags           bit 0 TYPE_HIDDEN: do not print this record's type label (CSV `hide_type` = 1);
                         bits 1–7 reserved, 0
  uint16 id_str          e.g. "M31", "alf CMa", "And"
  uint16 name_str        e.g. "Andromeda Galaxy", "Sirius", "Andromeda" (0 = none)

BodyRecord (16 bytes)             — provider = SOLAR_SYSTEM
  uint8  kind            SUN | MOON | VSOP87_PLANET | PLUTO | KEPLER
  uint8  index           VSOP87 planet index, or index into Kepler element table
  uint16 id_str, name_str
  uint8  type            object type code (below); 9 bytes padding
  … + KeplerElements table in ephemeris.bin: header (first_epoch_jde, step_days, count); per body, count × (a, e, i, Ω, ω, M) as float32, epoch = first + index × step
```

**SatelliteRecord** (provider 2, 8 bytes, little-endian; built on the phone, never in the pack),
blob 0 of the satellite catalog (§8.8) as for other phone catalogs (record_size 8,
`hidden_types` 0, `default_object` the ISS's index + 1 or 0):

| Offset | Type | Field |
|---|---|---|
| 0 | uint16 | `id_str`: NORAD number as decimal text, string table offset |
| 2 | uint16 | `name_str`: short name; 0 = none yet (the watch shows no name) |
| 4 | uint16 | `element_index`: index of the satellite's ElementRecord in blob 1 (the record index) |
| 6 | uint8 | flags, 0 |
| 7 | uint8 | reserved, 0 |

There is no type byte: the watch gives every satellite record object type 16, "satellite" (l10n
`STR_TYPE_SATELLITE`). Type 16 is outside the 16-bit `hidden_types` mask, so its label is never
hidden. `catalog_object` fills `CatalogObject.element_index`; the magnitude is unknown.

**Blob 1 (satellite elements)**: an 8-byte header, then `count` ElementRecords of 40 bytes in the
order of the blob-0 records. Header: uint8 magic 0x53 ('S'), uint8 version 1, uint8 record_size
40, uint8 reserved, uint16 count, uint16 reserved. ElementRecord (little-endian):

| Offset | Type | Field |
|---|---|---|
| 0 | uint32 | NORAD number |
| 4 | uint32 | epoch, UTC seconds since 1970-01-01 |
| 8 | uint16 | epoch milliseconds, 0..999 |
| 10 | uint8 | flags; bit 0 VALID (0 = no elements: not fetched or not found), bit 1 DEEP_SPACE (period of 225 minutes or more; informational, VALID is set too, #125). Version 0.7.x phones sent deep-space satellites as flag-only records (DEEP_SPACE set, VALID clear, only eccentricity and mean motion filled): they read as no elements, so the watch asks for elements again |
| 11 | uint8 | reserved |
| 12, 16, 20, 24 | uint32 | inclination, RAAN, argument of perigee, mean anomaly: turns × 2³² (deg/360 × 2³², rounded, mod 2³²; resolution 8.4e-8°) |
| 28 | uint32 | eccentricity × 1e9, rounded |
| 32 | uint32 | mean motion, rev/day × 1e8, rounded |
| 36 | float32 | BSTAR, 1/earth radii (IEEE 754 single) |

`catalog_satellite_elements(catalog, element_index, &out)` reads the header and one record through
`catalog_extra_read` (40 B on the stack), checks magic, version, record size,
`element_index < count` and the VALID flag, and converts (`catalog_satellite_decode`):
epoch_jd_utc = 2440587.5 + (epoch_s + epoch_ms/1000)/86400; angles = u32/2³² × 2π; e = u32 × 1e-9;
mean motion (rad/min) = rev_day × 2π/1440; BSTAR as a double. It refuses e ≥ 1, mean motion ≤ 0
and a NaN BSTAR. Positions from the decoded elements differ from double-precision OMM elements by
1e-6° at most (topocentric, ISS, 3 days, `test_satellite_decode`), against a 0.001° requirement.
`catalog_apparent` propagates satellites wherever `astro_satellites_supported()` (§8.8).
The DEEP_SPACE bit is not read by the watch: a record is usable if VALID is set, and SGP4 or SDP4
is chosen from the mean motion (§7.11). The version stays 1: a 0.7.x watch, whose `astro_sgp4_init`
refuses periods of 225 minutes or more, reads a deep record as one SGP4 refuses ("Elements need
refresh"), and a 0.7.x phone's flag-only record reads as no elements on a newer watch.

Object type codes (`OBJECT_TYPES` in `tools/build_catalogs.py`; the 16-bit `hidden_types` mask
allows at most 16): 0 star, 1 galaxy, 2 open_cluster, 3 globular_cluster, 4 nebula,
5 planetary_nebula, 6 constellation, 7 other (labelled "Deep-sky object"), 8 double_star,
9 asterism, 10 planet, 11 dwarf_planet, 12 asteroid, 13 moon, 14 variable_star, 15 multiple_star.
Codes 0–9 are unchanged from earlier versions. The labels are in `l10n` (§11).

The catalog layout is implemented in `tools/build_catalogs.py` and decoded in
`src/c/catalog/catalog.c`; the format definitions are mirrored, not generated from a shared header.
They change together: the decoder accepts only its own version, so an app never reads a pack
from another version. The builder rejects a duplicate slug and two slugs whose IDs collide; the
hash algorithm is fixed by a test, because changing it would orphan every saved selection.
Version 2 added `catalog_id` (in the former `reserved` field) and the flags; the sizes were
unchanged. Version 3 (issue #4) grew `CatalogHeader` from 16 to 20 bytes (`hidden_types`), added
the type byte to `BodyRecord` (the record size is unchanged) and widened the type codes to 16.
The current catalog pack is **18,738 bytes**.

The ephemeris pack is **version 3**, little-endian (issue #116; version 2 stored every value
as a double). The decoder accepts only its own version, as the catalog pack does. Its 44-byte
header stores the magic/version, planet/axis/power counts, minor-body count and epoch metadata
(epoch count, spacing in days, first epoch), VSOP directory offset, minor-body offset,
Meeus-table offset, and the Moon-longitude, Moon-latitude and Pluto term counts. It is followed by:

```
VsopDirEntry   { uint32 offset; uint16 count; uint16 wide; }  × 144 (8 planets × L, B, R × T^0..T^5)
VSOP series    wide × <ddd> (A, B, C as doubles, 24 B), then (count − wide) × <fff> (floats, 12 B)
Minor elements 4 bodies × epoch_count × <6f> (a, e, i, Ω, ω, M; 24 B), body-major
Moon tables    <bbbbii> longitude/radius rows, then <bbbbi> latitude rows
Pluto table    <bbbx6f> (3 integer multipliers, padding, 6 floats; 28 B)
```

`wide` was the reserved field of version 2. The builder puts each series' wide terms first
(§7.5). The minor-element epoch is `first_epoch + index × step`.

| Part | Encoding | Rows | Version 2 bytes | Version 3 bytes |
|---|---|---:|---:|---:|
| Header and VSOP directory | | 144 | 1,196 | 1,196 |
| VSOP87D terms | `<ddd>` / `<fff>` | 3,724 / 1,767 (18 wide) | 89,376 | 21,420 |
| Minor-planet elements | `<7d>` / `<6f>` | 4 × 68 / 4 × 46 | 15,232 | 4,416 |
| Moon longitude and radius | `<bbbbii>` | 54 | 648 | 648 |
| Moon latitude | `<bbbbi>` | 54 | 432 | 432 |
| Pluto | `<bbbx6d>` / `<bbbx6f>` | 43 / 21 | 2,236 | 588 |
| **`ephemeris.bin`** | | | **109,120** | **28,700** |

Moon rows are read four at a time, Pluto rows three at a time (84 B, within the former two-row
buffer) and VSOP terms four wide or eight float32 at a time. The `--full-moon-series` and
`--full-vsop` host reference resources are 109,240 B (version 2) and 765,744 B. Both packs are
read from Pebble resources on demand rather than copied wholesale into RAM.

The ephemeris is the same on every platform. What the watch receives on install (Pebble SDK
4.44, release):

| Platform | `app_resources.pbpack` before | after | `pebble-app.bin` before | after | Install total before | after |
|---|---:|---:|---:|---:|---:|---:|
| basalt | 133,104 B | 52,684 B | 53,872 B | 54,080 B | 186,976 B | 106,764 B |
| chalk | 133,104 B | 52,684 B | 53,496 B | 53,704 B | 186,600 B | 106,388 B |
| diorite | 133,104 B | 52,684 B | 53,872 B | 54,080 B | 186,976 B | 106,764 B |
| emery | 133,104 B | 52,684 B | 59,680 B | 59,888 B | 192,784 B | 112,572 B |
| flint | 133,104 B | 52,684 B | 53,976 B | 54,184 B | 187,080 B | 106,868 B |
| gabbro | 133,104 B | 52,684 B | 59,520 B | 59,728 B | 192,624 B | 112,412 B |

### 8.4 Provider interface

There is no generic function-table provider in the implementation. `catalog.h` defines three provider
tags, `CATALOG_FIXED`, `CATALOG_SOLAR_SYSTEM` and `CATALOG_SATELLITE` (plus `CATALOG_FAVORITES`,
which only redirects reads, §8.9); `catalog_object()` decodes the respective record (for Favorites
it resolves the reference through the source catalog, §8.9), and `catalog_apparent()` dispatches,
by the object's own provider, fixed objects to `astro_fixed_apparent()` or solar-system bodies to
`astro_ephemeris_position()`. Satellites are computed by `catalog_satellite_position` (§8.8). Adding a provider today requires changes to the record
builder, catalog decoder and calculation dispatch. A generic provider interface remains a possible
refactor, not a current extension API.

### 8.5 Built-in catalog contents and sources

| Catalog | Contents / order | Fields | Source (§13) |
|---|---|---|---|
| **Solar System** | Sun, Mercury, Venus, **Moon** (in Earth's place), Mars, Jupiter, Saturn, Uranus, Neptune, Pluto, then the minor planets by semi-major axis: **Vesta (2.36 AU), Juno (2.67), Ceres (2.77), Pallas (2.77)** | ID = the body's name (`Ceres`; no separate common name, so the type label shows below it like any unnamed object); type (`star`, `planet`, `moon`, `dwarf_planet`, `asteroid`: Sun, Mercury to Neptune, Moon, Pluto and Ceres, Vesta, Juno and Pallas; hand-written in the CSV); computed position and magnitude | VSOP87 (IMCCE, via CDS), Meeus, NASA/JPL Horizons and SBDB |
| **Brightest Stars** | The 100 brightest stars by apparent V magnitude, excluding the Sun, **sorted brightest to dimmest** (Sirius first). Components the eye cannot separate (closer than 1′, e.g. α Cen A+B, α Cru A+B) are **merged into one entry with the combined magnitude**, at the brighter component's position. | ID = Bayer/Flamsteed in ASCII (`alf CMa`); name = IAU proper name if any; J2000 position, proper motion, V; type `star`, except for 18 hand-picked stars (`BRIGHT_STAR_TYPES` in `tools/fetch_catalogs.py`, which fails if a listed ID is missing): `double_star` for Rigel, Mizar, Almach, Algieba, Izar, Polaris, Mintaka, Alnitak, Acrab, γ² Vel, Rigil Kentaurus and Acrux; `multiple_star` for Castor; `variable_star` for Betelgeuse, Algol, γ Cas, Dschubba and Antares | **Yale Bright Star Catalogue, 5th ed.** (Hoffleit & Warren 1991, Yale University Observatory), from **NASA HEASARC** (table BSC5P, also CDS V/50); names from the **IAU** WGSN |
| **Messier** | M1…M110 | ID `M31`; common name (blank if none); J2000 position; V magnitude; type | **NASA HEASARC** Messier table (from *Sky Catalogue 2000.0*). HEASARC lists 109 objects and omits M102; the usual identification, **M102 = NGC 5866**, is added from the HEASARC NGC 2000.0 table and noted in the CSV. Common names from **OpenNGC** and the **Wikipedia Messier object articles** (CC-BY-SA-4.0); cross-checked with SIMBAD (CDS). |
| **RASC Finest NGC** | The 110 objects from the RASC Finest NGC visual observing program, in the official FNGC checklist order | ID `NGC 7331`; common name (blank if none); J2000 position; V magnitude; type | **Royal Astronomical Society of Canada** Finest NGC checklist, with positions from **NASA HEASARC NGC 2000.0**. Magnitude: the NGC 2000.0 visual magnitude; where that is photographic (flag `p`) or missing, **OpenNGC** v20260501's V magnitude; otherwise unknown (B magnitudes and SIMBAD fluxes are never used). Names are those of the RASC checklist, kept in the committed CSV (the tool preserves them). |
| **Caldwell** | C1…C109 in Caldwell order (slug `caldwell`, hidden by default). The Caldwell number is not stored. | ID = parent-catalog designation without zero padding (`NGC 188`, `IC 342`); name = the RASC Finest NGC name if the object is in that list, else the common name from the **Wikipedia** article "Caldwell catalogue" (revision 1383500944, CC-BY-SA-4.0, converted to ASCII), else blank; three Wikipedia names are replaced in `CALDWELL_NAMES` (Double Cluster, R Coronae Australis Nebula, Southern Pleiades) because the originals join several names or contain abbreviations; J2000 position; V magnitude; type. **Four objects are not in NGC/IC**: C9 `Sh2-155` Cave Nebula, C14 `NGC 869/884` Double Cluster (the mean direction of the two clusters), C41 `Mel 25` Hyades and C99 `C99` Coalsack Nebula; their positions come from SIMBAD (CDS; its CfA mirror when CDS is down), the magnitude from the OpenNGC addendum where present (otherwise unknown). **C37 is NGC 6885**, **C49 is NGC 2237** (Rosette Nebula) and **C50 is NGC 2244** (the cluster in it), as in Moore's list; OpenNGC tags NGC 6882 (the same cluster complex), NGC 2238 and NGC 2239 (a duplicate of NGC 2244). | The C-number list from **OpenNGC** v20260501 (CC-BY-SA-4.0), pinned and cross-checked against the hard-coded table in `tools/fetch_catalogs.py`, which fails on any mismatch. Wikipedia's C-number list is also checked against the table and agrees for all 109. Positions, magnitudes and types of NGC/IC objects use the same rules and sources as RASC Finest NGC (**NASA HEASARC NGC 2000.0**, magnitude falling back to OpenNGC V), so objects in both catalogs are identical. Every position is also checked against SIMBAD (CDS, via its CfA mirror when CDS is down) and OpenNGC; the tool fails if one is more than 1° from SIMBAD. |
| **IAU Constellations** | All 88, alphabetical by Latin name | ID = IAU 3-letter abbreviation; name = Latin name; center | **IAU** official boundaries (Delporte 1930), as digitized by Davenhall & Leggett (1989), CDS VizieR VI/49. The center is the **area centroid on the sphere of the J2000 boundary polygon**, computed by the tool. **Serpens** uses the centroid of **Serpens Caput**, the larger part (ID `Ser`, 88 entries in total). |

A missing common name is stored blank, not as the type label. In Messier, RASC Finest NGC and
Caldwell, `type_hidden()` in `tools/fetch_catalogs.py` sets `hide_type` when the name is non-blank
and already says the type: a galaxy named with "galax", a planetary nebula with "planetary", a
globular cluster with "globular", a nebula with "nebula", or any named `other` object. All other
objects keep the type line (open clusters, "Ring Nebula", "Hercules Cluster", "Eagle Nebula",
"Centaurus A"). `TYPE_SHOWN_OVERRIDES` forces a show or hide for one ID. Messier: 29 named
objects hide the type, 32 show it; RASC Finest NGC 22 and 28; Caldwell 32 and 30. The watch prints the type label
itself where it is useful and the catalog does not hide it (§9.2, §9.3). Brightest Stars hides
`star`, Solar System hides `planet`, `moon` and `star`, and IAU Constellations hides
`constellation` (`# hide_types:`, §8.2).

Position precision of these sources is ample for the display. BSC5 J2000 positions are given to
0.1 s in RA and 1″ in Dec (≤ 0.0005°). The HEASARC Messier positions are rounded to about 1′
(≈ 0.02°), which is smaller than most of the objects themselves. If finer centers are wanted for
the 0.01° mode, `tools/fetch` can take them from SIMBAD (CDS).

HEASARC renamed the NGC 2000.0 `object_type` column to `source_type` (codes such as `Gx`, `OC`,
`Pl`, `C+N`); `tools/fetch_catalogs.py` maps them in one helper, with per-object type overrides
for the `C+N` objects. HEASARC's table has since been revised (corrected positions; its
magnitudes mix visual and photographic values), which is why the magnitude rule above exists.

The `tools/fetch/` scripts document exactly how each CSV was derived (queries, filters, merges), so
the data is reproducible and can be refreshed. The generated CSVs are committed, so a normal build
needs no network access.

### 8.6 Filters (UX-8)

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

### 8.7 Selection memory

The last object index for **each** catalog, and the active catalog, are persisted by **catalog ID**
(§8.1, §10.3; `src/c/services/selection.c`). Select returns to the object where the user left each
catalog, also after catalogs are added or reordered. At launch the app opens the saved active
catalog wherever it now is in the pack; if the pack no longer has it, the first catalog opens.
A saved object index outside the catalog is ignored.

**Default object.** With no valid saved index, `select_catalog` starts at the catalog's
`default_index` (header `default_object` − 1, 0 when absent or out of range). With the filters on
(`filter_new`), the search for the first match starts there instead of at 0. The satellite catalog
bypasses the filters, so it opens at the ISS.

**Forgetting.** When blob 0 of a phone catalog is replaced by different data (§8.8),
`selection_forget(id)` deletes that catalog's object key (only if it exists) so the next open uses
the default. The active-catalog key is kept. The open catalog is not moved, but its saves are
ignored (a RAM list of four IDs in `selection.c`) until the user moves in it
(`selection_resume`) or it is opened again, so the old index is not written back at exit or when
leaving. A blob 0 with the same checksum forgets nothing.

**Hidden catalogs.** Select, and long-press Select while the banner is open, step to the next
shown catalog in pack order, wrapping, using `catalog_entry()` (the directory entry only, not
`catalog_open`). `src/c/services/visibility.c` keeps at most 16 hidden catalog IDs in RAM. The list
is persisted under key 13 (§10.3), apart from `Settings`, and is replaced by the phone's list
(`CFG_HIDDEN_CATALOGS`, §10.2). At load:

* key 13 present: use it;
* absent, and the settings key exists (an upgrade from a release that predates catalog
  visibility): hide the `HIDDEN_BY_DEFAULT` catalogs except the five of the v0.6.1 registry
  (`selection_is_legacy()`, the fixed ID table in `selection.c`), which stay shown so an upgrade
  keeps what the user had; a catalog added since follows its header default;
* absent, and no settings (a new install): hide the catalogs with the `HIDDEN_BY_DEFAULT` flag.

A received list must be an even number of bytes, at most 32. A list that would hide every catalog
in the pack is ignored with a warning (nothing hidden). A catalog hidden while it is on screen
stays on screen until the next Select. If the saved active catalog is hidden at launch, the next
shown catalog opens. Hiding a catalog never deletes its selection key, so a catalog shown again
returns to its last object (only `selection_forget` deletes one, above).

Pack format 1 (v0.6.1 and earlier) keyed both by catalog position. At every launch,
`selection_migrate()` moves any such keys to the IDs of the catalogs at those positions in the
v0.6.1 registry (a fixed table in `selection.c`, checked against the builder by
`test/tools/test_build_catalogs.py`) and deletes them. A selection already saved by ID is kept.
A key that cannot be written stays and is moved at a later launch. Once the old keys are gone the
migration costs six `persist_exists` calls. `test/astro/test_selection.c` covers it on the host.

---

### 8.8 Catalogs held on the phone (issue #101)

Catalogs from the phone (a custom list, satellite elements) use IDs 0x8000 to 0xFFFF and
the same version-3 blob as one pack entry (§8.3: 20-byte header with `hidden_types`, record
flag bit 0, BodyRecord type byte); built-in IDs stop at 0x7FFF, so the two never collide.
Built-in catalogs stay in the resource pack, and #101 itself did not change the pack format
(`PACK_VERSION` 3 is the object-type change of §8.3). The watch keeps
the phone's catalogs in persist storage and reads them through the same `Catalog` API.
**Platforms: emery and gabbro only.** The code costs 4.7 KB on flint (§12.2), which does not fit
(the debug build no longer links and the release build falls under the heap gate), so flint,
basalt, chalk and diorite hold no phone catalogs. `PHONE_CATALOG_PLATFORMS` in `wscript` defines
`CATALOG_PHONE` for emery and gabbro, as `SATELLITE_PLATFORMS` does for `ASTRO_SATELLITES`. App
code asks `catalog_phone_supported()` (a constant in `catalog.h`), never the macro, so the
compiler drops the loading, "Phone needed" and transfer code elsewhere; `catalog_cache.c` and
`catalog_sync.c` compile to empty stubs without the macro. There, `catalog_count()`,
`catalog_entry()`, `catalog_find()` and `catalog_open()` behave as before #101 and the `CAT_*`
messages are ignored. The phone side (`src/pkjs/index.js`, `PHONE_CATALOG_PLATFORMS`, checked
against `wscript` in `test/pkjs/companion.test.js`) sends no directory and no catalog to a
watch whose `Pebble.getActiveWatchInfo().platform` is not listed. The list of favorites that the
64 KB platforms keep is a separate, much smaller mechanism (§8.9, #7); it uses none of this cache.

Code: `src/c/catalog/catalog_cache.c` (persist cache and directory), `catalog_sync.c`
(AppMessage protocol), `catalog.c` (one read function selected by `Catalog.source`);
`src/pkjs/catalog_blob.js` (encoder) and `catalog_phone.js` (storage and sender).

**Directory.** The phone sends a directory (`CAT_DIRECTORY`) at start and whenever it changes:
`[count u8]` then up to 8 packed 44-byte entries: `id u16, provider u8, flags u8, length[2] u32,
checksum[2] u32, short_title[24]`. The second length and checksum belong to an optional second
blob per catalog (satellite elements, below). The watch accepts
a directory only if the ID is at least 0x8000 and unique, the provider is 0 to 2 (2, satellite,
only when `astro_satellites_supported()`), the first length is not 0, and the size matches the
count; otherwise it is dropped whole. It writes only the entries that differ from the stored ones.
`catalog_count()` is the pack count plus the directory count; an index below the pack count is
built-in, otherwise a directory entry. `catalog_entry()` answers from the directory alone, so
`visibility.c` and `selection.c` keep working by ID without loading anything.

**Cache slots.** Keys `0x20000` (directory count), `0x20001 + i` (entry i), and for slot s a
header at `0x20100 + s * 0x400` with chunk `i` of blob `b` at `header + 1 + b * 0x200 + i`. The
28-byte header holds magic 0xC5, version, ID, provider, flags, a complete bitmask, a use stamp,
and each blob's length and checksum; chunks are 128 bytes. A slot is used only if its complete
bit is set. The write order is: header with the bit clear, chunks, read-back of the stored
chunks against the FNV-1a 32 checksum, then the header with the bit set. A transfer cut off at any
point, a flipped bit or a missing chunk therefore never opens: at start `catalog_cache_init()`
verifies each complete blob once and keeps the result in a RAM bitmap, and a catalog whose slot is
incomplete counts as not cached. Slots: 4 (`CATALOG_CACHE_SLOTS`); a new catalog replaces a free slot, else the least recently used
(the stamp is bumped on each open). A catalog that does not fit (blob lengths over
`CATALOG_CACHE_CHUNKS` = 128 chunks of one slot, 16 KB) is refused
at `CAT_BEGIN`, before anything is written or deleted, with status `TOO_LARGE`. Removing a
catalog from the directory leaves its slot until it is replaced.

**Reading.** `catalog_cache_read()` reads through one static 128-byte chunk buffer: no stack
buffer (syscalls run on the 2 KB stack, §12.2) and no heap. Records and strings that cross a
chunk boundary are read in pieces. The buffer is shared with the directory scratch entry, and a
reader that needs it first invalidates the chunk it holds.

**Opening.** `catalog_availability()` compares the directory entry with the cached header (state
fresh, stale or missing). Select steps the cursor over catalogs by `visibility_step()`. A fresh
phone catalog opens at once. Otherwise, with the phone connected, a "Loading" banner shows and an
app timer starts; the fetch begins only after the catalog stays selected `LOAD_HOLD_MS` = 1000 ms
(a further Select cancels the timer, so cycling past an uncached catalog starts no transfer and
writes nothing). On success the catalog opens. If the phone is not connected or does not answer
(5 s of silence), a stale copy opens with a "May be out of date" banner and a missing one shows
"Phone needed" ("Catalog too large" or "Catalog unavailable" if the watch or phone refused).
If the open catalog is removed from the directory the first shown catalog opens. All strings are
in `services/l10n`. With four slots the most recently used slot, the open catalog's, is never
replaced.

**Protocol** (stop-and-wait; byte arrays are little-endian; a chunk plus its 2-byte sequence fits
the 512-byte inbox): the watch sends `CAT_REQUEST` `[id u16, blob mask u8]`; the phone answers with
`CAT_BEGIN` `[id u16, blob u8, length u32, checksum u32]` (must equal the directory entry), then
`CAT_CHUNK` `[seq u16][up to 128 B]` (every chunk full except the last), then `CAT_END`
`[id u16, blob u8, status u8, chunks u16]`. The watch answers each with `CAT_ACK`
`[status u8, id u16, blob u8, next u16]` (`next` is 0 for BEGIN, seq + 1 for a chunk, the chunk
count for END); a nonzero status ends the transfer. An END with a nonzero status is the phone
giving up (7, it does not have the catalog). The phone resends a message after 3 s without an
ack, up to 3 tries; a repeated chunk or END is acknowledged without a second write. Status codes:
0 OK, 1 not requested, 2 too large, 3 bad data, 4 sequence, 5 write failed, 6 checksum,
7 unavailable, 8 timeout (watch only). `CAT_DELETE` `[id u16]` removes a cached copy.

**Phone side.** `catalog_blob.js` turns a catalog CSV into the builder's version-3 bytes (including `# hide_types:`,
`hide_type` and the Solar System `type` column)
(`test/pkjs/catalog_blob.test.js` compares them with `tools/build_catalogs.py` on a fixture and
five built-in catalogs). `catalog_phone.js` keeps the catalogs in localStorage, sends the
directory on ready and when it changes, and runs the transfers through the send queue in
`index.js`. A settings-page response holding `{"phoneCatalogs": [{"id", "csv"}], "mute": bool}`
replaces the stored catalogs (test hook; the settings page never produces one; `mute` makes the
phone ignore requests). Nothing in the app lets a user add a CSV phone catalog yet.

**List changes and the default object.** `catalog_cache_begin` for blob 0 of a slot whose blob 0 is
complete and whose checksum differs from the new one calls `selection_forget(id)` once the new
header is written: from that point the old list is gone even if the transfer is cut off. A first
fetch, a repeat of the same checksum and a transfer after an incomplete copy forget nothing (there
is no old list to compare). `test/astro/test_catalog_cache.c` covers it.

**Satellite elements (phone, #106).** `src/pkjs/satellites.js` owns the satellite catalog `0xFFF0`
(provider 2, flags 7: `BYPASS_FILTERS | FAST_MOVER | HIDDEN_BY_DEFAULT`) and installs it in
`catalog_phone.js` (`setSatellite`, `removeSatellite`) only while the **Satellites** setting is on
and the watch is an emery or gabbro (`SATELLITE_PLATFORMS` in `src/pkjs/index.js`, checked against
`wscript` in `companion.test.js`). While it is off the catalog is not in the directory and the
phone fetches nothing; cached elements stay in `localStorage`. At `ready` the catalog is installed
before the single directory send. Turning satellites on in Save publishes the catalog at once
(blob 0 from the list; blob 1 only if elements are still cached) and starts the first fetch; the
directory is sent again after each fetch batch whose blob checksums changed, and unchanged
elements send nothing.

*Fetch.* One request per satellite, `https://celestrak.org/NORAD/elements/gp.php?CATNR=<n>&FORMAT=JSON`
(`XMLHttpRequest`, 15 s timeout), one at a time and at least 1 s apart. Triggers: `ready`,
opening the settings page, a blob-1 `CAT_REQUEST`, and a Save that enables satellites or changes
the list. A satellite is due when it has no elements or they were fetched more than 24 h ago,
and its last attempt (success or failure) was more than 2 h ago. Validation: the answer's
`NORAD_CAT_ID` equals the request; all numeric fields are finite; 0 <= e < 1; 0 <= inclination
<= 180°; mean motion > 0 and at most 40 rev/day; |BSTAR| < 3e38 (periods of 225 min or more are
accepted like any other: the watch uses SDP4 for them, §7.11.1; flags bit 1 marks them); the EPOCH is parsed by hand as UTC (never
`new Date(text)`, which some engines read as local time); an epoch older than the cached one is
ignored. HTTP 404 or "No GP data found" is `not_found`. Any failure keeps the cached elements.
The name is the built-in short name of a default satellite, else the OMM `OBJECT_NAME` (at most 31
bytes of UTF-8). Cache: `localStorage` key `pebble-pushto-tool.satellites.v1` (raw OMM numbers,
fetch and attempt times, status, OMM name); entries for satellites that leave the list are
dropped. Tests: `test/pkjs/satellites.test.js`.

*Defaults and list.* Fourteen satellites: ISS 25544, Tiangong 48274, Hubble 20580, AO-7 7530, FO-29
24278, SO-50 27607, AO-73 39444, RS-44 44909, AO-91 43017, NOAA 20 43013, NOAA 21 54234, Meteor-M2 3
57166 (checked against CelesTrak groups on 2026-12-12; NOAA 15, 18 and 19 are retired) and, since
#125, the geosynchronous weather satellites GOES 18 51850 and GOES 19 60133 (the popular targets of
amateur reception, and the app's examples of deep-space orbits). The user list holds up to 32 NORAD
numbers (§10.1). The default list applies only while the stored settings hold no `satelliteIds`:
the phone saves its whole settings object (the list included) when the settings page is saved, so
a customized list, and a list saved unchanged by an earlier version, keep what they hold and do
not gain the two GOES; they are added by NORAD number (51850, 60133) or by clearing the field, which restores the
defaults. The default names (`GOES 18`, `GOES 19`) apply wherever the numbers are listed.

*Order.* The catalog is sorted by name, case-insensitive, then by NORAD number (`sortRows`); a
satellite with no name yet (outside the defaults, before its first fetch) goes last, by NORAD
number. Plain code-unit comparison, not `localeCompare`, so every phone sorts alike. The defaults
read AO-7, AO-73, AO-91, FO-29, GOES 18, GOES 19, Hubble, ISS, Meteor-M2 3, NOAA 20, NOAA 21,
RS-44, SO-50, Tiangong. Blob 0 and blob 1 come from the same sorted rows, so `element_index` stays the record's
index. Selection memory is an object index (§8.7): when a new satellite's name first arrives, or
the list changes, the remembered index may point at another satellite, as for any catalog whose
contents change.

*Encoding.* Blob 0 is a version-3 catalog (title and short title "Satellites", 8-byte
SatelliteRecords, §8.3). Blob 1 is the 8-byte header plus 40-byte fixed-point ElementRecords
(angles as turns × 2³², e × 1e9, rev/day × 1e8, float32 B*), absent (length 0) when no satellite
has elements. Fixed-point error: angles 4.2e-8°, e 5e-10, mean motion 5e-9 rev/day. Blob 0
changes only when the list or a name changes.

*Transfer.* `CAT_REQUEST` mask bit 0 asks for blob 0 and bit 1 for blob 1 (both: blob 0 first; bit 2 is the
refresh request of the next section, with no blob),
each sent as `CAT_BEGIN/CHUNK/END` with its blob byte. A blob-1 request with no elements is
answered `CAT_END [id, 1, 7, 0, 0]` (unavailable) and starts a fetch if one is due; the directory
sent after that fetch makes the watch ask again. With elements, the cached blob 1 is sent however
old, and a refresh starts if due. The directory holds at most 8 entries: with the satellite
catalog present, stored CSV catalogs beyond the 7th are left out, and a CSV catalog may not use
id 0xFFF0.

**Satellite elements (watch, #106).**

* Opening a catalog fetches blob 0 only. `catalog_dir_state` and `catalog_availability` judge
  freshness on blob 0 alone: a changed or missing blob 1 never makes a catalog stale ("May be out
  of date") and never triggers a blob-0 refetch. `catalog_sync_start` requests mask 0x01 at most.
* `catalog_sync_elements(index)` requests mask 0x02. The app calls it when the current object is
  a satellite and has stayed current for `LOAD_HOLD_MS` (1 s; the timer restarts at every object
  change, at a directory change and when cycling returns to the open catalog), and blob 1 is due
  (`catalog_elements_due`): the catalog's slot has a complete blob 0 and blob 1 is not complete or
  its length or checksum differs from the directory. Opening or cycling catalogs never requests
  it. There is one request at a time (none while a catalog load is pending or any transfer is in
  flight); a failed one (UNAVAILABLE 7, timeout, write error) is retried only after the next
  object change or directory change. Nothing is requested, and nothing written, when blob 1 is
  unchanged.
* Blob 1 is written into the existing slot: header write, chunks, complete mark. Blob 0's chunks
  and complete bit are not touched; a transfer cut off leaves blob 0 usable and blob 1 unused
  (its complete bit is cleared at begin). `catalog_extra_read` takes the blob-1 length from the
  cache, so a `Catalog` opened before blob 1 arrived reads it.
* Release and debug builds on emery and gabbro (`ASTRO_SATELLITES`) compute satellite positions in
  `catalog_apparent` with one static `AstroSgp4State`, rebuilt only when the 40-byte record
  changes (TT converted back to UTC with the constant offset of `astro_julian_tt`). Other
  platforms link no SGP4. `catalog_satellite_state` gives the display state: OK, NO_ELEMENTS (blob
  1 missing or VALID clear, whatever the DEEP_SPACE bit: a 0.7.x flag-only record is "no elements"
  and is requested again) or TOO_OLD (age above `astro_satellite_age_limit_days`, or
  `astro_satellite_deep_age_limit_days` for a period of 225 minutes or more, §7.9). A stored phone
  item with status `deep_space` (0.7.x, no elements) is due at once and is replaced by the next
  answer. Blob 1 is sent when any row has elements.
* The app re-requests blob 1 when the phone reconnects and the selected satellite has no usable
  elements (`satellite_needs_elements`).
* **Refresh triggers (#131).** Request mask bit 2 (0x04) asks the phone to fetch new elements
  now. It names no blob, starts no transfer and gets no answer: new elements arrive as a changed
  directory (`catalog_sync_refresh_elements`). The watch sends it (a) once per object selection,
  when the satellite on the main screen has no elements or too old ones (`TOO_OLD`, `NO_ELEMENTS`):
  1 s after the object became current if no banner is up, otherwise when the banner closes, so
  browsing catalogs with the catalog banner never triggers it (it also waits while the cursor is
  off the open catalog or a transfer is pending); (b) on long-press Down on a satellite, 500 ms
  after the location request (the outbox is busy until then), with bit 3 (0x08) added: the phone
  then fetches the satellites of the list even if their elements are not stale. The phone
  fetches the satellites that are missing or older than 24 h; bit 3 (`trigger(true)`) also those
  that are not stale, but only if the last fetch was over 2 h ago, CelesTrak's update interval. The
  phone also fetches when satellites become enabled and at app launch when they are enabled.
* **CelesTrak's rules** (usage policy and GP FAQ, read 2026-12-15): GP data updates every 2 hours,
  one download per update is allowed, and an IP address with 50 HTTP errors in 2 hours goes to
  the firewall. So an attempt that CelesTrak answered (data or an HTTP error) is not repeated for
  2 h (`RETRY_MS`), whatever the trigger. An attempt that got no answer (timeout, network error,
  Internet permission still being asked) never reached it: the next trigger may repeat it after
  1 min (`NO_ANSWER_RETRY_MS`); the first fetch after enabling often ends this way. The first
  HTTP error other than 200 ends the batch and pauses every query for 2 h (4xx) or 15 min (5xx),
  kept across restarts (`blockedUntil`). Not done: CSV and compressed answers (smaller than the
  JSON used now), which the policy asks for.
* Debug builds (`ASTRO_DEBUG`) log `SAT req 2` when a blob-1 request is sent, and
  `SAT <norad> age=<h.h>h req=<0|1> el=<deg.dd> az=<deg.dd>` once 1 s after an object change if
  blob 1 is present, and again after a blob-1 transfer ends OK (`req` = a request was sent since
  the object changed).
* A satellite does not use the rise/set search (it treats an object as a fixed star at its current
  geocentric place, which for a satellite printed "Circumpolar" or a false time): its event line is
  the next-pass search of §7.12, shown as AOS or LOS (§9.6).

**Persist overhead (basalt emulator).** Measured when the 4 KB platforms were still planned:
filling persist with 128 B keys next to the app's own keys stopped after 42 to 43 keys; 1-byte
keys after 462; 44-byte keys after 107. That gives about 12 B per key and about 5.9 KB of space,
more than the documented 4 KB. One slot of 20 chunks would have been 2,560 B of data plus 20 keys
and a header (about 2.8 KB) and, with the directory (8 entries, about 0.5 KB), about 3.3 KB.
Whether flint, emery and gabbro use the same page allocation was not checked; they have 1 MB.

**Tests.** `test/astro/test_catalog_cache.c` (host, run with 4 slots and with 1 slot and 20
chunks) covers directory validation, transfers, write counts, restart, cut-off writes at each
step, corrupt copies, LRU, the second blob and satellites; `test_satellite_decode.c` covers the
ElementRecord conversion. The emulator case `ui-phone-catalog`
(navigation, sanity) injects catalogs through the phone test hook and checks: the catalog loads
and survives an app restart; reopening writes nothing; a re-sent directory and cycling past an
uncached catalog write nothing; an unanswered request shows "Phone needed"; the second catalog
is fetched once the phone answers again. On the other platforms the same case checks that the
phone sends no directory and Select cycles the built-in catalogs only. The write count is the
`TEST_PERSIST` log line of `TEST_CAPTURE`. The emulator's Bluetooth switch (`emu-bt-connection`) is not used: with
the link down the pebble tool cannot reach the watch (no buttons, captures or logs), and turning
it on again is unreliable, so "phone out of reach" is a phone that ignores requests.

Emulator case `ui-satellite-elements` (group navigation, sanity tier; emery and gabbro in full,
other platforms check the negative). The emulator's phone cannot reach CelesTrak, so the phone side
has a test-only settings-response hook (`{"satellitesTest": {"omm": [...], "mute": bool}}` in
`src/pkjs/index.js`, never produced by the settings page): it enables satellites, seeds the
satellites.js cache from the given OMM objects (ISS and Hubble fixtures, nudged per run so their
elements blob differs from any copy an earlier run left on the watch; a bare NORAD number is a
satellite without elements) and publishes the catalog, with no network request. The case checks, on
the debug build (`SAT req <mask>` and `SAT <norad> age= req= el= az=` log lines): (a) with
satellites off nothing is fetched (no CelesTrak line in the log) and Select cycles only the built-in
catalogs; (b) with the phone holding satellites but no elements, cycling past the Satellites catalog
faster than the hold time requests nothing and writes nothing, and staying on it opens blob 0 only,
with no elements request; (e) with the phone muted, staying on a satellite sends exactly one `SAT
req 2`, the request times out and writes nothing, and the app keeps running; (c) with the phone
answering again, a single further `SAT req 2` follows an object change plus the 1 s hold, the
elements arrive, and a `SAT 25544` line (the ISS, the catalog's default object) with a plausible elevation and azimuth is logged and the
elements are written; (d) after an app restart the `SAT 25544` line reappears with `req=0`, no new
request is sent and `TEST_PERSIST` shows 0 writes. The release build runs only (a) and the opening
of the catalog (no SAT stub there). On flint (and basalt, chalk, diorite) the hook is accepted and
ignored: no directory arrives, Select cycles the built-ins only and `TEST_PERSIST` never appears.
The first run on a fresh emulator has no elements on the watch; later runs keep the previous run's
elements, which stay in use while the new ones are requested. A satellite whose position cannot be
computed (no elements yet) stays selectable with an unknown position, so its elements can be
requested (#106).

### 8.9 Favorites (issue #7)

Favorites is the last built-in catalog: a list of references to objects of the other built-in
catalogs, in the order they were added. It is **on every platform**, flint included, so it is
small by design: no catalog blob, no chunked transfer, no cache slot (§8.8 is not used). Its
cost on flint is in §12.2.

**Catalog entry.** `catalogs/favorites.csv` has only metadata: slug `favorites`, title and
short title "Favorites", `# provider: favorites` (provider 3, §8.3), `# flags: bypass_filters`
and `# default: shown`. It has no records; `catalog_open()` takes the count from
`favorites_count()` and accepts a count of 0, which no other catalog may have. Its catalog ID is
the usual slug hash, so selection memory, hiding it (Enabled catalogs, §8.7) and the settings
page work as for any catalog. It is last in `catalogs/catalogs.json` (§8.2), so Select reaches it
after the other built-in catalogs (catalogs from the phone, §8.8, follow it on emery and gabbro),
and it appears even when empty.

**References.** A favorite is a 24-bit reference, stored as 3 bytes, little-endian: the source
catalog's ID in bits 0 to 14 and the object's index in that catalog in bits 15 to 23
(`favorites_make_ref()`, `favorites.js` `encodeRef()`). Only built-in catalogs (IDs 1 to 0x7FFF,
index 0 to 511) can be referenced, on every platform; phone catalogs (§8.8) and objects found by
lookup are not supported. That is why the builder rejects a catalog of more than 512 objects
(§8.2). The index is the object's position in the pack, so a release that inserts or moves an
object changes what a reference points to: the phone re-maps its list by object ID (below), and
the watch's cached copy is replaced the next time Favorites is opened.

**Limits.** 100 favorites on emery and gabbro, 50 on flint, basalt, chalk and diorite (the
platforms with `ASTRO_LOW_MEMORY`). A list of 50 is 150 B and fits one persist key (a value holds
at most 256 B); the second key is used only beyond 50.

**RAM state** (`src/c/catalog/favorites.c`). The watch keeps up to `limit + 16` entries of 4 bytes
(a reference and flags), 264 B on flint and 464 B on emery. An entry is a favorite, or a
favorite removed on the watch that stays until the phone's list reflects it. Flags:

* `CHANGED`: the entry was added or removed on the watch and no list received from the phone
  reflects it yet. At most 16 entries are `CHANGED` at once.
* `SENT`: the phone confirmed the change (`FAV_RESULT`), so it is not sent again this session. The
  entry stays `CHANGED` until a `FAV_LIST` includes the change.
* `REMOVED`: the entry is a removed favorite. It is skipped when navigating and does not count
  for the limit, and is dropped when a list arrives.

**Object resolution.** `catalog_object()` on Favorites calls `favorites_object()`, which finds
the source catalog by ID (`catalog_find()`, `catalog_open()` into one static scratch `Catalog`
that is reused while consecutive reads come from the same catalog) and reads the object through
it. The object keeps its source catalog's provider, so a planet is calculated by the ephemeris and
a star as a fixed object; `source_id` and `source_index` name the source, which is how the
coordinator forms the reference of the object on screen. The type label is shown or hidden by
the source catalog's `hidden_types` (§8.2), as in the source. The Solar System position cache
(§7.5) belongs to the Solar System catalog only: a planet read through Favorites is calculated
each time. A reference to an unknown catalog, to an index past the end, or to Favorites itself
fails to read (the last would recurse). The source catalog may be hidden: hiding affects Select
only, and a favorite from a hidden catalog still works.

**Long-press Up** (§9.9) on the main screen, with an object shown (an empty Favorites only
shows the hint banner, below): a short vibration. An object that cannot be referenced (a satellite, or any catalog from the phone)
only gets the banner "Satellites not supported in Favorites" ("Not supported in Favorites"
for another phone catalog). Otherwise
`favorites_toggle()` flips the object's state in RAM, marks it `CHANGED` and sends it. The banner
(§9.3 style, 1.5 s) says:

| Result | Banner |
|---|---|
| Added, phone connected | "Added to Favorites" |
| Removed, phone connected | "Removed from Favorites" |
| Added or removed, phone not connected | "Added (will sync)" / "Removed (will sync)" |
| Added, but the list is at the limit | "Favorites full" (nothing changes) |
| Already 16 changes await the phone (and this object is not one of them) | "Phone needed" (nothing changes) |

The change is not written to flash. An object that was removed and is added again before the
phone confirms is the same entry with its flags updated.

**Removing on screen.** Removing the object shown in Favorites keeps it on screen until the user
moves. Down and Up then go to the next and previous remaining favorite (the removed entry is
skipped; after the phone's list drops it, Down starts from where it was, so it reaches the
entry that took its place). If the last favorite is removed, the next Up or Down shows the empty
state. A list from the phone updates the catalog's count; the shown object stays on screen, and
follows its entry if the entry moved.

**Empty state.** With no favorites, Favorites shows its title where the label goes and
"Hold Up to add objects" in the status line (the same place as the other status texts, §9.7;
"Hold Up to add" where the longer text does not fit the width); no
coordinates, preview or event line. A long-press Up there gives a short vibration and the banner
"Hold Up on a selected catalog object to add" (1.5 s), since there is no object to add. A list
from the phone that has entries selects the first favorite.

**Filters.** The catalog has `BYPASS_FILTERS`, so cycling Favorites shows every favorite whatever
its elevation or magnitude; an object below the horizon shows its (negative) elevation and next
rise as usual. The Advanced setting "Apply filters to Favorites" (`CFG_FILTER_LISTS`,
default off, §8.6) restores the filters for Favorites. The filter notice (§8.6) and banner are
not shown in a bypass catalog.

**Protocol** (keys in §10.2). The phone holds the master list; the watch never writes the list
on its own.

* `FAV_SET` (watch to phone): one change `[ref, state]`; absolute, so a repeat is harmless.
  The phone accepts up to 8 per message; the watch sends one.
* `FAV_RESULT` (phone to watch): `[ref, status]` for each change, in order. Status 0 and 1 confirm
  the change (the entry gets `SENT`). Status 2 (the phone's list is full) removes the entry and,
  for an add, shows "Favorites full". Status 3 (the phone does not know the reference) removes the
  entry without a banner. A result for a state other than the entry's current one (an older change
  of the same object) is ignored.
* `FAV_REQUEST` (watch to phone): sent when Favorites is opened (at launch with Favorites as the
  saved catalog, or by Select), and once 12 confirmed changes wait for a list. The phone answers
  with `FAV_LIST`: `[count][refs]`, the first 50 or 100 entries of its list in the chosen sort order (§8.9, Clay). It sends one
  unsolicited only when a settings-page save changes the view (§8.9, Clay).
* AppMessages arrive in order, so a `FAV_LIST` already includes the `FAV_SET`s sent before the
  `FAV_REQUEST`.

**Stop and wait.** The watch has one outbox message in flight. It sends the oldest `CHANGED`
entry that is not `SENT`, waits for its `FAV_RESULT` (or for the outbox to fail), then sends the
next. A `FAV_REQUEST` is sent when no change is ready or while one awaits its result; changes
still waiting are applied again over the list that answers. Changes that are not confirmed are sent
again when the phone reports `JS_READY`, when the Bluetooth connection returns, and when Favorites
is opened (a lost result or a failed outbox leaves the entry unsent, not lost). Several adds in a
row therefore cost no flash write and one message in flight at a time.

**`FAV_LIST` handling.** The received list replaces the RAM entries (at most the platform's
limit). `CHANGED` entries the phone has not confirmed are applied on top of it again; confirmed
ones are in the list by then. If the list differs from what keys 14 and 15 hold, they are
written (a key the shorter list no longer needs is deleted), else nothing is written. "Differs" is decided by a 32-bit FNV-1a checksum and the length of the
stored list, kept in RAM from the last read or write, so no copy of the stored list is held on the
2 KB stack. If Favorites is open, the position of the shown object is found again and the
selection clamped, and an empty list shows the empty state.

**Write rules.**

* Keys 14 and 15 are written only from a received `FAV_LIST`, so several adds followed by one
  view of Favorites cost one write, and viewing it again unchanged costs none.
* Key 16 holds the `CHANGED` entries, `[ref, state]` × n (at most 64 B). It is written **once, at
  exit**, and only if the bytes differ from what it holds; it is deleted at exit when nothing is
  pending and it exists. While the app runs it is not written.
* After a long run of adds with the phone connected, the watch asks for the list once 12 changes
  are confirmed, so they fold into keys 14/15 in one write before the limit of 16 refuses a
  change.

**Launch.** The RAM list is the stored list (keys 14, 15) with the stored changes (key 16) applied
(a removal of an object that is not in the list is dropped). The changes are sent after `JS_READY`
and the list is requested when Favorites is opened. With no phone, Favorites works from this
state: favorites can be added and removed, and the changes are written to key 16 at exit and sent
the next time the phone is there. A saved selection in Favorites whose object cannot be read
opens the first catalog.

**Phone side** (`src/pkjs/favorites.js`, wired in `index.js`). The master list is in
`localStorage` as an array of `{catalogId, index, objectId}`, at most 100, in the order added.
The object ID (the CSV `id`, or the name when it is blank) is what identifies the object across
releases. The watch's limit comes from `Pebble.getActiveWatchInfo().platform`: emery and gabbro
100, the others 50 (a test compares the list with the platforms that define `ASTRO_LOW_MEMORY`
in `wscript`).

* At start (`ready`) each entry is re-mapped against `resources/generated/catalog_index.json`: it
  is kept if the object at its index has the same ID, else moved to where the ID now is in the
  same catalog, else dropped (logged); the list is saved if anything changed.
* `FAV_SET`: for each change, a reference to an unknown catalog or an index past the catalog's
  objects answers status 3; an add of an object already in the list answers 1; an add when the
  list already has the limit (50 or 100) or more answers 2; otherwise the entry is appended
  (answer 1). A removal answers 0 whether or not it was there. Each is saved and answered
  separately.
* `FAV_REQUEST`: `FAV_LIST` with the first `limit` entries, as references from the current index;
  an empty list is the single byte `[0]`.
* Clay (§10.1): a Favorites section, in this order: **Sort by**, the entries with checkboxes
  (unchecking and saving removes them) or an empty note, the add controls, and a note when the list
  is longer than the watch's limit.
  * **Sort by** (`FAVORITES_SORT`, phone-only setting `favoritesSort`, not sent to the watch as a
    setting): Order added (0, default), Catalog (1: built-in catalog order of `catalog_index.json`,
    then the object's index) or Name (2: case-insensitive by the label the page shows, ties in
    catalog order). The stored list always stays in the order added; the sorted *view* is derived
    from it. The page's list and the `FAV_LIST` the watch receives are both the view, so a watch
    that shows the first 50 shows the first 50 of the view, and objects added from the watch or the
    page land in their sorted place.
  * The page returns the boxes in view order, as it was opened (the old sort order, whatever the same save
    changes it to), so PKJS maps them to entries through that
    view and applies them only if their count equals the list's, otherwise it logs and ignores them
    (the list changed while the page was open).
  * **Add from catalog** (a bulk editor, no round trip to the phone): a catalog select ("None" plus
    each built-in catalog; Favorites is not in the index), one object select per catalog (element
    ID `favorites-add-<id>`, "ID name" labels, name only for the Solar System, value the object's
    index, first option "Choose an object"), then an **Add** button (`favorites-add-button`).
    The add controls are always shown, also when the list is full, because unticking boxes frees
    room. A Clay page can hand values to the phone only by closing, so Add *stages* the object in
    the page and one Save applies everything. The page script (`settingsPageScript` in `index.js`,
    public Clay API only) does this:
    * Only the chosen catalog's object select is shown; Add is disabled until an object is chosen.
    * Add appends `catalogId:index` to the hidden input `FAVORITES_ADD_LIST`
      (`favorites-add-list`, always hidden, the only add control with a message key, so the only one
      Save returns), resets the object select and keeps the catalog, so the next object of that
      catalog is one tap. Labels come from the options already in the select (`item.config`).
    * The text `favorites-added` shows "Added on save (n): label, ..." and **Undo last add**
      (`favorites-add-undo`) removes the last staged entry; both are hidden while nothing is staged.
    * An object that is a ticked favorite or already staged is not staged again: the note
      `favorites-add-note` says "M31 is already a favorite." It also says "Favorites is full (N).
      Uncheck some to add more." when ticked favorites plus staged entries would exceed the limit
      (100 or 50, passed in `meta.userData` with each checkbox's `catalogId:index`). Unticking a
      box frees room; ticking boxes back on drops the newest staged entries. The note clears on
      the next successful add, Undo or catalog change.
    * Nothing about the add controls is remembered: the controls have no message key, and PKJS
      sets `FAVORITES_ADD_LIST` to '' (and all boxes to ticked) in Clay's saved settings when it
      opens the page, because Clay restores every value it received.
    * The object lists add about 22 KB of JSON to the page configuration.
  * On save PKJS applies the removals, then each staged entry in order, then the new settings, and sends a `FAV_LIST`
    unasked if the view the watch would receive (its first `limit` entries) changed: this is the
    one case where the phone sends a list without a `FAV_REQUEST`. The watch handles it like any
    other list.
* Test hook (acceptance tests only): a settings-page response
  `{"favorites": [{"catalogId": n, "objectId": "M31"}], "mute": bool}` replaces the list,
  resolving each object ID to an index (an unknown one is ignored, at most 100 are kept); with
  `mute` set, the phone ignores `FAV_SET` and `FAV_REQUEST` until a hook response without it, which
  simulates a phone that is away while the Bluetooth link stays up. The settings page never
  produces one.

**Test log line.** On every platform `TEST_CAPTURE` also logs
`TEST_FAVORITES <n> <writes> <count>`: the capture number, the persist writes of Favorites keys
(14 to 16, deletes included) since launch, and the number of favorites that are not removed.

**Tests.** `test/astro/test_favorites.c` (host; built twice, for the limits of 50 and 100) covers
references, toggling and the limits, results, received lists, the write counts, launch, the
persist keys at each limit and object resolution; the catalog tests use a Favorites stub
(`test/astro/stub/favorites_stub.c`). `test/pkjs/favorites.test.js` covers the phone's list,
statuses, re-mapping, limits, the Clay values and the hook; `test/tools/test_build_catalogs.py`
and `test_build_catalog_index.py` cover the builder (provider, 512 limit, position in the
registry, the index file). The emulator case `ui-favorites` covers add and remove, the persist
write counts, persistence across restarts, edits made in Clay, the phone being offline (muted)
and a favorite whose catalog is hidden.

---

## 9. User Interface

### 9.1 Principles

* Az/El dominates: the largest practical font, centered, **black on white** by default.
* Secondary information is small, sits at the edges, and can be turned off.
* No menus on the watch. All configuration is done on the phone.
* Layout metrics and drawing are in `src/c/ui/main_window.c`, selected per platform at compile time
  (`PBL_DISPLAY_WIDTH/HEIGHT`, `PBL_ROUND`). The main screen and banner share a custom canvas layer;
  status icons are drawn as Pebble Draw Command (PDC) images. Fine-tuning is done from emulator
  screenshots.

### 9.2 Main screen — Pebble Time 2 (emery, 200×228)

![emery main screen, and with 12-hour clock and local weather](images/sheets/emery_main_screens.png)

| Region (y, px) | Content | Font |
|---|---|---|
| Status bar (0–24) | Local time (left); temperature and status icons (right) | Gothic 18 Bold; icons 25 px |
| Label | Catalog ID and common name on one line (the type label stands in for a missing name unless the catalog hides it; see below); ellipsis if too long | Gothic 24 Bold |
| Az row | `AZ` caption on the left; value right-aligned | Gothic 18 Bold; LECO 60 at 0.1°, LECO 42 at 0.01° |
| El row | `EL` caption on the left; value right-aligned, sign only if negative | Gothic 18 Bold; same value font as Az |
| Footer (200–228) | Next rise or set event (left); magnitude (right) | Gothic 18 |

* The label depends on the label mode setting (0 ID only, 1 name only, 2 ID and name). Let the shown name be the common name or, if
  there is none, the object type label (§8.3) unless the catalog hides that type (§8.2), else
  nothing. "ID only" shows the ID, or the shown name if there is no ID. "Name only" shows the
  common name, else the ID (never the type label), else the shown name. "ID and name" (the
  default) shows the ID, a colon and the shown name, for example `M13: Hercules Cluster` or
  `M92: Globular cluster`.
* The status icons are the flashlight-on indicator (§6.8) and the location status icon (§9.7). They
  appear only when those conditions are active.
* At 0.01° precision, `"359.99°"` measures about 158 px in LECO 42, which still fits within 200 px.
* The local temperature is right-aligned in the status bar, to the left of any icons. It appears only
  when "Use local weather" is on and an unexpired reading is available (§7.7). It is a
  whole number in the user's weather unit (`12°C`, `54°F`).
* The footer shows only the next event, "Rise" or "Set" with its time. It is replaced by
  "Circumpolar" or "Never rises" when that applies.
* The magnitude is labeled "Magnitude" when it fits on the footer line, and "mag" otherwise (§9.6).

### 9.3 Banner

![banner on emery and flint](images/sheets/banner_emery_flint.png)

| Row | Content | Font |
|---|---|---|
| Title | Catalog title (left); position in the catalog, e.g. `31 / 110` (right). On round screens the title is centered with the position below it | Gothic 18 Bold, 14 Bold if needed |
| Type | Object type label (§8.3); empty if hidden or if the object has no common name (the label is then in the name row) | Gothic 24 (emery, gabbro) or Gothic 18 |
| ID | Catalog ID, or the common name if there is no ID | Largest fitted font, beginning with Bitham 42 Bold |
| Name | Common name, or the type label if there is no name and the type is not hidden; up to two lines | Largest fitted Gothic 28, 24 or 18 Bold, then ellipsis |
| Preview (emery and gabbro only) | Whole-degree azimuth and elevation, plus magnitude when enabled and known, e.g. `AZ 123°  EL -4°  MAG 5.2`, at the bottom edge; hidden when current coordinates are unavailable | Fitted Gothic 18 or 14 |

  For a satellite without usable elements the preview row shows "Elements need refresh"
  (missing or too old elements), because the coordinates are unavailable (#107). The emulator tests read it from the `TEST_PREVIEW` log line.
* The banner is shown for 1.5 s after the object or catalog changes, then dismissed by a timer.
* The rows are at fixed heights for each screen size, so a missing line (no type label, no common
  name, no preview) leaves its row empty and the others do not move. The type, ID and name
  rows form one group with equal gaps between glyphs, centered between the title and the preview
  (or the bottom edge).
* On rectangular screens the title shares its row with the position: it steps down to Gothic 14
  Bold and then falls back to the catalog's short title (`# short_title:`) if it does not fit.
* The ID uses the largest font that fits the width. The name uses the largest font whose wrapped
  text fits its two-line row, then ends with an ellipsis.
* The type row is shown only when the name does not already say it. An object with a common name
  shows the type above the ID unless the catalog (§8.2) or the record (`hide_type`) hides it; an
  object with no common name shows the type label in the name row, in the name font, with the type
  row empty.
* The type label is not in the catalog data: it comes from the object's type code through `l10n`
  (§11) and is left out when the catalog hides the type (§8.2). In Brightest Stars, Sirius shows
  no type line, Rigel shows "Double star"; in Solar System, Mars shows none and Ceres shows
  "Dwarf planet".
* On emery and gabbro, a small centered AZ/EL preview appears at the bottom of the banner when
  current horizontal coordinates are available. On emery (rectangular) it sits on the same row as
  the main screen's footer text, so the text does not move when switching between them; gabbro
  keeps its own bottom row. It rounds to whole degrees and does not change the
  main screen's precision setting. When "Show magnitude" is enabled and a magnitude is known, the
  same line also shows it to one decimal place. Other devices omit this line to preserve banner
  spacing; missing coordinates simply hide the preview without adding a warning.
* While the banner is open, holding Up or Down repeats object steps. The next repeat is scheduled
  only after the previous step finishes, so slow calculations cannot queue steps that continue
  after release. Pebble apps are single-threaded, so the indicator must be drawn before a blocking
  calculation starts. Platforms other than emery and gabbro therefore show `...` before every
  uncached Solar System step; emery and gabbro show it only after an uncached calculation has
  taken over 100 ms. While `...` is shown, the step replaces the preview and calculates one
  position per timer callback so a release can cancel a held repeat. A single press always
  completes its step. After a selection settles, an idle prefetch fills the solar cache for the
  next and previous entries (after rise/set sampling, never during a transition or a held
  repeat), so a single press to a neighbour normally skips both the calculation and the `...`
  indicator (the indicator still appears when the neighbour is not cached, for example after the
  cache expired or when filters skip past it). Only the main screen shows rise/set, so sampling
  waits until the button is released and any banner has closed; a job that a banner interrupts
  restarts when the banner closes, so rise/set appears shortly after the main screen returns.
  Sampling and the periodic position refresh also wait until a screen transition (object or
  catalog slide, banner open or close) has finished: with animations on, sampling starts 300 ms
  after it is scheduled, and a job or refresh that is still due during a transition retries every
  40 ms, so heavy calculations do not drop animation frames.
* The same canvas shows short confirmations such as "Updating location...", "Flashlight on" and
  "Flashlight off".
* The object/catalog banner can be turned off in settings (UX-7). The short confirmations are always
  shown, briefly (1 s), because they acknowledge a hidden gesture.

**Screen state and transitions.** The coordinator (`update_display`) fills one `ScreenState`
(`src/c/ui/main_window.h`) and passes it to `ui_update`, which copies it by value into one of two
`s_snapshots` so the outgoing screen can still be drawn while the next is built. A screen is
drawn either as the main screen or as a banner, so the two share storage in a union: the label,
azimuth, elevation, error markers, rise/set and magnitude are valid only while `banner` is false
(`update_display` fills them only then), the banner text (catalog title, short title, ID, name,
AZ/EL preview) only while it is true, and a banner's `banner_message` (128 B) shares storage with
the object texts (`has_message` says which). The strings are copied in, so a snapshot is a struct
copy and holds no pointers except to static `l10n` strings (`reason`, `banner_type`). The three
`ScreenState` buffers (the coordinator's, the shown screen and the one a transition replaces) are
288 B each (416 B before issue #120 moved the label and coordinates into the union). The
`TEST_SCREEN` and `TEST_DETAIL` capture lines print the label, coordinates, markers, rise/set and
magnitude as empty while a banner is shown; `test/emulator/store_screenshots.py` checks a banner
scene's label and coordinates on the main screen after the banner closes. Durations and curves of the four transitions are in the
`s_transition_timing` table; the runtime "animations" setting still turns them off.

### 9.4 Main screen — Pebble 2 Duo (flint, 144×168) and Round 2 (gabbro, 260×260)

![main screen on flint and gabbro, and with 12-hour clock and local weather](images/sheets/flint_gabbro_main_screens.png)

| Region | flint | gabbro |
|---|---|---|
| Status line | Time, temperature, icons (Gothic 18 Bold; icons 18 px) | Time, temperature, one icon, centered (Gothic 18 Bold) |
| Label | ID and name, or type label (Gothic 18 Bold) | ID and name, centered on one line with ellipsis (Gothic 24 Bold) |
| Az/El captions | Top left of each row (Gothic 14 Bold), followed by the error label | Centered above each value (Gothic 14 Bold), centered together with the label |
| Az/El values | Right-aligned (LECO 38 Bold) | Centered (LECO 60 at 0.1°, LECO 42 at 0.01°) |
| Footer | Next event; `mag` (Gothic 18) | Next event and `Magnitude`, centered (Gothic 18) |

* **Flint** shows the same information as emery, with the magnitude abbreviated to "mag". The
  temperature fits in the status bar in both time formats. At 0.01° precision the font ladder (§9.5) steps down so the text fits in 144 px.
* **Gabbro** always shows Az/El, centered (the core requirement). The round layout centers the time
  (and temperature on displays at least 200 px wide) above the object label. It displays the rise/set
  and magnitude footer only when they fit; it does not dynamically drop a sequence of fields as
  proposed. One icon is shown: the highest-priority status icon, otherwise the flashlight icon.
* A satellite's footer shows the next AOS or LOS instead of rise/set (§9.6) and no magnitude. On
  gabbro it is one centered line in a width of the screen width minus 120 px (the circle is
  narrow at the footer). A geosynchronous satellite that stays above the horizon shows
  "Geosynchronous" there in place of the pass (§7.12), "Never rises" when it stays below.
* **Basalt/diorite** use the flint layout. **Chalk** (180×180 round) uses the gabbro layout with
  LECO 38 Bold, no footer and no temperature.

### 9.5 Font ladder (largest that fits)

All platforms distribute the space around and between the AZ/EL captions and readings using
the catalog label and numeric font's visible height, rather than fixed row positions. With no
footer, Chalk uses an inset from the bottom to keep the readings inside the circular display.
The clock, temperature, and icons share a vertical center in the top status row. Where present,
footer text is vertically centered; Gabbro centers the visible one- or two-line block.

Emery and Gabbro use LECO 60 Regular at 0.1° when the widest azimuth fits, and LECO 42 otherwise, including
at 0.01°. On other platforms the app picks the first font in the ladder whose rendered width
(`graphics_text_layout_get_content_size`) fits the Az/El row:

| Platform | Ladder (largest → smallest) |
|---|---|
| flint / basalt / diorite | LECO 38 Bold → LECO 32 Bold → LECO 28 Light |
| chalk | LECO 38 Bold → LECO 32 Bold |

The ladder is evaluated once, when the layout is built or the coordinate precision changes, and
never on each tick or when the error label appears. The widest string depends only on the
precision (`359.99°` or `359.9°`), so the digit size stays stable while values change.

**Error label.** When the estimated total error of an axis (§7.9, §6.2) exceeds half of the last
digit, its caption carries the error in parentheses after the label, in the caption font:
`AZ (±0.025)`, `EL (±0.25)`, `AZ (>10)`. The error is rounded up to the series 0.0025, 0.005,
0.01, 0.025, 0.05, 0.1, 0.25, 0.5, 1, 2.5, 5, 10° (`(>10)` above), so it stays an upper bound and
changes only at series boundaries (`astro_error_text`). It is shown when the total exceeds half the last digit
or the static error exceeds a third of it, and stays until the static error falls below 0.8 of that
third (§6.2); the hysteresis state of each axis resets on an object, location or settings
change and whenever the position is invalid. The label is an upper-bound budget, not a statistical
confidence, and the last digit may change within it. It is empty when the error is within half the
last digit, which is the normal case at 0.1° for stars and planets above the horizon.
Rectangular layouts give the caption the full row width (the caption sits above the value, so it
does not touch the right-aligned digits); round layouts center the caption and label together.

### 9.6 Number formatting

* Angles are rounded to integer tenths or hundredths of a degree according to the coordinate
  precision setting (display resolution), then formatted manually (no `%f`) by `format_fixed`
  and its siblings in `src/c/util/format.[ch]` (also the banner preview, magnitude, temperature
  and the `---.-` placeholder; `test/astro/test_format.c` checks them against the code they replaced). The digits are
  independent of the estimated error; the error is shown separately as the caption label (§9.5).
* Azimuth `0.0°…359.9°` (360.0 wraps to 0.0), not zero-padded. Elevation `-90.0°…90.0°`, with a
  sign **only when negative** (`41.7°`, `-3.2°`). Both rows share the same right alignment, so the
  decimal points line up.
* Magnitude: one decimal place (`3.4`, `−1.5`). The label is "Magnitude" if the whole footer fits in
  the available width (measured with `graphics_text_layout_get_content_size` when the layout is
  built), otherwise "mag": emery and gabbro show "Magnitude", 144 px screens show "mag". Temperature: whole degrees with unit (`12°C`, `-3°F`).
* Times (local time and rise/set) follow the system 12h/24h setting, `clock_is_24h_style()`, which is
  read at every redraw so a change takes effect immediately:
  * 24-hour: `strftime("%H:%M")` → `21:34`, `09:47`.
  * 12-hour: `strftime("%I:%M %p")` with the leading zero removed → `9:34 PM`. The AM/PM suffix is
    kept on the rise/set time because it can be up to 48 h ahead.
* Satellite passes (#107, §7.12) in the footer's event line (`format_pass`, `format_pass_none` in
  `format.c`, tested by `test/astro/test_pass_format.c`; the words are in `l10n`):
  * Above the horizon: `LOS in 4m12s` (`m:ss` under an hour, `LOS in 1h23m` under two).
  * Not yet up: `AOS in 12m34s` under an hour, `AOS in 1h23m` from one to two hours, and beyond two
    hours the clock time, `AOS 21:34`, with the weekday for a later local day (`AOS Tue 21:34`);
    12-hour: `AOS 9:34 PM`. Countdowns are floored, so they reach `0m00s` as the event happens.
  * No pass in the window: `No pass within the next 2 days`, or `30h` for a window cut by the element
    age, then `No pass in 2d`, then `No pass`; the first form that fits is used. A window below one
    hour says `No pass`. A satellite that cannot rise says `Never rises` (`STR_NEVER_RISES`).
  * The long form is replaced by the short forms that drop " in" (`AOS 12m34s`) or abbreviate
    when the measured text width does not fit (the same rule as Magnitude/mag, `fit_event`): 32 bytes
    in `ScreenState.event` plus two alternatives of 16 bytes (emery and gabbro only).
  * Refresh: a redraw every second while `m:ss` is shown, at the minute boundary for `h:mm`, and on
    the minute tick for the clock forms (§6.2).
  * Right side: the maximum elevation of the pass, `Peak elevation 67°` (whole degrees, rounded,
    `format_pass_max`), for an `AOS` or `LOS` footer whose pass peak is not behind it, kept until
    the LOS. Satellites have no magnitude, so it takes that slot (`ScreenState.magnitude` with
    `magnitude_is_max`, so the window does not prepend "Magnitude") and its fit: the long form
    `Peak elevation 67°`, else `Peak EL 67°` (EL as the screen's elevation label), else nothing, in the room left by the event. The event is fitted first
    (its shorter forms, then clipped), so a countdown is never truncated for the maximum, which is
    dropped or shortened first. Not shown for `No pass`, `Never rises` or a pass whose peak was
    passed at the search. Round (gabbro): the same two lines as the magnitude of other objects, the
    maximum above and the event below (fitted to the lower line), or the event alone on its single
    line when `Peak elevation 67°` and `Peak EL 67°` do not fit the upper one.

### 9.7 Error and status presentation (DSP-4, LOC-3)

* When the value is unknown, Az/El shows **`---.-°`**. It has the same width as a real value, so the
  layout does not jump.
* The status icon slot shows the highest-priority condition:
  **Location missing/acquiring > Clock invalid > calculation/location warning**.
  The flashlight indicator is shown next to it whenever the flashlight is on.
* Status icons are generated from the original Pebble/Rebble SVGs as PDC images at 25 px
  (Emery, Gabbro) and 18 px (Flint, Basalt, Diorite, Chalk). Each target bundles only its
  own size. The launcher icon remains a bitmap.

To regenerate the status icons, use Python 3 and the `svg2pdc.py` converter linked from
the [Pebble developer guide](https://developer.repebble.com/guides/app-resources/converting-svg-to-pdc/).
The converter and SVG checkouts are only needed for regeneration, not for `pebble build`.

```sh
git clone https://github.com/pebble-dev/iconography.git lib/iconography
git -C lib/iconography checkout --detach 27560689e947502a82dedc9354253bd85cbdc146
git clone https://github.com/pebble-examples/cards-example.git lib/cards-example
git -C lib/cards-example checkout --detach f61b461545bd01fd555525afc25f52377ed79bd7
python3 -m pip install svg.path==6.3
python3 tools/build_status_icons.py lib/iconography lib/cards-example/tools/svg2pdc.py
```

**Icon key** (shown at 3× size)

| 25 px | 18 px | Meaning | Source icon |
|:---:|:---:|---|---|
| ![location](images/icons/location_25.png) | ![location](images/icons/location_18.png) | Acquiring a location, or using the persisted fix until a fresh one arrives (shown steadily while there is no fix) | `icons/25px_Location` (Rebble) |
| ![location problem](images/icons/location_problem_25.png) | ![location problem](images/icons/location_problem_18.png) | No usable location: no fix, GPS error or permission denied | `icons/25px_Location_problem` (Rebble) |
| ![alarm clock](images/icons/alarm_clock_25.png) | ![alarm clock](images/icons/alarm_clock_18.png) | Watch clock not set | `pebbleos/Pebble_25x25_Alarm_clock` |
| ![warning](images/icons/warning_25.png) | ![warning](images/icons/warning_18.png) | Location is stale (> 75 min), GPS altitude is unknown, or position calculation is unavailable | `pebbleos/Pebble_25x25_Generic_warning` |
| ![flashlight](images/icons/backlight_25.png) | ![flashlight](images/icons/backlight_18.png) | Flashlight on (§6.8) | `pebbleos/Pebble_80x80_Backlight`, scaled down |

* Rect screens show a short reason under the placeholder ("No GPS fix", "Clock not set") in
  Gothic 18. Round screens show the icon only.
* Satellites (#107) add reasons, all with the warning icon (`STATUS_ICON_WARNING`, no new icons):
  "Elements need refresh" (no elements, or older than the age limit of §7.9; on a 144 px screen the
  text is wrapped or truncated by the footer font fit) and "Loading elements" (a blob-1 transfer is
  pending and the elements are missing or too old). `---.-°` is never caused by a satellite's motion.
  Round screens show the icon only.
* Deep-space satellites (#125) have positions like any other. A geosynchronous one has "Geosynchronous"
  in the footer (§7.12) in place of a pass countdown, like "Circumpolar" for a fixed object that
  neither rises nor sets. No pass search or AOS/LOS footer is shown while the
  elements are missing, loading or too old (§7.12).

### 9.8 Theme and backlight

| Setting | Options | Default | Platforms |
|---|---|---|---|
| Colors | Black on white / White on black | Black on white | all |
| Backlight tint | Red / System default | **Red** | **emery only** (compiled out elsewhere) |
| Flashlight (long-press Select) | Enabled / Disabled | **Enabled on emery; Disabled on all others** | all |
| Flashlight duration | 1 / 2 / 5 / 10 min | **5 min** | all |

On color displays the themes use pure `GColorBlack` and `GColorWhite` for maximum contrast. The
per-platform flashlight default is set in two places: in C (`settings_defaults()`, using
`#if defined(PBL_RGB_BACKLIGHT)`), and on the settings page (from the platform that PKJS reports via
`Pebble.getActiveWatchInfo()`), so the watch and the phone always agree.

**When the flashlight is off, the app does not touch the backlight at all.** The normal PebbleOS
behavior stays in control (a button press or wrist flick lights it for the system timeout, subject to
the user's system backlight settings). On emery only the tint is applied, so those normal backlight
events light up red.

### 9.9 Button mapping (UX-6, UX-11, LOC-6)

| Button | Action |
|---|---|
| **Down** (click) | Next object in the catalog that passes the filters |
| **Up** (click) | Previous object that passes the filters |
| **Select** (click) | Next catalog (wraps) |
| **Select** (long press, ≥ 700 ms) | **Toggle the flashlight** on or off (short vibration; banner). Does nothing if the flashlight is disabled. |
| **Down** (long press, ≥ 700 ms) | **Force a GPS refresh** (short vibration; "Updating location…" banner; the location icon shows while acquiring) |
| **Up** (long press, ≥ 700 ms) | **Add the selected object to Favorites, or remove it** (short vibration; banner "Added to Favorites" / "Removed from Favorites", §8.9). Only on the main screen: while the object banner shows its controls, Up and Down are the banner's scroll buttons and there is no long-press action |
| **Back** | Exit the app (system default; the flashlight turns off) |

### 9.10 About and Credits (phone)

The phone settings page retains the About section with the app version, nominal minor-planet
coverage (§7.5), algorithm credits (including Sonia Keys' MIT attribution), Pebble iconography
Apache-2.0 attribution, the CelesTrak satellite-orbit credit, catalog source and license credits generated from CSV metadata, the
personal/scientific-use notice (§13.2), and the repository URL.

### 9.11 Design mockups

The following are design mockups (scale 2) with sample values, not captured runtime screenshots.
The location icon and banner content are illustrative. The Emery and Gabbro interface renderings
are also shown in the [README](../README.md#interface-mockups). All images below use the same scale;
the top row shows required platforms and the bottom row older supported platforms. Chalk has no
footer or temperature (§9.4); aplite is not supported (§3.2).

**Main**

![Main on all platforms](images/sheets/main.png)

**No GPS fix**

![No GPS fix on all platforms](images/sheets/nofix.png)

**Banner**

![Banner on all platforms](images/sheets/banner.png)

![Banner rows with the object type, on emery, gabbro and flint](images/sheets/banner_object_type.png)

The second sheet is captured from the emulator with the real catalogs: the type row above the ID
when the name does not already say it, the type in the name row for an object without a common
name, and the preview at the bottom.

**0.01° mode**

![0.01° mode on 128 KB platforms](images/sheets/precise.png)

The 64 KB platforms cap displayed coordinates at 0.1° even when 0.01° is selected.

**Inverted**

![Inverted on all platforms](images/sheets/invert.png)

**12-hour clock, local weather on**

![12-hour clock and local weather enabled on all platforms](images/sheets/weather12h.png)

---

## 10. Configuration, Messaging and Persistence

### 10.1 Settings page (Clay)

`src/pkjs/config.js` defines the Clay layout and help text; `src/pkjs/index.js` instantiates Clay,
provides saved values and the last phone GPS fix, opens the generated URL in the Pebble mobile app,
and handles the returned `webviewclosed` response. Changes are applied after the user presses
**Save**. PKJS validates the submitted values, persists them to `localStorage`, and sends changed
watch settings via AppMessage. Invalid values are logged and ignored. Phone-only location fields
remain in `localStorage`; watch-relevant settings are also persisted by the C app.

| Section | Setting | Type | Default |
|---|---|---|---|
| **Catalogs** (first section) | Enabled catalogs: one checkbox per catalog, in pack order, labelled with its title. Unchecked catalogs are skipped by Select. At least one stays checked: the page script restores the last box and shows a note, PKJS ignores a submission that hides every catalog, and the watch ignores such a list. Phone key `CATALOGS` (an array of booleans, not a watch key) | checkbox group | per catalog: its `# default:` header (§8.2); RASC Finest NGC, Caldwell and IAU Constellations are off |
| | Satellites (emery and gabbro only; phone-only key `SATELLITES`: "Orbital elements are downloaded from CelesTrak."; reveals the two items below) | toggle | **off** |
| | NORAD numbers (phone-only key `SATELLITE_IDS`; comma-separated, up to 32; invalid entries are ignored and nothing valid restores the default list; hidden while off) | text | 25544, 48274, 20580, 7530, 24278, 27607, 39444, 44909, 43017, 43013, 54234, 57166, 51850, 60133 |
| | Vibrate for satellite passes (`CFG_PASS_ALERTS`; emery and gabbro only; hidden while Satellites is off; the watch alerts only for the shown satellite and not in Quiet Time, §7.12) | toggle | **on** |
| | (status, hidden while off) one line per satellite, `name (NORAD): ` then the element age (`5h old` up to 48 h, then `2.3d old`), "not found", "not fetched yet" or "internet access off in the Pebble app" | text | — |
| **Filters** | Skip objects below elevation | toggle + slider −10…60° (slider hidden while off) | **on, 0° (horizon)** |
| | Faintest magnitude | toggle + slider −2…15 (slider hidden while off; its hint says larger magnitudes are dimmer) | off (8.0) |
| **Display** | Object label | select: ID / Name / ID + Name | ID + Name |
| | Show local time | toggle | on |
| | Show next rise/set | toggle | on |
| | Show magnitude | toggle | on |
| | Show name banner when switching | toggle | on |
| | Colors | select: Black on white / White on black | Black on white |
| **Backlight** | Tint (emery only; hidden on other models) | select: Red / System | Red |
| | Flashlight ("Hold Select to toggle the flashlight on and off.") | toggle | **on (emery) / off (others)** |
| | Flashlight duration (long-press Select again to turn off early; hidden while the flashlight is off) | select: 1 / 2 / 5 / 10 min | 5 min |
| **Location** | Use phone GPS (phone-only key `USE_GPS`, the stored `manual` flag inverted; off reveals the four items below and hides the GPS note) | toggle | **on** |
| | (help text, GPS only) "Hold Down to refresh location." | text | — |
| | Latitude (°, +N) | number | **51.4778** |
| | Longitude (°, +E) | number | **−0.0015** |
| | Elevation (m) | number | **46** |
| | "Use last phone GPS fix" | button: asks PKJS for its last fix and fills the three fields | — |
| | (note, shown only after copying a fix without altitude, until GPS is turned on) "That fix has no altitude; elevation was not changed." | text | — |
| | Use local weather (temperature in the status bar, also used for refraction; here because it shares the Location permission) | toggle. Requires the weather plugin and an available Location permission; denied permission, unavailable or expired data falls back to 10°C for refraction, and the settings page warns when Location is denied. Uses the current location in GPS mode, else the saved weather location nearest the observer within 50 km; none in range clears the weather (§7.7). | on |
| **Favorites** (second section, after Catalogs) | One checkbox per favorite, in the order added, labelled `<object ID> <name> (<catalog short title>)` (the name is left out when it equals the ID) and all checked: unchecking one and saving removes it (§8.9). Empty list: the text "Hold Up on the watch to add the selected object." If the list is longer than the watch's limit: "This watch shows the first <limit>." Phone key `FAVORITES` (an array of booleans, not a watch key) | checkbox group | the phone's list |
| **Advanced** | Show advanced settings (phone-only key `ADVANCED`; reveals the items below, so the section starts collapsed) | toggle | off |
| | Coordinate precision (the number of decimals shown; when the estimated error is larger than the last digit, it is shown next to AZ or EL, e.g. `AZ (±0.025)`; omitted on the 64 KB platforms, which use 0.1°) | select: 0.1° / 0.01° | 0.1° |
| | Atmospheric refraction | toggle | on |
| | Apply filters to Favorites (the elevation and magnitude filters also apply in Favorites and in catalogs that skip them; §8.6) | toggle, `CFG_FILTER_LISTS` | off |
| **Save** | Submit button, placed before About | submit | — |
| **About** | App version, nominal minor-planet date range, acknowledgements, catalog sources and terms (collapsed in a `<details>` block) and repository link | text | — |

Section order: Catalogs, Favorites, Filters, Display, Backlight, Location, Advanced, Save, About. The page
script (`settingsPageScript`, which receives its data through `clayConfig.meta.userData`) shows or
hides dependent items by id, following the `REVEALED_BY` table (toggle message key, item ids, and
whether they show while it is on or off; `{toggle: 'SATELLITES', ids: ['satellite-ids', 'satellite-status']}` is the satellite entry), with `item.show()` and `item.hide()` after the page is
built and whenever a toggle changes. Hidden items remain in the page, so Clay still serializes and saves their
values. The three satellite items exist only for a watch in `SATELLITE_PLATFORMS`
(`src/pkjs/index.js`); the status text is built when the page opens, which also starts a fetch of
due elements (§8.8).

**Catalog choices.** PKJS stores `catalogs: {"<id>": 0|1}` in its settings, keyed by catalog ID. A
catalog without a choice uses `default_shown` from `catalog_credits.json`, so a catalog added by a
later release follows its header default. When saved settings exist (the current key or the legacy
`astroslop.settings.v1`) but have no `catalogs` field, PKJS records only the five catalogs of the
v0.6.1 registry (`LEGACY_CATALOG_IDS` in `src/pkjs/index.js`, the same fixed IDs as
`s_legacy_ids` on the watch; a test checks both against the builder) as shown and saves. Any
other catalog, such as Caldwell, follows its header default. A new install uses the header
defaults.
PKJS sends the hidden IDs (`CFG_HIDDEN_CATALOGS`) with the settings when the watch app starts and
when a save changes the choices.

The defaults point at the Royal Observatory Greenwich (Airy Transit Circle). The manual-location
fields are kept in phone `localStorage`. PKJS turns them into a `LOCATION` message, so the watch
does not need to know about manual mode beyond a "manual" source flag. The last successful phone
GPS fix is also cached in phone `localStorage` for the settings page's "Use last phone GPS fix"
button.

### 10.2 AppMessage keys (`package.json → messageKeys`)

| Direction | Key | Type | Meaning |
|---|---|---|---|
| watch → phone | `REQ_LOCATION` | uint8 | 1 = normal, 2 = forced (long-press Down) |
| phone → watch | `JS_READY` | uint8 | PKJS is ready; watch may send the queued location request |
| | `LOC_LAT_E6`, `LOC_LON_E6` | int32 | Degrees × 10⁶ |
| | `LOC_ALT_M` | int16 | Meters |
| | `LOC_ALT_VALID` | uint8 | Whether GPS altitude is known; otherwise use sea level and show a warning |
| | `LOC_ACC_M` | uint16 | Horizontal accuracy in meters (0 = manual) |
| | `LOC_SOURCE` | uint8 | 0 = GPS, 1 = manual |
| | `LOC_TIME` | uint32 | UTC time of fix |
| | `LOC_ERROR` | uint8 | 1 = permission not yet granted (retry), 2 = permission denied, 3 = timeout/unavailable |
| | `WX_TEMP_DC` | int16 | Local air temperature in tenths of °C (sent on change while "Use local weather" is on) |
| | `WX_TEMP_UNIT` | uint8 | Display unit: 0 = °C, 1 = °F (the user's weather unit in the Pebble mobile app) |
| | `WX_EXPIRES` | uint32 | UTC seconds after which the reading is dropped: the update's `validUntilMs`, else receipt + 3 h |
| | `WX_CLEAR` | uint8 | Clear the current weather reading |
| phone → watch (settings page via PKJS) | `CFG_*` | ints | One per watch-relevant setting in §10.1 (including `CFG_FLASHLIGHT_ENABLED`, `CFG_FLASHLIGHT_MIN`) |
| test runner → watch | `TEST_CAPTURE` | uint32 | Log a one-frame renderer report for acceptance checks (README) |
| | `CFG_HIDDEN_CATALOGS` | byte array | Catalogs hidden from Select: up to 16 little-endian uint16 catalog IDs (§8.7); ID 0 is ignored, and PKJS sends `[0, 0]` alone when nothing is hidden, because a phone may drop an empty array. A catalog not listed is shown |
| phone → watch (catalogs, §8.8; emery and gabbro only: the phone sends none to other watches, which ignore them) | `CAT_DIRECTORY` | byte array | Up to 8 phone catalogs: `[count]` and 44-byte entries |
| | `CAT_BEGIN`, `CAT_CHUNK`, `CAT_END` | byte array | Start, 128-byte data chunks, and end of one blob transfer |
| | `CAT_DELETE` | byte array | `[id u16]`: remove the cached copy |
| watch → phone | `CAT_REQUEST`, `CAT_ACK` | byte array | Ask for a catalog; acknowledge each transfer message |
| | `TEST_CATALOG_FLAGS` | uint32 | Replace the loaded catalog's flags (§8.3) until a catalog is opened again; for acceptance checks |
| watch → phone (Favorites, §8.9; every platform) | `FAV_SET` | byte array | One change: `[ref(3), state(1)]`, state 1 = favorite, 0 = not. Absolute, not a toggle. The phone accepts up to 8 changes per message |
| | `FAV_REQUEST` | uint8 | 1: send the list; sent when Favorites is opened, after the unsent changes |
| phone → watch | `FAV_RESULT` | byte array | `[ref(3), status(1)]`, one per change, in order: 0 not a favorite, 1 favorite, 2 full (not added), 3 invalid reference |
| | `FAV_LIST` | byte array | `[count u8][count × ref(3)]`: the first 50 (64 KB platforms) or 100 entries; count 0 is a 1-byte array, because a phone may drop an empty one. Sent only in answer to `FAV_REQUEST` |
| | `CFG_FILTER_LISTS` | uint8 | 0/1, "Apply filters to Favorites" (§8.6) |
| | `CFG_PASS_ALERTS` | uint8 | 0/1, "Vibrate for satellite passes" (§7.12); default 1 |

The inbox and outbox are opened with 512 and 64 bytes, respectively.

### 10.3 Persistent storage (watch)

Every key is defined in `src/c/services/persist_keys.h`, which also lists the free ranges for new
features.

| Key | Content | Notes |
|---|---|---|
| 1 `SETTINGS` | `Settings` struct with version 1 | Invalid size/version/value → log a warning and use defaults (per-platform flashlight default); no migration is implemented. Fields appended after the first release (`animations`, `filter_lists`, `pass_alerts`) are optional: a struct saved before one ends at its offset and keeps the defaults for it and the fields after it (`pass_alerts` default on) |
| 2 `LOCATION` | lat/lon ×10⁶, alt, source, UTC timestamp of the fix | Used at launch (marked stale until refreshed) |
| 13 `HIDDEN_CATALOGS` | Hidden catalog count and up to 16 IDs (34 bytes, fixed size) | Separate from `Settings` (no version bump). Missing: see §8.7. Invalid or hiding every catalog: nothing hidden |
| 11 `FILTER_NOTICE_ACK` | Whether the filter notice (§8.6) was acknowledged | |
| 12 `ACTIVE_CATALOG_ID` | Catalog ID (§8.3) of the active catalog | Written with the selection |
| 0x10000 + catalog ID `SELECTION` | Last object index in that catalog | Debounced write after selection change and flush on exit; deleted when a phone catalog's blob 0 changes (§8.7, §8.8) |
| 0x20000 | Phone catalog directory: entry count (emery and gabbro only) | Written only when it changes (§8.8) |
| 0x20001 + i | Directory entry i (44 bytes) | Written only when it differs |
| 0x20100 + slot × 0x400 | Cache slot header (28 bytes) | Then chunk keys `header + 1 + blob × 0x200 + i`, 128 bytes each (§8.8) |
| 10, 100 + catalog position | Pack format 1 selection keys | Moved to the keys above and deleted at launch (§8.7) |
| 14 `FAVORITES` | Cached Favorites list: 3-byte references, up to 50 (150 B) | Written only from a received `FAV_LIST` that differs from it (§8.9) |
| 15 | Favorites references 51 to 100 (emery and gabbro only) | Used only when the list is longer than 50; deleted when it shrinks |
| 16 `FAVORITES_PENDING` | Favorites changes the phone's list does not reflect yet: `[ref(3), state(1)]` × n, at most 16 (64 B) | Written once at exit, only if it differs; deleted at exit when nothing is pending |

**Rule: write persist storage only when a value changes; debounce writes caused by user input.**
`selection_save()` reads the stored value and writes the active catalog ID and object index only
if they differ, `show_filter_banner()` clears `FILTER_NOTICE_ACK` only when a notice is pending,
the phone-catalog cache writes nothing for a directory or catalog whose checksum matches
(`selection_forget` deletes a key only if it exists), and
Favorites writes keys 14 and 15 only when a received list differs from the stored one (compared
by a checksum kept in RAM) and key 16 once at exit.
(`location.c` still writes the fix on each update and is left as it is.)

The flashlight state is **not** persisted. Every launch starts with the flashlight off.

---

## 11. Localization

* The app calls `setlocale(LC_ALL, "")` and resolves watch UI text through `l10n(StringId)` in
  `src/c/services/l10n.c`. Only a single English string table is implemented; the SDK Locale
  Framework and other locales are not.
* Date/time formatting uses `strftime()` and the watch's 12/24-hour preference.
* Numeric values use a manual formatter and a decimal point. No locale-specific number formatting
  is implemented.
* Object type labels ("Globular cluster", "Dwarf planet", …) are watch strings in the `l10n`
  table, one per type code (`STR_TYPE_*`, `l10n_object_type()`), not catalog data. A catalog
  stores only the code, and the common name stays blank if there is none.
* Catalog names and Clay settings/help text are English data/content; locale-specific catalog
  strings and settings translations remain future work.

---

## 12. Performance, Memory and Power Budgets

CPU figures below are preliminary estimates, not measured physical-watch benchmarks. App memory
and resource sizes are measured from the current SDK build. The host test suite and emulator do not
replace testing on physical watches.

### 12.1 CPU (worst case: flint, 64 MHz Cortex-M4, soft-float)

| Operation | ≈ trig calls | Estimate | Frequency |
|---|---|---|---|
| Fast path (GAST, equ→hor, parallax, refraction) | ~15 | < 1 ms | every refresh (1–60 s) |
| Star apparent place | ~40 | ~2 ms | hourly or on change |
| Planet (Earth + planet VSOP87, light-time ×2) | 130 (Neptune) to 3,100 (Mars) terms | 30–40 ms | every 60 s or on change |
| Moon (Ch. 47) | ~170 | ~8 ms | every 10 s |
| Rise/set (moving body, iterative refinement or sampled fallback) | varies | not yet characterized on physical watches | on selection/location/settings change and at 10-minute intervals |
| Satellite pass search, deep space (#125, §7.12) | GEO phase 24 evaluations; GPS-like orbits about 1,000 for a pass | emery emulator: GEO 0.25 ms per evaluation with 6 h old elements (24 in 6 ms), 0.75 ms with 13 day old ones (24 in 18 ms: the resonance integral restarts at the epoch, one 720 min step per 12 h of age); a GPS-like orbit (12 h, no resonance) 0.11 to 0.16 ms (150 evaluations in 16 to 24 ms), against 0.09 ms for the ISS. Slices of 40 evaluations keep a deep-space slice at 30 ms or less | as the search above |
| Satellite pass search (§7.12): SGP4 + rotation per evaluation | about 1,280 evaluations for an empty 48 h window, 25 to 160 when a pass is found | about 130 us per evaluation on the emery emulator, 0.17 s of compute for the full window in nine slices of 19 to 23 ms | on selection/location/settings change, every 10 minutes and at LOS |

Moving-body fallback position sampling is split across AppTimer callbacks; the final interpolation
and event search still run on the watch's event loop. Rise/set sampling and refreshes never run
while a screen transition animation is active (they re-arm a 40 ms timer until it ends), because
a planet sample of 30-40 ms inside a 200-250 ms transition drops frames (issue #94). Rise/set also
waits while a banner covers the main screen, so it never competes with banner scrolling.
Physical-watch latency and battery impact remain to be measured.

The truncated ephemeris (issue #116) evaluates one Earth series plus three planet series per
planet position: Mercury 156 + 3 × 137 = 567 terms (before 176 + 3 × 237 = 887), Venus 453
(623), Jupiter 807 (1,694), Saturn 1,143 (2,801), Uranus 975 (3,029), Neptune 438 (1,358), Mars
1,542 (1,484); the Sun, Pluto and the minor planets use Earth's 156 (176). Mars keeps 4% more terms
than before, but the float32 terms decode faster than the byte-wise doubles, so no body is
slower. Host timing of `astro_ephemeris_position` (x86-64, `-O2`, hardware floating point,
resource in memory, 2,000 calls; it shows the ratio, not watch time) before and after, measured
in one session: Sun 3.7 to 2.4 µs, Mercury 19.2 to 8.0 µs, Venus 14.5 to 6.2 µs, Mars 30.0 to
19.1 µs, Jupiter 34.1 to 10.3 µs, Saturn 57.8 to 14.0 µs, Uranus 63.9 to 12.4 µs, Neptune 27.2
to 5.8 µs, Pluto 11.3 to 4.9 µs, Vesta 5.5 to 4.0 µs; the fast path (`astro_horizontal`) is
unchanged at about 0.4 µs. On the emery emulator (debug, 20 calls per body, `time_ms`; the
emulator clock jumped by whole seconds, so the totals were corrected modulo 1 s and are
indicative only) per call: Sun 2.4 to 1.9 ms, Mercury 12 to 7 ms, Venus 8.5 to 6.0 ms, Mars 18 to
14 ms, Jupiter 20 to 9 ms, Saturn 31 to 11 ms, Uranus 39 to 10 ms, Neptune 16 to 5 ms, Pluto 6.2
to 3.3 ms.

### 12.2 Memory (flint, the tightest required platform: 64 KB code + heap)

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

### 12.3 Power

* The app invalidates a custom canvas when its screen state changes; actual drawing cost has not
  been measured on physical hardware.
* The app subscribes to `MINUTE_UNIT` only. Position updates use a single `app_timer` whose interval
  adapts to the object's motion and the display precision (§6.2), typically about 12 s at 0.1°
  and 1 s at 0.01° or near the zenith, instead of waking every second.
* Accuracy and refresh are linked: a larger static error leaves less of the half digit for drift,
  so the timer fires more often. The 0.002° ephemeris share (§7.9) would at most bring planets to
  1 s refreshes at 0.01° and about 4% more refreshes at 0.1°; with the measured constants the
  intervals are unchanged. 0.01° is expected to be used rarely and to cost battery anyway. A
  refresh runs only the fast path (< 1 ms) and a redraw; the slow path stays at 60 s.
* No background worker. Bluetooth is used about once an hour for location, plus for configuration
  and, when enabled, a message when the local temperature changes.
* Location requests use `maximumAge` of 60 s, except forced (long-press Down) refreshes.
* **The flashlight is the largest single power cost** while it is on. It is bounded by its timer
  (default 5 min, maximum 10 min), always turns off when the app exits, and is never restored at
  launch.

---

## 13. Dependencies, Data Sources and Attribution

### 13.1 Software dependencies

| Dependency | Version | License | Use |
|---|---|---|---|
| Pebble SDK (sdk-core) | 4.44 | Apache-2.0 | Build, APIs, emulator |
| Pebble tool | 5.2.0 | — (tooling, not shipped) | CLI |
| arm-none-eabi GCC + newlib | bundled with SDK | GPL (compiler, not shipped) / BSD-style (newlib) | Compiler, C library (no `libm`, §12.2) |
| fdlibm 5.3 (`e_sqrt.c`, `e_atan2.c`, `s_atan.c`) | ported into `astro_math.c` | Sun Microsystems notice ([LICENSES/fdlibm.txt](../LICENSES/fdlibm.txt)) | `astro_sqrt`, `astro_atan2` |
| Python 3 (stdlib only) | ≥ 3.8 | PSF | Build-time catalog and ephemeris tools |
| Host GCC/Clang | any C99 | — | Host unit tests (not shipped) |

`@rebble/clay` 1.1.0 is a PKJS dependency used to generate the mobile settings page. The watch
application has no third-party runtime library.

### 13.2 Data and asset sources (acknowledged in phone About and `CREDITS.md`)

| Data | Source |
|---|---|
| Algorithms | Jean Meeus, *Astronomical Algorithms*, 2nd edition (1998) |
| Planetary theory | IMCCE / Paris Observatory VSOP87D, P. Bretagnon & G. Francou (1988), via CDS VizieR VI/81 |
| Moon model | Meeus chapter 47; coefficient transcription from Sonia Keys' `meeus` implementation |
| Pluto model | Meeus chapter 37; coefficient transcription from Sonia Keys' `meeus` implementation |
| Minor-planet elements and H/G values | NASA/JPL Horizons and Small-Body Database |
| Bright stars | Yale Bright Star Catalogue, 5th revised edition, via NASA HEASARC; names from the IAU Working Group on Star Names |
| Messier objects | NASA HEASARC Messier and NGC 2000.0 tables |
| Caldwell objects | Caldwell list (P. Moore, 1995) from OpenNGC v20260501; common names from Wikipedia ("Caldwell catalogue", CC-BY-SA-4.0); positions from NASA HEASARC NGC 2000.0, and from SIMBAD at CDS for Sh2-155, the Double Cluster, Hyades and Coalsack |
| RASC Finest NGC | RASC checklist; positions and magnitudes from NASA HEASARC NGC 2000.0, with OpenNGC V magnitudes where the NGC 2000.0 value is photographic or missing |
| Constellation centers | IAU boundaries, digitized by Davenhall & Leggett, CDS VizieR VI/49 |
| Cross-checks | SIMBAD at CDS; NASA/JPL Horizons test vectors |
| Satellite orbital elements | CelesTrak (celestrak.org), GP data from the US Space Force 18th Space Defense Squadron, downloaded on the phone at the user's request (§3.5, §8.8) |
| Satellite reference trajectories | NASA/JPL Horizons (ISS -125544, HST -48; TLE-based trajectories) for the SGP4 element-age error model (§7.11); element sets from CelesTrak |
| Time | IERS leap-second notices; Espenak–Meeus ΔT polynomial |
| Optional weather | User's Pebble mobile app weather plugin |
| Status icons | PebbleOS and Rebble icons from Pebble iconography |
| Settings UI | Clay for Pebble (`@rebble/clay`) |

The phone About page acknowledges bundled data sources and states: "Catalog data are for personal
and scientific use only; review each source's terms." Catalog source text and stated terms are
generated from metadata in the registered CSV files.

### 13.3 Code and credits

The application code is MIT-licensed. Source acknowledgements are shown in the phone settings and
in `CREDITS.md`. `astro_sqrt` and `astro_atan2` in `src/c/astro/astro_math.c` are ports of fdlibm
and keep its Sun Microsystems notice (`LICENSES/fdlibm.txt`).

---

## 14. Verification Status

The following results describe the implemented baseline. Passing host tests and an SDK build do not
replace a complete emulator pass or field validation on physical watches.

| Level | Result |
|---|---|---|
| **Unit (host)** | Passed. `make -C test/astro` covers Meeus worked examples and astronomy edge cases. |
| **Reference (host)** | Passed for 66 JPL Horizons cases. Maximum observed error: 0.00152° azimuth and 0.00110° elevation. The sampled set is not a guarantee for all dates, sites or atmospheric conditions. |
| **Build** | `pebble build` passed for emery, flint, gabbro, basalt, chalk and diorite. The memory measurements are in §12.2. |
| **Tools / companion** | Python catalog/ephemeris builder tests and Node companion tests passed. Use `python3 -m unittest discover -s test/tools -v` and `node test/pkjs/companion.test.js`. |
| **Emulator** | Flint startup and an Emery Pluto display were checked. This was not a complete per-platform UI, button, permission or weather matrix. The Moon was below the default elevation filter during its attempted emulator check. |
| **Phone integration** | The user reported that the settings page loaded on an up-to-date Emery with plugins enabled. The full permission, GPS, manual-location and weather matrix has not been verified here. |
| **Field** | Not completed: physical-watch performance, battery life, backlight behavior and live sky comparisons remain outstanding. |

---

## 15. Future Enhancements and Extension Points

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

---

## 16. References

1. Meeus, J. (1998). *Astronomical Algorithms*, 2nd ed. Willmann-Bell, Richmond VA. ISBN 0-943396-61-1.
   Chapters used: 7, 10, 11, 12, 13, 15, 16, 21, 22, 23, 25, 30, 32, 33, 37, 40, 41, 45, 47; Appendix III.
2. Bretagnon, P.; Francou, G. (1988). "Planetary theories in rectangular and spherical variables. VSOP87 solutions."
   *Astronomy & Astrophysics* 202, 309–315. Data: CDS VizieR catalog VI/81.
3. Chapront-Touzé, M.; Chapront, J. (1983). "The lunar ephemeris ELP 2000." *A&A* 124, 50–62;
   and (1991) *Lunar Tables and Programs from 4000 B.C. to A.D. 8000*, Willmann-Bell.
4. Standish, E.M. "Keplerian Elements for Approximate Positions of the Major Planets." JPL SSD,
   https://ssd.jpl.nasa.gov/planets/approx_pos.html (alternative considered in D-2).
5. Hoffleit, D.; Warren, W.H. Jr. (1991). *The Bright Star Catalogue*, 5th Revised Ed. (Preliminary Version).
   Yale University Observatory. NASA HEASARC table BSC5P, https://heasarc.gsfc.nasa.gov/W3Browse/star-catalog/bsc5p.html; CDS VizieR V/50.
6. NASA HEASARC. Messier Nebulae and Star Clusters table (MESSIER), https://heasarc.gsfc.nasa.gov/W3Browse/all/messier.html;
   and NGC 2000.0 table (NGC2000) for M102 = NGC 5866. Sources: Hirshfeld, A.; Sinnott, R.W. (1985),
   *Sky Catalogue 2000.0*, Vol. 2, Sky Publishing/Cambridge University Press; Sinnott, R.W. (1988), *NGC 2000.0*.
7. IAU Working Group on Star Names. *IAU Catalog of Star Names*. https://www.iau.org/public/themes/naming_stars/
8. International Astronomical Union. *The Constellations* (official names, abbreviations and boundaries).
   https://www.iau.org/public/themes/constellations/
9. Davenhall, A.C.; Leggett, S.K. (1989). "A Catalogue of Constellation Boundary Data." CDS VizieR VI/49;
   Delporte, E. (1930). *Délimitation scientifique des constellations*. Cambridge University Press.
10. NASA/JPL Small-Body Database. https://ssd.jpl.nasa.gov/tools/sbdb_lookup.html
11. NASA/JPL Horizons System. https://ssd.jpl.nasa.gov/horizons/
12. Espenak, F.; Meeus, J. (2006). *Five Millennium Canon of Solar Eclipses*, NASA/TP-2006-214141 (ΔT polynomials).
13. IERS Bulletin C (leap seconds). https://www.iers.org/
14. Sæmundsson, T. (1986). "Atmospheric refraction." *Sky & Telescope* 72, 70.
15. Bowell, E. et al. (1989). "Application of photometric models to asteroids." In *Asteroids II*, 524–556.
16. Allen, C.W. (1973). *Astrophysical Quantities*, 3rd ed. Athlone Press (lunar magnitude).
17. Wenger, M. et al. (2000). "The SIMBAD astronomical database." *A&AS* 143, 9.
18. Pebble Developer Documentation (SDK 4.44). https://developer.repebble.com — guides used: Hardware
    Information; Backlight; Plugins (Preview); App Configuration; PebbleKit JS; Persistent Storage;
    Internationalization; System Fonts; Round App UI; Conserving Battery Life; Building for Every
    Pebble; Buttons.
19. PebbleOS source and resources. https://github.com/coredevices/PebbleOS (Apache-2.0).
20. Iconography for Pebble (PebbleOS and Rebble community icons). https://github.com/pebble-dev/iconography
    (Apache-2.0).
21. Clay for Pebble. https://github.com/pebble-dev/clay — settings-page framework used by PKJS.
22. Keys, S. `meeus`: https://github.com/soniakeys/meeus — source of the Moon and Pluto coefficient
    table transcriptions.
23. Vallado, D.A.; Crawford, P.; Hujsak, R.; Kelso, T.S. (2006). "Revisiting Spacetrack Report #3."
    AIAA 2006-6753. https://celestrak.org/publications/AIAA/2006-6753/ (SGP4 algorithm and
    verification vectors, `test/astro/data`).
