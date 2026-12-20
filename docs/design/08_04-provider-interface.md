[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.4 Provider interface

There is no generic function-table provider. `catalog.h` defines the provider tags
`CATALOG_FIXED`, `CATALOG_SOLAR_SYSTEM` and `CATALOG_SATELLITE`, plus `CATALOG_FAVORITES`, which
only redirects reads (§8.9).

* `catalog_object()` decodes the record for the tag. For Favorites it resolves the reference
  through the source catalog (§8.9).
* `catalog_apparent()` dispatches by the object's own provider: fixed objects to
  `astro_fixed_apparent()`, solar-system bodies to `astro_ephemeris_position()`, satellites to
  `catalog_satellite_position` (§8.8).

Adding a provider requires changes to the record builder, the catalog decoder and the calculation
dispatch. There is no extension API.
