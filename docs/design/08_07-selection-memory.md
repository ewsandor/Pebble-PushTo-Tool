[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.7 Selection memory

The last object index for **each** catalog, and the active catalog, are persisted by **catalog ID**
(§8.1, §10.3; `src/c/services/selection.c`). Select returns to the object where the user left each
catalog, also after catalogs are added or reordered. At launch the app opens the saved active
catalog wherever it is in the pack; if the pack no longer has it, the first catalog opens.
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

**Hidden catalogs.** Select steps to the next shown catalog in pack order, wrapping, and
long-press Select while the banner is open steps to the previous one, using `catalog_entry()` (the directory entry only, not
`catalog_open`). `src/c/services/visibility.c` keeps at most 16 hidden catalog IDs in RAM. The list
is persisted under key 13 (§10.3), apart from `Settings`, and is replaced by the phone's list
(`CFG_HIDDEN_CATALOGS`, §10.2). At load:

* key 13 present: use it;
* absent, and the settings key exists (an existing install with no saved visibility list):
  hide the `HIDDEN_BY_DEFAULT` catalogs except the five of the original registry
  (`selection_is_legacy()`, the fixed ID table in `selection.c`), which stay shown so the user
  keeps what they had. Any other catalog follows its header default;
* absent, and no settings (a new install): hide the catalogs with the `HIDDEN_BY_DEFAULT` flag.

A received list must be an even number of bytes, at most 32. A list that would hide every catalog
in the pack is ignored with a warning (nothing hidden). A catalog hidden while it is on screen
stays on screen until the next Select. If the saved active catalog is hidden at launch, the next
shown catalog opens. Hiding a catalog never deletes its selection key, so a catalog shown again
returns to its last object (only `selection_forget` deletes one).

**Migration.** Selections saved under the original pack format are keyed by catalog position.
At every launch, `selection_migrate()` moves any such keys to the IDs of the catalogs at those
positions in the original registry (a fixed table in `selection.c`, checked against the builder by
`test/tools/test_build_catalogs.py`) and deletes them. A selection already saved by ID is kept.
A key that cannot be written stays and is moved at a later launch. Once the old keys are gone the
migration costs six `persist_exists` calls per launch. `test/astro/test_selection.c` covers it on the host.
