[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.9 Favorites

Favorites is the last built-in catalog: a list of references to objects of the other built-in
catalogs, in the order they were added. It is **on every platform**, flint included, so it is
small by design: no catalog blob, no chunked transfer, no cache slot (it does not use §8.8).
Its cost on flint is in §12.2.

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
object changes what a reference points to: the phone re-maps its list by object ID (Phone side, below), and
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
only, and a favorite from a hidden catalog still works. `favorites_reference_object()` does the
reading; custom lists use it for their reference records (§8.8).

**Long-press Up** (§9.9) on the main screen, with an object shown (an empty Favorites only
shows the hint banner, see Empty state below): a short vibration. An object that cannot be referenced
(a satellite, or any catalog from the phone) only gets the banner "Satellites not supported in Favorites" ("Not supported in Favorites"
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
rise as usual. The Advanced setting "Apply filters to Favorites and lists" (`CFG_FILTER_LISTS`,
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
  with `FAV_LIST`: `[count][refs]`, the first 50 or 100 entries of its list in the chosen sort order (Phone side, Clay, below). It sends one
  unsolicited only when a settings-page save changes the view.
* AppMessages arrive in order, so a `FAV_LIST` already includes the `FAV_SET`s sent before the
  `FAV_REQUEST`.

**Stop and wait.** The watch has one outbox message in flight. It sends the oldest `CHANGED`
entry that is not `SENT`, waits for its `FAV_RESULT` (or for the outbox to fail), then sends the
next. A `FAV_REQUEST` is sent when no change is ready or while one awaits its result; changes
still waiting are applied again over the list that answers. Changes that are not confirmed are sent
again when the phone reports `JS_READY`, when the Bluetooth connection returns, and when Favorites
is opened (a lost result or a failed outbox leaves the entry unsent, not lost). Several adds in a
row therefore cost no flash write and keep one message in flight at a time.

**`FAV_LIST` handling.** The received list replaces the RAM entries (at most the platform's
limit). `CHANGED` entries the phone has not confirmed are applied on top of it again; confirmed
ones are in the list by then. If the list differs from what keys 14 and 15 hold, they are
written (a key the shorter list no longer needs is deleted), else nothing is written. "Differs"
is decided by a 32-bit FNV-1a checksum and the length of the stored list, kept in RAM from the last read or write, so no copy of the stored list is held on the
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
* Clay (§10.1): a Favorites section, in this order: **Show on watch**, **Sort by**, the entries with checkboxes
  (unchecking and saving removes them) or an empty note, the add controls, and a note when the list
  is longer than the watch's limit.
  * **Sort by** (`FAVORITES_SORT`, phone-only setting `favoritesSort`, not sent to the watch as a
    setting): Order added (0, default), Catalog (1: built-in catalog order of `catalog_index.json`,
    then the object's index) or Name (2: case-insensitive by the label the page shows, ties in
    catalog order). The stored list always stays in the order added; the sorted *view* is derived
    from it. The page's list and the `FAV_LIST` the watch receives are both the view, so a watch
    with a limit of 50 shows the first 50 of the view, and objects added from the watch or the
    page land in their sorted place.
  * The page returns the boxes in view order as it was opened (the old sort order, even if the same
    save changes it), so PKJS maps them to entries through that view. It applies them only if their
    count equals the list's, otherwise it logs and ignores them (the list changed while the page
    was open).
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
