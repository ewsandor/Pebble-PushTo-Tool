[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.4 Provider interface

There is no generic function-table provider in the implementation. `catalog.h` defines three provider
tags, `CATALOG_FIXED`, `CATALOG_SOLAR_SYSTEM` and `CATALOG_SATELLITE` (plus `CATALOG_FAVORITES`,
which only redirects reads, §8.9); `catalog_object()` decodes the respective record (for Favorites
it resolves the reference through the source catalog, §8.9), and `catalog_apparent()` dispatches,
by the object's own provider, fixed objects to `astro_fixed_apparent()` or solar-system bodies to
`astro_ephemeris_position()`. Satellites are computed by `catalog_satellite_position` (§8.8). Adding a provider today requires changes to the record
builder, catalog decoder and calculation dispatch. A generic provider interface remains a possible
refactor, not a current extension API.
