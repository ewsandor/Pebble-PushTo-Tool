[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.3 Binary pack format (version 3, little-endian, packed)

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
