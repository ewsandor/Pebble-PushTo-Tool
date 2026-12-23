[Design index](../DESIGN.md) · [§8 Catalog System](08_00-catalog-system.md)

# 8.8 Catalogs held on the phone

Catalogs from the phone (a custom list, satellite elements) use IDs 0x8000 to 0xFFFF and the
same version-3 blob as one pack entry (§8.3: 20-byte header with `hidden_types`, record flag
bit 0, BodyRecord type byte). Built-in IDs stop at 0x7FFF, so the two never collide. Built-in
catalogs stay in the resource pack. The watch keeps the phone's catalogs in persist storage and
reads them through the same `Catalog` API.

**Platforms: emery and gabbro only.** The code costs 4.7 KB on flint (§12.2), which does not fit
(the debug build does not link and the release build falls under the heap gate), so flint,
basalt, chalk and diorite hold no phone catalogs. `PHONE_CATALOG_PLATFORMS` in `wscript` defines
`CATALOG_PHONE` for emery and gabbro, as `SATELLITE_PLATFORMS` does for `ASTRO_SATELLITES`. App
code asks `catalog_phone_supported()` (a constant in `catalog.h`), never the macro, so the
compiler drops the loading, "Phone needed" and transfer code elsewhere. Without the macro,
`catalog_cache.c` and `catalog_sync.c` compile to empty stubs, `catalog_count()`,
`catalog_entry()`, `catalog_find()` and `catalog_open()` serve built-in catalogs only, and the
`CAT_*` messages are ignored. The phone side (`src/pkjs/index.js`, `PHONE_CATALOG_PLATFORMS`,
checked against `wscript` in `test/pkjs/companion.test.js`) sends no directory and no catalog to
a watch whose `Pebble.getActiveWatchInfo().platform` is not listed. The favorites list that the
64 KB platforms keep is a separate, much smaller mechanism (§8.9) and uses none of this cache.

Code: `src/c/catalog/catalog_cache.c` (persist cache and directory), `catalog_sync.c`
(AppMessage protocol), `catalog.c` (one read function selected by `Catalog.source`);
`src/pkjs/catalog_blob.js` (encoder) and `catalog_phone.js` (storage and sender).

**Directory.** The phone sends a directory (`CAT_DIRECTORY`) at start and whenever it changes:
`[count u8]` then up to 8 packed 44-byte entries: `id u16, provider u8, flags u8, length[2] u32,
checksum[2] u32, short_title[24]`. The second length and checksum belong to an optional second
blob per catalog (Satellite elements, below). The watch accepts
a directory only if the ID is at least 0x8000 and unique, the provider is 0 to 2 (2, satellite,
only when `astro_satellites_supported()`), the first length is not 0, and the size matches the
count; otherwise it is dropped whole. It writes only the entries that differ from the stored ones.
`catalog_count()` is the pack count plus the directory count; an index below the pack count is
built-in, otherwise a directory entry. `catalog_entry()` answers from the directory alone, so
`visibility.c` and `selection.c` keep working by ID without loading anything.

**Cache slots.** Keys `0x20000` (directory count), `0x20001 + i` (entry i), and for slot s a
header at `0x20100 + s * 0x400` with chunk `i` of blob `b` at `header + 1 + b * 0x200 + i`. The
28-byte header holds magic 0xC5, version, ID, provider, flags, a complete bitmask, a use stamp,
and each blob's length and checksum; chunks are 128 bytes. A slot is used only if its complete
bit is set. The write order is: header with the bit clear, chunks, read-back of the stored
chunks against the FNV-1a 32 checksum, then the header with the bit set. A transfer cut off at any
point, a flipped bit or a missing chunk therefore never opens. At start `catalog_cache_init()`
verifies each complete blob once and keeps the result in a RAM bitmap, and a catalog whose slot is
incomplete counts as not cached. There are 6 slots (`CATALOG_CACHE_SLOTS`: four custom lists, the NGC/IC list and the satellites); a new catalog replaces a free slot, else the least
recently used (the stamp is bumped on each open), so the open catalog's slot is never replaced.
A catalog that does not fit (blob lengths over `CATALOG_CACHE_CHUNKS` = 128 chunks of one slot,
16 KB) is refused at `CAT_BEGIN`, before anything is written or deleted, with status `TOO_LARGE`. Removing a
catalog from the directory leaves its slot until it is replaced.

**Reading.** `catalog_cache_read()` reads through one static 128-byte chunk buffer: no stack
buffer (syscalls run on the 2 KB stack, §12.2) and no heap. Records and strings that cross a
chunk boundary are read in pieces. The buffer is shared with the directory scratch entry, and a
reader that needs it first invalidates the chunk it holds.

**Opening.** `catalog_availability()` compares the directory entry with the cached header (state
fresh, stale or missing). Select steps the cursor over catalogs by `visibility_step()`. A fresh
phone catalog opens at once. Otherwise, with the phone connected, a "Loading" banner shows and an
app timer starts; the fetch begins only after the catalog stays selected `LOAD_HOLD_MS` = 1000 ms
(a further Select cancels the timer, so cycling past an uncached catalog starts no transfer and
writes nothing). On success the catalog opens. If the phone is not connected or does not answer
(5 s of silence), a stale copy opens with a "May be out of date" banner and a missing one shows
"Phone needed" ("Catalog too large" or "Catalog unavailable" if the watch or phone refused).
If the open catalog is removed from the directory the first shown catalog opens. All strings are
in `services/l10n`.

**Protocol** (stop-and-wait; byte arrays are little-endian; a chunk plus its 2-byte sequence fits
the 512-byte inbox): the watch sends `CAT_REQUEST` `[id u16, blob mask u8]`; the phone answers with
`CAT_BEGIN` `[id u16, blob u8, length u32, checksum u32]` (must equal the directory entry), then
`CAT_CHUNK` `[seq u16][up to 128 B]` (every chunk full except the last), then `CAT_END`
`[id u16, blob u8, status u8, chunks u16]`. The watch answers each with `CAT_ACK`
`[status u8, id u16, blob u8, next u16]` (`next` is 0 for BEGIN, seq + 1 for a chunk, the chunk
count for END); a nonzero status ends the transfer. An END with a nonzero status is the phone
giving up (7, it does not have the catalog). The phone resends a message after 3 s without an
ack, up to 3 tries; a repeated chunk or END is acknowledged without a second write. Status codes:
0 OK, 1 not requested, 2 too large, 3 bad data, 4 sequence, 5 write failed, 6 checksum,
7 unavailable, 8 timeout (watch only). `CAT_DELETE` `[id u16]` removes a cached copy.

**Phone side.** `catalog_blob.js` turns a catalog CSV into the builder's version-3 bytes (including `# hide_types:`,
`hide_type` and the Solar System `type` column); `test/pkjs/catalog_blob.test.js` compares them
with `tools/build_catalogs.py` on a fixture and five built-in catalogs. `catalog_phone.js` keeps the catalogs in localStorage, sends the
directory on ready and when it changes, and runs the transfers through the send queue in
`index.js`. A settings-page response holding `{"phoneCatalogs": [{"id", "csv"}], "mute": bool}`
replaces the stored catalogs (test hook; the settings page never produces one; `mute` makes the
phone ignore requests; a custom list takes its ID back at the next start or list change). The app
produces the custom lists, the NGC/IC list and satellites.

**Custom lists (phone).** `src/pkjs/lists.js` keeps up to four lists (name, shown flag, text) in
localStorage and installs each shown one as catalog `0x8001` to `0x8004` by slot: provider
`fixed`, flag `bypass_filters`, title and short title the name ("List 1"… if empty). Only the
text is kept: at every `ready` the records are built again, because an app update can move
built-in objects. That install is quiet and followed by the single directory send; a save sends
the directory only if it changed. A list that is off, empty, without a usable object or over
16,384 bytes encoded is not installed. `apply` removes only catalogs it installed, and re-adds a
later list after an earlier one that was added, so the lists keep slot order in the directory.

*Samples.* Until the user changes a list, the four slots hold the seasonal samples of
`src/pkjs/sample_lists.js`, all off, and nothing is stored. The first change stores all four
lists, so a deleted sample stays deleted. The objects were chosen for this app; no published seasonal
list with terms that allow copying was found. The season is that of the best month or season
to observe from the Northern Hemisphere on the object's page in NASA's
[Hubble Messier](https://science.nasa.gov/mission/hubble/science/explore-the-night-sky/hubble-messier-catalog/)
or [Caldwell](https://science.nasa.gov/mission/hubble/science/explore-the-night-sky/hubble-caldwell-catalog/)
catalog (winter is December to February, and so on). Objects without one (stars, other NGC objects,
and Messier objects without a page or a month, such as M57) are placed by right ascension.

*Format* (`list_parser.js`, one self-contained function, also used by the settings page). One
object per line; comma, tab or semicolon separated (per line), double-quoted fields; lines starting with `#`
and blank lines ignored. Columns `id,name,ra,dec,mag,type`; an optional header row (any order,
case-insensitive, `ra_deg`/`dec_deg` also accepted, `pm_ra_mas_yr`, `pm_dec_mas_yr` and
`hide_type` optional, unknown columns ignored). A decimal RA is in degrees, a sexagesimal one in
hours; Dec is decimal or sexagesimal degrees; curly quotes, primes, degree signs and Unicode
minus signs are accepted. Own objects follow the builder's limits (ID 31 bytes, name 63); a
missing type is `other`, and a name equal to a type label counts as no name.

Common column names of other tables are accepted (`object`, `designation`, `RAJ2000`, `DEJ2000`,
`Vmag`…), decimal hours in a column `ra_hours`, and headerless `name,ra,dec` rows (AstroHopper).
Title rows above a header that has position columns are ignored. In a table with columns the app does
not know, a known object is a reference whatever its position (published tables have typing errors),
a name cell can hold several names separated by commas, and the first of several magnitudes counts.
Decimal degrees are the convention of catalog tables, but not every program follows it: if every
decimal RA of at least five rows is below 24 and the column name gives no unit, the status says so.

*Lists of other programs.* There is no common standard, so the parser recognizes three exports by
their first line: SkySafari `.skylist` (`SkySafariObservingListVersion=`; blocks of repeated
`CatalogNumber` and `CommonName`; `EndObjectRA` in decimal hours, `EndObjectDec`), Telescopius CSV
(columns found by name, J2000 position, sexagesimal hours) and Stellarium JSON (`observingLists`;
the objects of all its lists). The first catalog number or name that is a known object becomes a
reference, whatever position the file has; otherwise the row needs a position and becomes an own
object, with an unknown type as `other` and an unreadable magnitude left out. The formats were
taken from Stellarium's source and from other open-source readers of SkySafari and Telescopius
lists, not from those vendors' documentation. OpenAstronomyLog XML, Cartes du Ciel and Argo Navis
lists are not read.

*References.* A line with one field, or with neither RA nor Dec, names a known object (its ID,
else its name; the name column is ignored when there is an ID). Case, spaces and leading zeros
are ignored. IDs match before names, over the built-in catalogs in registry order (not
Favorites), and the first catalog wins. A name of objects with different IDs is refused
("Spindle Galaxy" is M102 and NGC 3115). `C14` and `Caldwell 14` are the 14th Caldwell object,
`Messier 31` is M31. An NGC or IC number in no built-in catalog is looked up in the bundled
NGC/IC data (`lookup()` in `ngc.js`) and becomes an own record. A bare number is an error.

*Limits and reports.* The first 250 objects are used. A repeat of an object (by ID) and a bad
line are skipped and reported by line number (at most 20 lines, then a count).
The user guide and four sample lists are in `docs/custom-lists/` (`index.html`,
served by GitHub Pages from `docs/` on `main`), linked from the settings page;
`list_parser.test.js` checks that every sample line is accepted.
Tests: `test/pkjs/list_parser.test.js`, `lists.test.js`, `companion.test.js`; emulator case
`ui-custom-lists`.

**NGC/IC list (phone).** The complete NGC and IC catalogs are bundled in the phone app, and the
watch gets only the objects the user lists (**Complete NGC/IC Catalog**, §10.1).
`src/pkjs/ngc.js` owns catalog `0xFFF1` (reserved: the test hook refuses it): title and short
title "NGC/IC", provider `fixed`, flag `bypass_filters`, shown by default, object IDs `NGC 7331`
and `IC 434`, in the order typed. It builds the catalog CSV, encodes it with `catalog_blob.js`
and installs it with `catalog_phone.js`; 100 objects take under 5 KB of a 16 KB slot. While the
setting is off or the list is empty the catalog is not in the directory; turning it off keeps the
list. At `ready` it is installed before the single directory send, and a save that leaves it
unchanged sends nothing. No watch code is specific to it.

*List.* Entries are separated by commas (semicolons and new lines too), case-insensitive, with
or without a space (`NGC7331`, `ngc 7331`); a bare number is NGC. Invalid, unknown and repeated
entries are dropped silently and the first 100 are kept. The stored list is the normalized one
(`ngcIds`), so the reopened page shows what is in use.

*Data.* OpenNGC v20260501 (CC-BY-SA-4.0). `tools/fetch_catalogs.py` (`openngc_reduced`) writes
the committed `catalogs/openngc.csv` from `NGC.csv`: NGC 1 to 7840 and IC 1 to 5386 (component
entries such as `NGC1023A` are left out). A `Dup` entry is followed, through its NGC column
and otherwise its IC column, to the object it repeats and takes that object's data under its own
number; `NonEx` entries are left out. The magnitude is V only (else unknown), the name the first
of OpenNGC's common names. Types map to ours in `OPENNGC_TYPES` (`*Ass` to asterism, `Cl+N` to
open cluster, `GPair`, `GTrpl` and `GGroup` to galaxy, the nebula types to nebula, `Nova` to
star). The CSV is not registered in `catalogs.json`, so it is neither in the watch pack nor in
the Clay catalog checkboxes. `tools/build_ngc.py` (run by `wscript`) writes
`resources/generated/ngc.json` (about 160 KB, bundled into the phone JavaScript): fixed-width
records indexed by number, positions to 0.001° (proper motion does not apply), and `hide_type` by
the `type_hidden()` rule (§8.5). An object that is also in RASC Finest NGC or Caldwell takes that
catalog's position, magnitude, type, name and `hide_type`, including its duplicate number
(NGC 2244 and NGC 2239, NGC 6885 and NGC 6882), so it is the same in every list. Tests:
`test/pkjs/ngc.test.js`, `test/tools/test_build_ngc.py`.

**References.** A custom list (a fixed phone catalog with an ID below 0xFFF0; the IDs from there on
are the app's own catalogs, `catalog_is_list()`) can mix its own objects with references to objects of the
built-in catalogs, Solar System bodies included (record flag REFERENCE, §8.3).
`catalog_object()` hands such a record to `favorites_reference_object()`, the reader Favorites
uses (§8.9), so the object has its source's provider, `source_id` and `source_index`: a planet
moves, hold Up adds the object to Favorites, and the type label follows the source catalog. The
builder and the resource pack never hold references; the flag is ignored there. A reference that
cannot be read is skipped while cycling instead of ending the search. In the CSV that
`catalog_blob.js` encodes, a `ref` column holds `catalogId:index`; such a row's other columns are
ignored.

**List changes and the default object.** `catalog_cache_begin` for blob 0 of a slot whose blob 0 is
complete and whose checksum differs from the new one calls `selection_forget(id)` once the new
header is written: from that point the old list is gone even if the transfer is cut off. A first
fetch, a repeat of the same checksum and a transfer after an incomplete copy forget nothing (there
is no old list to compare). `test/astro/test_catalog_cache.c` covers it.

**Satellite elements (phone).** `src/pkjs/satellites.js` owns the satellite catalog `0xFFF0`
(provider 2, flags 7: `BYPASS_FILTERS | FAST_MOVER | HIDDEN_BY_DEFAULT`) and installs it in
`catalog_phone.js` (`setSatellite`, `removeSatellite`) only while the **Satellites** setting is on
and the watch is an emery or gabbro (`SATELLITE_PLATFORMS` in `src/pkjs/index.js`, checked against
`wscript` in `companion.test.js`). While it is off the catalog is not in the directory and the
phone fetches nothing; cached elements stay in `localStorage`. At `ready` the catalog is installed
before the single directory send. Turning satellites on in Save publishes the catalog at once
(blob 0 from the list; blob 1 only if elements are still cached) and starts the first fetch; the
directory is sent again after each fetch batch whose blob checksums changed, and unchanged
elements send nothing.

*Fetch.* One request per satellite, `https://celestrak.org/NORAD/elements/gp.php?CATNR=<n>&FORMAT=JSON`
(`XMLHttpRequest`, 15 s timeout), one at a time and at least 1 s apart. Triggers: `ready`,
opening the settings page, a blob-1 `CAT_REQUEST`, and a Save that enables satellites or changes
the list. A satellite is due when it has no elements or they were fetched more than 24 h ago,
and its last attempt (success or failure) was more than 2 h ago. Validation: the answer's
`NORAD_CAT_ID` equals the request; all numeric fields are finite; 0 <= e < 1; 0 <= inclination
<= 180°; mean motion > 0 and at most 40 rev/day; |BSTAR| < 3e38 (periods of 225 min or more are
accepted like any other; the watch uses SDP4 for them, §7.11.1, and flags bit 1 marks them); the EPOCH is parsed by hand as UTC (never
`new Date(text)`, which some engines read as local time); an epoch older than the cached one is
ignored. HTTP 404 or "No GP data found" is `not_found`. Any failure keeps the cached elements.
The name is the built-in short name of a default satellite, else the OMM `OBJECT_NAME` (at most 31
bytes of UTF-8). Cache: `localStorage` key `pebble-pushto-tool.satellites.v1` (raw OMM numbers,
fetch and attempt times, status, OMM name); entries for satellites that leave the list are
dropped. Tests: `test/pkjs/satellites.test.js`.

*Defaults and list.* Fourteen satellites: ISS 25544, Tiangong 48274, Hubble 20580, AO-7 7530, FO-29
24278, SO-50 27607, AO-73 39444, RS-44 44909, AO-91 43017, NOAA 20 43013, NOAA 21 54234, Meteor-M2 3
57166 (NOAA 15, 18 and 19 are retired and not listed) and the
geosynchronous weather satellites GOES 18 51850 and GOES 19 60133 (popular targets of amateur
reception, and the app's examples of deep-space orbits). The user list holds up to 32 NORAD
catalog numbers (§10.1). The default list applies only while the stored settings hold no `satelliteIds`:
the phone saves its whole settings object (the list included) when the settings page is saved, so
a list that was ever saved keeps what it holds, even if it equals an older default list. A
saved list gains a default satellite (such as a GOES) only by adding its NORAD catalog number or by
clearing the field, which restores the defaults. The default names (`GOES 18`, `GOES 19`) apply
wherever the numbers are listed.

*Order.* The catalog is sorted by name, case-insensitive, then by NORAD catalog number (`sortRows`); a
satellite with no name yet (outside the defaults, before its first fetch) goes last, by NORAD
catalog number. Plain code-unit comparison, not `localeCompare`, so every phone sorts alike. The defaults
read AO-7, AO-73, AO-91, FO-29, GOES 18, GOES 19, Hubble, ISS, Meteor-M2 3, NOAA 20, NOAA 21,
RS-44, SO-50, Tiangong. Blob 0 and blob 1 come from the same sorted rows, so `element_index` stays the record's
index. Selection memory is an object index (§8.7): when a new satellite's name first arrives, or
the list changes, the remembered index may point at another satellite, as for any catalog whose
contents change.

*Encoding.* Blob 0 is a version-3 catalog (title and short title "Satellites", 8-byte
SatelliteRecords, §8.3). Blob 1 is the 8-byte header plus 40-byte fixed-point ElementRecords
(angles as turns × 2³², e × 1e9, rev/day × 1e8, float32 B*), absent (length 0) when no satellite
has elements. Fixed-point error: angles 4.2e-8°, e 5e-10, mean motion 5e-9 rev/day. Blob 0
changes only when the list or a name changes.

*Transfer.* `CAT_REQUEST` mask bit 0 asks for blob 0 and bit 1 for blob 1 (both: blob 0 first; bit 2 is the
refresh request, with no blob, see Refresh triggers below),
each sent as `CAT_BEGIN/CHUNK/END` with its blob byte. A blob-1 request with no elements is
answered `CAT_END [id, 1, 7, 0, 0]` (unavailable) and starts a fetch if one is due; the directory
sent after that fetch makes the watch ask again. With elements, the cached blob 1 is sent however
old, and a refresh starts if due. The directory holds at most 8 entries: with the satellite
catalog present, stored CSV catalogs beyond the 7th are left out, and a CSV catalog may not use
id 0xFFF0.

**Satellite elements (watch).**

* Opening a catalog fetches blob 0 only. `catalog_dir_state` and `catalog_availability` judge
  freshness on blob 0 alone: a changed or missing blob 1 never makes a catalog stale ("May be out
  of date") and never triggers a blob-0 refetch. `catalog_sync_start` requests mask 0x01 at most.
* `catalog_sync_elements(index)` requests mask 0x02. The app calls it when the current object is
  a satellite and has stayed current for `LOAD_HOLD_MS` (1 s; the timer restarts at every object
  change, at a directory change and when cycling returns to the open catalog), and blob 1 is due
  (`catalog_elements_due`): the catalog's slot has a complete blob 0 and blob 1 is not complete or
  its length or checksum differs from the directory. Opening or cycling catalogs never requests
  it. There is one request at a time (none while a catalog load is pending or any transfer is in
  flight); a failed one (UNAVAILABLE 7, timeout, write error) is retried only after the next
  object change or directory change. Nothing is requested, and nothing written, when blob 1 is
  unchanged.
* Blob 1 is written into the existing slot: header write, chunks, complete mark. Blob 0's chunks
  and complete bit are not touched; a transfer cut off leaves blob 0 usable and blob 1 unused
  (its complete bit is cleared at begin). `catalog_extra_read` takes the blob-1 length from the
  cache, so a `Catalog` opened before blob 1 arrived reads it.
* Release and debug builds on emery and gabbro (`ASTRO_SATELLITES`) compute satellite positions in
  `catalog_apparent` with one static `AstroSgp4State`, rebuilt only when the 40-byte record
  changes (TT converted back to UTC with the constant offset of `astro_julian_tt`). Other
  platforms link no SGP4. `catalog_satellite_state` gives the display state: OK, NO_ELEMENTS (blob
  1 missing or VALID clear, whatever the DEEP_SPACE bit: a flag-only record is "no elements" and
  is requested again) or TOO_OLD (age above `astro_satellite_age_limit_days`, or
  `astro_satellite_deep_age_limit_days` for a period of 225 minutes or more, §7.9). A stored phone
  item with status `deep_space` (no elements) is due at once and is replaced by the next
  answer. Blob 1 is sent when any row has elements.
* The app re-requests blob 1 when the phone reconnects and the selected satellite has no usable
  elements (`satellite_needs_elements`).
* **Refresh triggers.** Request mask bit 2 (0x04) asks the phone to fetch new elements
  now. It names no blob, starts no transfer and gets no answer: new elements arrive as a changed
  directory (`catalog_sync_refresh_elements`). The watch sends it (a) once per object selection,
  when the satellite on the main screen has no elements or too old ones (`TOO_OLD`, `NO_ELEMENTS`):
  1 s after the object became current if no banner is up, otherwise when the banner closes, so
  browsing catalogs with the catalog banner never triggers it (it also waits while the cursor is
  off the open catalog or a transfer is pending); (b) on long-press Down on a satellite, 500 ms
  after the location request (the outbox is busy until then), with bit 3 (0x08) added: the phone
  then fetches the satellites of the list even if their elements are not stale. The phone
  fetches the satellites that are missing or older than 24 h; bit 3 (`trigger(true)`) also those
  that are not stale, but only if the last fetch was over 2 h ago, CelesTrak's update interval. The
  phone also fetches when satellites become enabled and at app launch when they are enabled.
* **CelesTrak's rules** (its usage policy and GP FAQ; standing constraints on the fetch design): GP
  data updates every 2 hours, one download per update is allowed, and an IP address with 50 HTTP
  errors in 2 hours goes to the firewall. So an attempt that CelesTrak answered (data or an HTTP error) is not repeated for
  2 h (`RETRY_MS`), whatever the trigger. An attempt that got no answer (timeout, network error,
  Internet permission still being asked) never reached it: the next trigger may repeat it after
  1 min (`NO_ANSWER_RETRY_MS`); the first fetch after enabling often ends this way. The first
  HTTP error other than 200 ends the batch and pauses every query for 2 h (4xx) or 15 min (5xx),
  kept across restarts (`blockedUntil`). Limit: the fetch uses JSON answers, not the CSV or
  compressed answers (smaller) that the policy prefers.
* Debug builds (`ASTRO_DEBUG`) log `SAT req 2` when a blob-1 request is sent, and
  `SAT <norad> age=<h.h>h req=<0|1> el=<deg.dd> az=<deg.dd>` once 1 s after an object change if
  blob 1 is present, and again after a blob-1 transfer ends OK (`req` = a request was sent since
  the object changed).
* A satellite does not use the rise/set search (which treats an object as a fixed star at its current
  geocentric place and would print "Circumpolar" or a false time for a satellite): its event line is
  the next-pass search of §7.12, shown as AOS or LOS (§9.6).

**Persist overhead (measured on the basalt emulator).** Persist holds 42 to 43 keys of 128 B next
to the app's own keys, 462 keys of 1 B, or 107 keys of 44 B. That is about 12 B per key and about
5.9 KB of space, more than the documented 4 KB. One 20-chunk slot (2,560 B of data plus 20 keys
and a header, about 2.8 KB) with the directory (8 entries, about 0.5 KB) needs about 3.3 KB. The
page allocation of flint, emery and gabbro (1 MB) is not characterized.

**Tests.** `test/astro/test_catalog_cache.c` (host, run with 6 slots and with 1 slot and 20
chunks) covers directory validation, transfers, write counts, restart, cut-off writes at each
step, corrupt copies, LRU, the second blob and satellites; `test_satellite_decode.c` covers the
ElementRecord conversion. The emulator case `ui-phone-catalog`
(navigation, sanity) injects catalogs through the phone test hook and checks: the catalog loads
and survives an app restart; reopening writes nothing; a re-sent directory and cycling past an
uncached catalog write nothing; an unanswered request shows "Phone needed"; the second catalog
is fetched once the phone answers again. On the other platforms the case checks that the
phone sends no directory and Select cycles the built-in catalogs only. The write count is the
`TEST_PERSIST` log line of `TEST_CAPTURE`. The emulator's Bluetooth switch (`emu-bt-connection`) is not used: with
the link down the pebble tool cannot reach the watch (no buttons, captures or logs), and turning
it on again is unreliable, so "phone out of reach" is a phone that ignores requests.

Emulator case `ui-ngc-list` (navigation, sanity) saves the settings page with the toggle on and
the list `NGC7331, IC 434, 891`, then checks that the catalog opens with those three objects in
that order, that a long Up shows "Not supported in Favorites", and that the catalog survives an
app restart without a write; on the other platforms, that nothing
appears.

Emulator case `ui-custom-lists` (navigation, sanity) saves the settings page with one list holding
an own object, Jupiter and M31, then checks that the list is the last catalog and shows the three
IDs, survives an app restart without a write, and leaves when it is turned off; on the
other platforms, that nothing appears.

Emulator case `ui-satellite-elements` (group navigation, sanity tier; emery and gabbro in full,
other platforms check the negative). The emulator's phone cannot reach CelesTrak, so the phone side
has a test-only settings-response hook (`{"satellitesTest": {"omm": [...], "mute": bool}}` in
`src/pkjs/index.js`, never produced by the settings page): it enables satellites, seeds the
satellites.js cache from the given OMM objects (ISS and Hubble fixtures, nudged per run so their
elements blob differs from any copy an earlier run left on the watch; a bare NORAD catalog number is a
satellite without elements) and publishes the catalog, with no network request. The case checks, on
the debug build (`SAT req <mask>` and `SAT <norad> age= req= el= az=` log lines): (a) with
satellites off nothing is fetched (no CelesTrak line in the log) and Select cycles only the built-in
catalogs; (b) with the phone holding satellites but no elements, cycling past the Satellites catalog
faster than the hold time requests nothing and writes nothing, and staying on it opens blob 0 only,
with no elements request; (c) with the phone muted, staying on a satellite sends exactly one `SAT
req 2`, the request times out and writes nothing, and the app keeps running; (d) with the phone
answering again, a single further `SAT req 2` follows an object change plus the 1 s hold, the
elements arrive, and a `SAT 25544` line (the ISS, the catalog's default object) with a plausible elevation and azimuth is logged and the
elements are written; (e) after an app restart the `SAT 25544` line reappears with `req=0`, no new
request is sent and `TEST_PERSIST` shows 0 writes. The release build runs only (a) and the opening
of the catalog (no SAT stub there). On flint (and basalt, chalk, diorite) the hook is accepted and
ignored: no directory arrives, Select cycles the built-ins only and `TEST_PERSIST` never appears.
A fresh emulator has no elements on the watch; later runs keep the previous run's
elements, which stay in use while the new ones are requested. A satellite whose position cannot be
computed (no elements yet) stays selectable with an unknown position, so its elements can be
requested.
