[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.5 Built-in catalog contents and sources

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
