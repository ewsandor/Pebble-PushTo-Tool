[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.1 Concepts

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
