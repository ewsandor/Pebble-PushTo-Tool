[Design index](../DESIGN.md)

# 10. Configuration, Messaging and Persistence

## 10.1 Settings page (Clay)

`src/pkjs/config.js` defines the Clay layout and help text; `src/pkjs/index.js` instantiates Clay,
provides saved values and the last phone GPS fix, opens the generated URL in the Pebble mobile app,
and handles the returned `webviewclosed` response. Changes are applied after the user presses
**Save**. PKJS validates the submitted values, persists them to `localStorage` and sends changed
watch settings via AppMessage. Invalid values are logged and ignored. Phone-only fields (such as
the manual location) stay in `localStorage`; the C app also persists watch-relevant settings.

| Section | Setting | Type | Default |
|---|---|---|---|
| **Catalogs** (first section) | Enabled catalogs: one checkbox per catalog except Favorites, in pack order, labelled with its title. Unchecked catalogs are skipped by Select. At least one, Favorites included, stays on: the page script restores the last box or the Favorites switch and shows a note, PKJS ignores a submission that hides every catalog, and the watch ignores such a list. Phone key `CATALOGS` (an array of booleans, not a watch key) | checkbox group | per catalog: its `# default:` header (§8.2); RASC Finest NGC, Caldwell and IAU Constellations are off |
| | Complete NGC/IC Catalog (emery and gabbro only; phone-only key `NGC`, stored as `ngc`; reveals the item below) | toggle | **off** |
| | NGC/IC numbers (phone-only key `NGC_IDS`, stored as `ngcIds`, the normalized list such as `NGC 7331`; "Comma separated (up to 100)", placeholder "NGC 7331, IC 434"; no separator line under the toggle; hidden while off; §8.8) | text | empty |
| | Satellites (emery and gabbro only; phone-only key `SATELLITES`; "Orbital elements are downloaded from CelesTrak", shown only while on; reveals the two items below) | toggle | **off** |
| | NORAD catalog numbers (phone-only key `SATELLITE_IDS`; "Comma separated (up to 32)", placeholder "Empty restores the default list"; invalid entries are ignored and nothing valid restores the default list; hidden while off) | text | 25544, 48274, 20580, 7530, 24278, 27607, 39444, 44909, 43017, 43013, 54234, 57166, 51850, 60133 |
| | Vibrate for passes (`CFG_PASS_ALERTS`; emery and gabbro only; hidden while Satellites is off; the watch alerts only for the shown satellite and not in Quiet Time, §7.12) | toggle | **on** |
| | (status, hidden while off) one line per satellite, `name (NORAD): ` then the element age (`5h old` up to 48 h, then `2.3d old`), "not found", "not downloaded yet" or "internet access off in the Pebble app"; the single line "Orbital elements not downloaded yet" while every satellite is waiting | text | — |
| **Custom lists** (third section, emery and gabbro only; §8.8) | Four lists, each: shown on the watch (phone-only key `LIST_SHOWN_1`…`4`), labelled with the list's name | toggle | off |
| | Name (`LIST_NAME_1`…`4`, percent-encoded; at most 23 bytes, empty means "List 1"…"List 4"; hidden while the list is off) | text | Example: Winter, Example: Spring, Example: Summer, Example: Fall |
| | Objects (`LIST_TEXT_1`…`4`, percent-encoded), with **Choose file** and a status line: the object count and the skipped lines (hidden while the list is off) | text box | the seasonal samples (§8.8) |
| **Filters** | Filter by elevation | toggle + slider −10…60° (slider hidden while off) | **on, 0° (horizon)** |
| | Filter by magnitude | toggle + "Limiting magnitude" slider −2…15 (slider hidden while off; its hint says larger magnitudes are fainter) | off (8) |
| **Display** | Object label | select: ID / Name / ID + Name | ID + Name |
| | Local time | toggle | on |
| | Next rise or set (omitted on chalk, which has no footer, §9.4) | toggle | on |
| | Magnitude (omitted on chalk, as above) | toggle | on |
| | Object banner | toggle | on |
| | Animations (`CFG_ANIMATIONS`; screen transitions) | toggle | on |
| | Invert colors (last: the only one off by default) | toggle (off: black on white, on: white on black) | off |
| **Backlight** | Red backlight (tint; emery only, hidden on other models; off uses the system color) | toggle | on |
| | Flashlight ("Hold Select on the watch to turn on or off", shown only while on) | toggle | **on (emery) / off (others)** |
| | Duration (long-press Select again to turn off early; hidden while the flashlight is off) | select: 1 / 2 / 5 / 10 min | 5 min |
| **Location** | Use phone GPS (phone-only key `USE_GPS`, the stored `manual` flag inverted; off reveals the four items below and hides the GPS note) | toggle | **on** |
| | (help text, GPS only) "Location is refreshed at launch and hourly. Hold Down on the watch to refresh sooner" | text | — |
| | Latitude (degrees, +N; −90…90) | number | **51.4778** |
| | Longitude (degrees, +E; −180…180) | number | **−0.0015** |
| | Elevation (meters; −500…12000; also sets the air pressure used for refraction) | number | **46** |
| | "Use last phone GPS fix" | button: asks PKJS for its last fix and fills the three fields | — |
| | (note, shown only after copying a fix without altitude, until GPS is turned on) "That fix has no altitude; elevation was not changed." | text | — |
| | Use local weather (temperature in the status bar, except on chalk, also used for refraction; here because it shares the Location permission) | toggle (on in the phone settings; the watch's own default, before it first receives settings, is off). Requires the weather plugin and an available Location permission; denied permission, unavailable or expired data falls back to 10°C for refraction, and the settings page warns when Location is denied. Uses the current location in GPS mode, else the saved weather location nearest the observer within 50 km; none in range clears the weather (§7.7). | on |
| **Favorites** (second section, after Catalogs) | Show on watch (phone key `FAVORITES_SHOWN`; stored and sent with the enabled catalogs; the rest of the section shows only while it is on) | toggle | on |
| | One checkbox per favorite, in the order added, labelled `<object ID> <name> (<catalog short title>)` (the name is left out when it equals the ID) and all checked: unchecking one and saving removes it (§8.9). "Add from catalog" carries the help "Or hold Up on the watch to add the selected object". If the list is longer than the watch's limit: "This watch shows only the first <limit> favorites." Phone key `FAVORITES` (an array of booleans, not a watch key) | checkbox group | the phone's list |
| **Advanced** | Show advanced settings (phone-only key `ADVANCED`; reveals the items below, so the section starts collapsed) | toggle | off |
| | Coordinate precision (the number of decimals shown; when the estimated error is larger than the last digit, it is shown next to AZ or EL, e.g. `AZ (±0.025)`; omitted on the 64 KB platforms, which use 0.1°) | select: 0.1° / 0.01° | 0.1° |
| | Atmospheric refraction | toggle | on |
| | Apply filters to Favorites and lists (the elevation and magnitude filters also apply in Favorites and custom lists; §8.6) | toggle, `CFG_FILTER_LISTS` | off |
| **Save** | Submit button, placed before About | submit | — |
| **About** | App version, nominal minor-planet date range, acknowledgements, catalog sources and terms (collapsed in a `<details>` block) and repository link | text | — |

Section order: Catalogs, Favorites, Custom lists, Filters, Display, Backlight, Location, Advanced, Save, About. The page
script (`settingsPageScript`, which receives its data through `clayConfig.meta.userData`) shows or
hides dependent items by id, following the `REVEALED_BY` table (toggle message key, item ids, and
whether they show while it is on or off; `{toggle: 'SATELLITES', ids: ['satellite-ids', 'satellite-pass-alerts', 'satellite-status']}`
is the satellite entry and `{toggle: 'NGC', ids: ['ngc-ids']}` the NGC/IC one), with `item.show()` and `item.hide()` after the page is built and whenever
a toggle changes. Hidden items remain in the page, so Clay still serializes and saves their
values. The script also hides the Satellites and Flashlight toggles' own descriptions while they are off.
It removes the separator lines above every item in `REVEALED_BY` and above the add-a-favorite
controls, so a control and its dependent items read as one group; the Advanced items are unrelated
settings and keep theirs. Help text is one short phrase without a full stop.
For the custom lists the script also labels each toggle with the list's name, shows the list's
fields while it is on, and writes the status line: the phone's report from the last start or Save while the
text is unchanged, else the result of `parseList` (passed in `userData` with the built-in catalog
index, and copied into the page from its source). The page has no NGC/IC data and counts every
number in range.
The three satellite items exist only for a watch in `SATELLITE_PLATFORMS`
(`src/pkjs/index.js`); the status text is built when the page opens, which also starts a fetch of
due elements (§8.8).

**Catalog choices.** PKJS stores `catalogs: {"<id>": 0|1}` in its settings, keyed by catalog ID. A
catalog without a choice uses `default_shown` from `catalog_credits.json`, so a catalog added later
follows its header default. Saved settings (the current key or the legacy
`astroslop.settings.v1`) without a `catalogs` field are treated as coming from the original
five-catalog registry: PKJS records exactly those five catalogs (`LEGACY_CATALOG_IDS` in
`src/pkjs/index.js`, the same fixed IDs as `s_legacy_ids` on the watch; a test checks both against
the builder) as shown and saves. Any
other catalog, such as Caldwell, follows its header default, as does a new install.
PKJS sends the hidden IDs (`CFG_HIDDEN_CATALOGS`) with the settings when the watch app starts and
when a save changes the choices.

**Custom lists.** PKJS stores them under its own key, `pebble-pushto-tool.lists.v1`: per list the
name, the shown flag, the text, whether its catalog is installed and the last report (§8.8).

The default manual location is the Royal Observatory Greenwich (Airy Transit Circle). The
manual-location fields are kept in phone `localStorage`. PKJS turns them into a `LOCATION` message,
so the watch needs to know about manual mode only through the "manual" source flag. The last
successful phone GPS fix is also cached in `localStorage` for the "Use last phone GPS fix" button.

## 10.2 AppMessage keys (`package.json → messageKeys`)

| Direction | Key | Type | Meaning |
|---|---|---|---|
| watch → phone | `REQ_LOCATION` | uint8 | 1 = normal, 2 = forced (long-press Down) |
| phone → watch | `JS_READY` | uint8 | PKJS is ready; watch may send the queued location request |
| | `LOC_LAT_E6`, `LOC_LON_E6` | int32 | Degrees × 10⁶ |
| | `LOC_ALT_M` | int16 | Meters |
| | `LOC_ALT_VALID` | uint8 | Whether GPS altitude is known; otherwise use sea level and show a warning |
| | `LOC_ACC_M` | uint16 | Horizontal accuracy in meters (0 = manual) |
| | `LOC_SOURCE` | uint8 | 0 = GPS, 1 = manual |
| | `LOC_TIME` | uint32 | UTC time of fix |
| | `LOC_ERROR` | uint8 | 1 = permission not yet granted (retry), 2 = permission denied, 3 = timeout/unavailable |
| | `WX_TEMP_DC` | int16 | Local air temperature in tenths of °C (sent on change while "Use local weather" is on) |
| | `WX_TEMP_UNIT` | uint8 | Display unit: 0 = °C, 1 = °F (the user's weather unit in the Pebble mobile app) |
| | `WX_EXPIRES` | uint32 | UTC seconds after which the reading is dropped: the update's `validUntilMs`, else receipt + 3 h |
| | `WX_CLEAR` | uint8 | Clear the current weather reading |
| phone → watch (settings page via PKJS) | `CFG_*` | ints | One per watch-relevant setting in §10.1 (including `CFG_FLASHLIGHT_ENABLED`, `CFG_FLASHLIGHT_MIN`) |
| | `CFG_HIDDEN_CATALOGS` | byte array | Catalogs hidden from Select: up to 16 little-endian uint16 catalog IDs (§8.7); ID 0 is ignored, and PKJS sends `[0, 0]` alone when nothing is hidden, because a phone may drop an empty array. A catalog not listed is shown |
| | `CFG_FILTER_LISTS` | uint8 | 0/1, "Apply filters to Favorites and lists" (§8.6) |
| | `CFG_PASS_ALERTS` | uint8 | 0/1, "Vibrate for passes" (§7.12); default 1 |
| phone → watch (catalogs, §8.8; emery and gabbro only: the phone sends none to other watches, which ignore them) | `CAT_DIRECTORY` | byte array | Up to 8 phone catalogs: `[count]` and 44-byte entries |
| | `CAT_BEGIN`, `CAT_CHUNK`, `CAT_END` | byte array | Start, 128-byte data chunks, and end of one blob transfer |
| | `CAT_DELETE` | byte array | `[id u16]`: remove the cached copy |
| watch → phone | `CAT_REQUEST`, `CAT_ACK` | byte array | Ask for a catalog; acknowledge each transfer message |
| watch → phone (Favorites, §8.9; every platform) | `FAV_SET` | byte array | One change: `[ref(3), state(1)]`, state 1 = favorite, 0 = not. Absolute, not a toggle. The phone accepts up to 8 changes per message |
| | `FAV_REQUEST` | uint8 | 1: send the list; sent when Favorites is opened, after the unsent changes |
| phone → watch | `FAV_RESULT` | byte array | `[ref(3), status(1)]`, one per change, in order: 0 not a favorite, 1 favorite, 2 full (not added), 3 invalid reference |
| | `FAV_LIST` | byte array | `[count u8][count × ref(3)]`: the first 50 (64 KB platforms) or 100 entries; count 0 is a 1-byte array, because a phone may drop an empty one. Sent in answer to `FAV_REQUEST`, and unasked when a settings-page save changes the list the watch would receive (§8.9) |
| test runner → watch (acceptance checks, README) | `TEST_CAPTURE` | uint32 | Log a one-frame renderer report |
| | `TEST_CATALOG_FLAGS` | uint32 | Replace the loaded catalog's flags (§8.3) until a catalog is opened again |

The inbox and outbox are opened with 512 and 64 bytes.

## 10.3 Persistent storage (watch)

Every key is defined in `src/c/services/persist_keys.h`, which also lists the free ranges for new
features.

| Key | Content | Notes |
|---|---|---|
| 1 `SETTINGS` | `Settings` struct with version 1 | Invalid size/version/value → log a warning and use defaults (per-platform flashlight default); no migration is implemented. Fields appended after the first layout (`animations`, `filter_lists`, `pass_alerts`) are optional: a struct saved before one ends at its offset and keeps the defaults for it and the fields after it (`pass_alerts` default on) |
| 2 `LOCATION` | lat/lon ×10⁶, alt, source, UTC timestamp of the fix | Used at launch (marked stale until refreshed) |
| 13 `HIDDEN_CATALOGS` | Hidden catalog count and up to 16 IDs (34 bytes, fixed size) | Separate from `Settings` (no version bump). Missing: see §8.7. Invalid or hiding every catalog: nothing hidden |
| 11 `FILTER_NOTICE_ACK` | Whether the filter notice (§8.6) was acknowledged | |
| 12 `ACTIVE_CATALOG_ID` | Catalog ID (§8.3) of the active catalog | Written with the selection |
| 0x10000 + catalog ID `SELECTION` | Last object index in that catalog | Debounced write after selection change and flush on exit; deleted when a phone catalog's blob 0 changes (§8.7, §8.8) |
| 0x20000 | Phone catalog directory: entry count (emery and gabbro only) | Written only when it changes (§8.8) |
| 0x20001 + i | Directory entry i (44 bytes) | Written only when it differs |
| 0x20100 + slot × 0x400 | Cache slot header (28 bytes) | Then chunk keys `header + 1 + blob × 0x200 + i`, 128 bytes each (§8.8) |
| 10, 100 + catalog position | Pack format 1 selection keys | Moved to the keys above and deleted at launch (§8.7) |
| 14 `FAVORITES` | Cached Favorites list: 3-byte references, up to 50 (150 B) | Written only from a received `FAV_LIST` that differs from it (§8.9) |
| 15 | Favorites references 51 to 100 (emery and gabbro only) | Used only when the list is longer than 50; deleted when it shrinks |
| 16 `FAVORITES_PENDING` | Favorites changes the phone's list does not reflect yet: `[ref(3), state(1)]` × n, at most 16 (64 B) | Written once at exit, only if it differs; deleted at exit when nothing is pending |

**Rule: write persist storage only when a value changes; debounce writes caused by user input.**
`selection_save()` reads the stored value and writes the active catalog ID and object index only
if they differ, `show_filter_banner()` clears `FILTER_NOTICE_ACK` only when a notice is pending,
the phone-catalog cache writes nothing for a directory or catalog whose checksum matches
(`selection_forget` deletes a key only if it exists), and
Favorites writes keys 14 and 15 only when a received list differs from the stored one (compared
by a checksum kept in RAM) and key 16 once at exit. The exception is `location.c`, which writes the
fix on each update.

The flashlight state is **not** persisted. Every launch starts with the flashlight off.
