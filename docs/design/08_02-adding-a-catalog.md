[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.2 Adding a catalog (CAT-7)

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
   it.

   Optional header lines:

   * `# flags:` lists catalog flags separated by spaces or commas (`bypass_filters`,
     `fast_mover`; §8.3).
   * `# default:` is `shown` (the default) or `hidden`. A catalog hidden by default is off on a
     new install until the user turns it on in the settings (§10.1). Any other value fails the
     build.
   * `# hide_types:` lists object types (comma or space separated, names from §8.3) whose label
     the banner and main-screen label do not print, for catalogs where the label is redundant
     (`# hide_types: star` for Brightest Stars). Records keep their types. An unknown type name
     fails the build.

   A `solar_system` catalog has the columns `id,name,kind,index,type`, where `type` is an object
   type name. A fixed catalog may add a `hide_type` column: `1` hides that record's type line
   (§9.3), blank or absent shows it. Any other value fails the build, as does `1` on a record
   with no name. A missing common name is left blank. The build rejects a fixed-catalog name that
   equals an object type label (case-insensitive), because the watch shows the label itself
   (§9.3).

2. **Register** it by adding one line to `catalogs/catalogs.json`. The order of this list is the
   order in which Select cycles through catalogs. Reordering it does not affect saved selections.
   The example shows the shape only; the real registry also lists the other built-in catalogs:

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
   types, and names that equal a type label) and regenerates:

   * `resources/generated/catalogs.bin`.
   * `resources/generated/catalog_credits.json`: each catalog's `id`, `title`, `short_title`,
     `default_shown`, `source` and `license` in pack order, for the settings page.
   * `resources/generated/catalog_index.json` (`tools/build_catalog_index.py`): per catalog, in
     pack order, its ID, slug, title and the `[id, name]` of every object. The phone uses it to
     name and re-map favorites (§8.9).

   A catalog has at most 512 objects, because a favorite refers to an object by a 9-bit index
   (§8.9); the builder fails above that. The Favorites catalog (`provider: favorites`, no
   records) must be the only one of its kind and the **last** registry entry, so Select reaches it
   after every other catalog; the builder fails otherwise.

   **No C code changes are needed.** The source metadata also feeds the phone settings About page
   and `CREDITS.md`.
