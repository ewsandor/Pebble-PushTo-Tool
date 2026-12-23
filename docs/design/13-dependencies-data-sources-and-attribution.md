[Design index](../DESIGN.md)

# 13. Dependencies, Data Sources and Attribution

## 13.1 Software dependencies

| Dependency | Version | License | Use |
|---|---|---|---|
| Pebble SDK (sdk-core) | 4.44 | Apache-2.0 | Build, APIs, emulator |
| Pebble tool | 5.2.0 | — (tooling, not shipped) | CLI |
| arm-none-eabi GCC + newlib | bundled with SDK | GPL (compiler, not shipped) / BSD-style (newlib) | Compiler, C library (no `libm`, §12.2) |
| fdlibm 5.3 (`e_sqrt.c`, `e_atan2.c`, `s_atan.c`) | ported into `astro_math.c` | Sun Microsystems notice ([LICENSES/fdlibm.txt](../../LICENSES/fdlibm.txt)) | `astro_sqrt`, `astro_atan2` |
| Python 3 (stdlib only) | 3.10–3.13 | PSF | Build-time catalog and ephemeris tools |
| Node.js | 24 (CI) | MIT | PebbleKit JS tests and npm tooling (not shipped) |
| Host GCC/Clang | any C99 | — | Host unit tests (not shipped) |

`@rebble/clay` 1.1.0 is a PKJS dependency used to generate the mobile settings page. The watch
application has no third-party runtime library.

## 13.2 Data and asset sources (acknowledged in phone About and `CREDITS.md`)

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
| Complete NGC/IC catalog (bundled in the phone app) | OpenNGC v20260501, Mattia Verga and contributors (CC-BY-SA-4.0); objects also in RASC Finest NGC or Caldwell use those catalogs' data (§8.8) |
| Constellation centers | IAU boundaries, digitized by Davenhall & Leggett, CDS VizieR VI/49 |
| Cross-checks | SIMBAD at CDS; NASA/JPL Horizons test vectors |
| Satellite orbital elements | CelesTrak (celestrak.org), GP data from the US Space Force 18th Space Defense Squadron, downloaded on the phone at the user's request (§3.5, §8.8) |
| Satellite reference trajectories | NASA/JPL Horizons (ISS -125544, HST -48) for the SGP4 element-age error model (§7.11); element sets from CelesTrak |
| Time | IERS leap-second notices; Espenak–Meeus ΔT polynomial |
| Optional weather | User's Pebble mobile app weather plugin |
| Status icons | PebbleOS and Rebble icons from Pebble iconography |
| Settings UI | Clay for Pebble (`@rebble/clay`) |

The phone About page acknowledges the bundled data sources (OpenNGC with its license) and states: "Catalog data are for personal
and scientific use only; review each source's terms." Source text and terms are generated from
metadata in the registered CSV files.

## 13.3 Code and credits

The application code is MIT-licensed. Source acknowledgements are shown in the phone settings and
in `CREDITS.md`. The fdlibm ports (§13.1) keep the Sun Microsystems notice (`LICENSES/fdlibm.txt`).
