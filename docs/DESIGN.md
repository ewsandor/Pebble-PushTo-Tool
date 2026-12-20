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

The design is one file per section under `docs/design/`. Section numbers are stable: a reference such as
`DESIGN.md §7.9` names section 7.9, which is in the file listed below. Large sections (7, 8 and 12)
have a short index file that links one file per subsection.

1. [Purpose and Scope](#1-purpose-and-scope) (below)
2. [Requirements](design/02-requirements.md)
3. [Platform Constraints](design/03-platform-constraints.md)
4. [Implementation Decisions](design/04-implementation-decisions.md)
5. [Architecture](design/05-architecture.md)
6. [Behavior and Sequence Diagrams](design/06-behavior-and-sequence-diagrams.md)
7. [Astronomy Algorithms](design/07_00-astronomy-algorithms.md)
    - [7.1 Pointing pipeline (two-rate)](design/07_01-pointing-pipeline.md)
    - [7.2 Time \[Meeus Ch. 7, 10\]](design/07_02-time.md)
    - [7.3 Sidereal time \[Meeus Ch. 12\]](design/07_03-sidereal-time.md)
    - [7.4 Fixed objects: J2000 → apparent place](design/07_04-fixed-objects-j2000-apparent-place.md)
    - [7.5 Solar-system bodies](design/07_05-solar-system-bodies.md)
    - [7.6 Equatorial → horizontal \[Meeus Ch. 13\]](design/07_06-equatorial-horizontal.md)
    - [7.7 Atmospheric refraction \[Meeus Ch. 16\]](design/07_07-atmospheric-refraction.md)
    - [7.8 Rise and set \[Meeus Ch. 15\]](design/07_08-rise-and-set.md)
    - [7.9 Accuracy budget vs. display resolution (AST-5, #103)](design/07_09-accuracy-budget-vs-display-resolution.md)
    - [7.10 Magnitudes](design/07_10-magnitudes.md)
    - [7.11 Satellites: SGP4 and SDP4 (issues #105, #125)](design/07_11-satellites-sgp4-and-sdp4.md)
    - [7.12 Satellite passes: AOS, LOS and peak (issue #107)](design/07_12-satellite-passes-aos-los-and-peak.md)
8. [Catalog System](design/08_00-catalog-system.md)
    - [8.1 Concepts](design/08_01-concepts.md)
    - [8.2 Adding a catalog (CAT-7)](design/08_02-adding-a-catalog.md)
    - [8.3 Binary pack format (version 3, little-endian, packed)](design/08_03-binary-pack-format.md)
    - [8.4 Provider interface](design/08_04-provider-interface.md)
    - [8.5 Built-in catalog contents and sources](design/08_05-built-in-catalog-contents-and-sources.md)
    - [8.6 Filters (UX-8)](design/08_06-filters.md)
    - [8.7 Selection memory](design/08_07-selection-memory.md)
    - [8.8 Catalogs held on the phone (issue #101)](design/08_08-catalogs-held-on-the-phone.md)
    - [8.9 Favorites (issue #7)](design/08_09-favorites.md)
9. [User Interface](design/09-user-interface.md)
10. [Configuration, Messaging and Persistence](design/10-configuration-messaging-and-persistence.md)
11. [Localization](design/11-localization.md)
12. [Performance, Memory and Power Budgets](design/12_00-performance-memory-and-power-budgets.md)
    - [12.1 CPU (worst case: flint, 64 MHz Cortex-M4, soft-float)](design/12_01-cpu.md)
    - [12.2 Memory (flint, the tightest required platform: 64 KB code + heap)](design/12_02-memory.md)
    - [12.3 Power](design/12_03-power.md)
13. [Dependencies, Data Sources and Attribution](design/13-dependencies-data-sources-and-attribution.md)
14. [Verification Status](design/14-verification-status.md)
15. [Future Enhancements and Extension Points](design/15-future-enhancements-and-extension-points.md)
16. [References](design/16-references.md)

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
