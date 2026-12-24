[Design index](../DESIGN.md)

# 9. User Interface

## 9.1 Principles

* Az/Alt dominates: the largest practical font, centered, **black on white** by default.
* Secondary information is small, sits at the edges, and can be turned off.
* No menus on the watch. All configuration is done on the phone.
* Layout metrics and drawing are in `src/c/ui/main_window.c`, selected per platform at compile time
  (`PBL_DISPLAY_WIDTH/HEIGHT`, `PBL_ROUND`). The main screen and banner share a custom canvas layer;
  status icons and object type icons (§9.12) are drawn as Pebble Draw Command (PDC) images.

## 9.2 Main screen — Pebble Time 2 (emery, 200×228)

![emery main screen, and with 12-hour clock and local weather](../images/sheets/emery_main_screens.png)

| Region (y, px) | Content | Font |
|---|---|---|
| Status bar (0–24) | Local time (left); temperature and status icons (right) | Gothic 18 Bold; icons 25 px |
| Label | Type icon (25 px, emery and gabbro only), then catalog ID and common name on one line (the type label stands in for a missing name unless the catalog hides it); see below if too long | Gothic 24 Bold, 18 Bold |
| Az row | `AZ` caption on the left; value right-aligned | Gothic 18 Bold; LECO 60 at 0.1°, LECO 42 at 0.01° |
| Alt row | `ALT` caption on the left (`EL`, the satellite tracking term, while the target is a satellite); value right-aligned, sign only if negative | Gothic 18 Bold; same value font as Az |
| Footer (200–228) | Next rise or set event (left); magnitude (right) | Gothic 18 |

* The label depends on the label mode setting (0 ID only, 1 name only, 2 ID and name). The shown
  name is the common name or, if there is none, the object type label (§8.3) unless the catalog
  hides that type (§8.2), else nothing. "ID only" shows the ID, or the shown name if there is no ID. "Name only" shows the
  common name, else the ID (never the type label), else the shown name. "ID and name" (the
  default) shows the ID, a colon and the shown name, for example `M13: Hercules Cluster` or
  `M92: Globular cluster`.
* On emery and gabbro the type icon (§9.12) is 4 px before the label, centered on its capitals, also
  where the catalog hides the type words. Empty Favorites has no object and no icon. The 64 KB
  platforms have no icon on the main screen, so that the label keeps the full width.
* A label that does not fit beside the icon is shortened on emery and gabbro: in "ID and name"
  mode, stand-in type words are dropped first (`NGC 6781: Planetary nebula` becomes `NGC 6781`;
  `ScreenState.label_id_len`), then the font steps down to Gothic 18 Bold, then an ellipsis. The
  64 KB platforms only use the ellipsis.
* The status icons are the flashlight-on indicator (§6.8) and the status icon of §9.7. They appear
  only while their conditions are active.
* At 0.01° precision, `"359.99°"` measures about 158 px in LECO 42, which still fits within 200 px.
* The local temperature is right-aligned in the status bar, to the left of any icons. It appears only
  when "Use local weather" is on and an unexpired reading is available (§7.7), as a whole number in
  the user's weather unit (`12°C`, `54°F`).
* The footer shows only the next event, "Rise" or "Set" with its time. It is replaced by
  "Circumpolar" or "Never rises" when that applies.
* The magnitude label is "Magnitude" when it fits on the footer line, otherwise "mag" (§9.6).

## 9.3 Banner

![banner on emery and flint](../images/sheets/banner_emery_flint.png)

| Row | Content | Font |
|---|---|---|
| Title | Catalog title (left); position in the catalog, e.g. `31 / 110` (right). On round screens the title is centered with the position below it | Gothic 18 Bold, 14 Bold if needed |
| Icon (emery) | 50 px type icon (§9.12), above the ID | |
| Type | Type icon (25 px gabbro, 18 px others; not emery) and object type label (§8.3) centered as one group, or the icon alone if there is no label here. The label is empty if hidden or if the object has no common name (it is then in the name row). Above the ID; on emery below the name | Gothic 24 (emery, gabbro) or Gothic 18 |
| ID | Catalog ID, or the common name if there is no ID | Largest fitted font, beginning with Bitham 42 Bold |
| Name | Common name, or the type label if there is no name and the type is not hidden; up to two lines | Largest fitted Gothic 28, 24 or 18 Bold, then ellipsis |
| Preview (emery and gabbro only) | Whole-degree azimuth and altitude, plus magnitude when enabled and known, e.g. `AZ 123°  ALT -4°  MAG 5.2` (`EL` for `ALT` on a satellite), at the bottom edge; hidden when current coordinates are unavailable | Fitted Gothic 18 or 14 |

  For a satellite without usable elements (missing or too old) the coordinates are unavailable, so
  the preview row shows "Elements need refresh". The emulator tests read the row from the
  `TEST_PREVIEW` log line.
* The banner is shown for 1.5 s after the object or catalog changes, then dismissed by a timer.
* Rows have fixed heights for each screen size, so a missing line (no type label, no common name, no
  preview) leaves its row empty and the others do not move. Except on emery, the type, ID and name
  rows form one group with equal gaps between glyphs, centered between the title and the preview
  (or the bottom edge).
* **Emery** has the large icon above the ID and the type words below the name. There are exactly
  two positions, so that nothing moves while stepping through a catalog: one when a line follows
  the ID (name or type words) and one 32 px lower for an ID alone (Sun, planets), which would look
  top-heavy otherwise. The icon is never beside the ID and the group is not centered per object.
  When type words follow the name, the name row is 60 px instead of 76 px (two lines of Gothic 28
  or 24, three of 18), which keeps the type words clear of the preview.
* On rectangular screens the title shares its row with the position: it steps down to Gothic 14
  Bold and then falls back to the catalog's short title (`# short_title:`) if it does not fit.
* The type row is shown only when the name does not already say it. An object with a common name
  shows the type above the ID unless the catalog (§8.2) or the record (`hide_type`) hides it; an
  object with no common name shows the type label in the name row, in the name font, with the type
  row empty. The type label comes from the object's type code through `l10n` (§11), not from the
  catalog data. In Brightest Stars, Sirius shows no type line and Rigel shows "Double star"; in
  Solar System, Mars shows none and Ceres shows "Dwarf planet".
* The AZ/ALT preview is centered at the bottom of the banner on emery and gabbro only; other
  devices omit it to preserve banner spacing. On emery it sits on the same row as the main
  screen's footer text, so the text does not move between the two; gabbro keeps its own bottom row.
  It rounds to whole degrees regardless of the precision setting and adds the magnitude (one
  decimal place) when "Magnitude" is on and a magnitude is known. Missing coordinates hide the
  preview without a warning.
* While the banner is open, holding Up or Down repeats object steps. The next repeat is scheduled
  only after the previous step finishes, so slow calculations cannot queue steps that continue
  after release. Pebble apps are single-threaded, so the `...` indicator must be drawn before a
  blocking calculation starts: platforms other than emery and gabbro show it before every uncached
  Solar System step; emery and gabbro show it only after an uncached calculation has taken over
  100 ms. While `...` is shown, the step replaces the preview and calculates one position per timer
  callback so a release can cancel a held repeat. A single press always completes its step.
* After a selection settles, an idle prefetch fills the solar cache for the next and previous
  entries (after rise/set sampling, never during a transition or a held repeat), so a single press
  to a neighbor normally skips both the calculation and the `...` indicator. The indicator still
  appears when the neighbor is not cached, for example after the cache expired or when filters
  skip past it.
* Only the main screen shows rise/set, so sampling waits until the button is released and any
  banner has closed; a job that a banner interrupts restarts when the banner closes. Sampling and
  the periodic position refresh also wait until a screen transition (object or catalog slide,
  banner open or close) has finished: with animations on, sampling starts 300 ms after it is
  scheduled, and a job or refresh that is still due during a transition retries every 40 ms, so
  heavy calculations do not drop animation frames.
* The same canvas shows short confirmations such as "Updating location...", "Flashlight on" and
  "Flashlight off".
* The object/catalog banner can be turned off in settings (UX-7). The short confirmations are always
  shown, for 1 s, because they acknowledge a hidden gesture.

**Screen state and transitions.** The coordinator (`update_display`) fills one `ScreenState`
(`src/c/ui/main_window.h`) and passes it to `ui_update`, which copies it by value into one of two
`s_snapshots` so the outgoing screen can still be drawn while the next is built. A screen is
drawn either as the main screen or as a banner, so the two share storage in a union:

* The label, azimuth, altitude, error markers, rise/set and magnitude are valid only while
  `banner` is false (`update_display` fills them only then).
* The banner text (catalog title, short title, ID, name, AZ/ALT preview) is valid only while
  `banner` is true. A banner's `banner_message` (128 B) shares storage with the object texts
  (`has_message` says which).

The strings are copied in, so a snapshot is a struct copy and holds no pointers except to static
`l10n` strings (`reason`, `banner_type`). The three `ScreenState` buffers (the coordinator's, the
shown screen and the one a transition replaces) are 284 B each, or 320 B where satellites add
their footer fields. The `TEST_SCREEN` and
`TEST_DETAIL` capture lines print the label, coordinates, markers, rise/set and magnitude as empty
while a banner is shown; `test/emulator/store_screenshots.py` checks a banner scene's label and
coordinates on the main screen after the banner closes. Durations and curves of the four
transitions are in the `s_transition_timing` table; the runtime "animations" setting turns them
off.

## 9.4 Main screen — Pebble 2 Duo (flint, 144×168) and Round 2 (gabbro, 260×260)

![main screen on flint and gabbro, and with 12-hour clock and local weather](../images/sheets/flint_gabbro_main_screens.png)

| Region | flint | gabbro |
|---|---|---|
| Status line | Time, temperature, icons (Gothic 18 Bold; icons 18 px) | Time, temperature, one icon, centered (Gothic 18 Bold) |
| Label | ID and name, or type label (Gothic 18 Bold), no icon | 25 px type icon and ID and name, centered as one group (Gothic 24 Bold, then §9.2's shortening) |
| Az/Alt captions | Top left of each row (Gothic 14 Bold), followed by the error label | Centered above each value (Gothic 14 Bold), centered together with the label |
| Az/Alt values | Right-aligned (LECO 38 Bold) | Centered (LECO 60 at 0.1°, LECO 42 at 0.01°) |
| Footer | Next event; `mag` (Gothic 18) | Next event and `Magnitude`, centered (Gothic 18) |

* **Flint** shows the same information as emery, with the magnitude abbreviated to "mag". The
  temperature fits in the status bar in both time formats. Flint always shows 0.1°, as every
  64 KB platform does (§10.1).
* **Gabbro** always shows Az/Alt, centered. The round layout centers the time (and temperature on
  displays at least 200 px wide) above the object label. It displays the rise/set and magnitude
  footer only when they fit. One icon is shown: the highest-priority status icon, otherwise the
  flashlight icon.
* A satellite's footer shows the next AOS or LOS instead of rise/set (§9.6) and no magnitude. On
  gabbro it is one centered line, the screen width minus 120 px wide (the circle is narrow at the
  footer). A geosynchronous satellite that stays above the horizon shows "Geosynchronous" in place
  of the pass (§7.12), and "Never rises" when it stays below.
* **Basalt and diorite** use the flint layout. **Chalk** (180×180 round) uses the gabbro layout
  with LECO 38 Bold, no footer and no temperature.

## 9.5 Font ladder (largest that fits)

All platforms distribute the space around and between the AZ/ALT captions and readings using
the visible height of the label and numeric fonts, rather than fixed row positions. On emery the label row
is as tall as its type icon (§9.12), which is taller than the label's text.
Gabbro instead spaces its groups by visible ink: each caption is 4 px above its value, and the
gaps from the clock to the label, the label to AZ, AZ to ALT and ALT to the footer are equal at about
13 to 14 px. The footer's two lines are 8 px apart, and a one-line footer (no magnitude, a
satellite's pass, a reason) is centered in the space of two, so the readings do not move. The label
(`label_y` 40, 186 px wide from x = 37) stays at least 6 px inside the circle; it sets the top
margin (about 23 px above the clock, 19 px below the footer).
With no
footer, chalk uses an inset from the bottom to keep the readings inside the circular display.
The clock, temperature and icons share a vertical center in the top status row. Footer text, where
present, is vertically centered; gabbro's is placed as described above.

Emery and gabbro use LECO 60 Regular at 0.1° when the widest azimuth fits, and LECO 42 otherwise,
including at 0.01°. On other platforms the app picks the first font in the ladder whose rendered width
(`graphics_text_layout_get_content_size`) fits the Az/Alt row:

| Platform | Ladder (largest → smallest) |
|---|---|
| flint / basalt / diorite | LECO 38 Bold → LECO 32 Bold → LECO 28 Light |
| chalk | the same ladder, in the 40 px narrower width that round layouts allow |

The ladder is evaluated once, when the layout is built or the coordinate precision changes, and
never on each tick or when the error label appears. The widest string depends only on the
precision (`359.99°` or `359.9°`), so the digit size stays stable while values change.

**Error label.** When the estimated total error of an axis (§7.9, §6.2) exceeds half of the last
digit, its caption carries the error in parentheses after the label, in the caption font:
`AZ (±0.025)`, `ALT (±0.25)`, `AZ (>10)`. The error is rounded up to the series 0.0025, 0.005,
0.01, 0.025, 0.05, 0.1, 0.25, 0.5, 1, 2.5, 5, 10° (`(>10)` above), so it stays an upper bound and
changes only at series boundaries (`astro_error_text`). It is shown when the total exceeds half
the last digit or the static error exceeds a third of it, and stays until the static error falls
below 0.8 of that third (§6.2); the hysteresis state of each axis resets on an object, location or
settings change and whenever the position is invalid. The label is an upper-bound budget, not a
statistical confidence, and the last digit may change within it. It is empty when the error is
within half the last digit, the normal case at 0.1° for stars and planets above the horizon.
Rectangular layouts give the caption the full row width (it sits above the value, so it does not
touch the right-aligned digits); round layouts center the caption and label together.

## 9.6 Number formatting

* Angles are rounded to integer tenths or hundredths of a degree according to the coordinate
  precision setting (display resolution), then formatted manually (no `%f`) by `format_fixed`
  and its siblings in `src/c/util/format.[ch]` (also the banner preview, magnitude, temperature
  and the `---.-` placeholder; `test/astro/test_format.c` tests them). The digits are independent
  of the estimated error; the error is shown separately as the caption label (§9.5).
* Azimuth `0.0°…359.9°` (360.0 wraps to 0.0), not zero-padded. Altitude `-90.0°…90.0°`, with a
  sign **only when negative** (`41.7°`, `-3.2°`). Both rows share the same right alignment, so the
  decimal points line up.
* Magnitude: one decimal place (`3.4`, `−1.5`). The label is "Magnitude" if the whole footer fits in
  the available width (measured with `graphics_text_layout_get_content_size` when the layout is
  built), otherwise "mag": emery and gabbro show "Magnitude", 144 px screens show "mag".
* Temperature: whole degrees with unit (`12°C`, `-3°F`).
* Times (local time and rise/set) follow the system 12h/24h setting, `clock_is_24h_style()`, which is
  read at every redraw so a change takes effect immediately:
  * 24-hour: `strftime("%H:%M")` → `21:34`, `09:47`.
  * 12-hour: `strftime("%I:%M %p")` with the leading zero removed → `9:34 PM`. The AM/PM suffix is
    kept on the rise/set time because it can be up to 48 h ahead.
* Satellite passes (§7.12) in the footer's event line (`format_pass`, `format_pass_none` in
  `format.c`, tested by `test/astro/test_pass_format.c`; the words are in `l10n`):
  * Above the horizon: `LOS in 4m12s` (`m:ss` under an hour, `LOS in 1h23m` under two).
  * Not yet up: `AOS in 12m34s` under an hour, `AOS in 1h23m` from one to two hours, and beyond two
    hours the clock time, `AOS 21:34`, with the weekday for a later local day (`AOS Tue 21:34`);
    12-hour: `AOS 9:34 PM`. Countdowns are floored, so they reach `0m00s` as the event happens.
  * No pass in the window: `No pass within the next 2 days`, or `30h` for a window cut by the element
    age, then `No pass in 2d`, then `No pass`; the first form that fits is used. A window below one
    hour says `No pass`. A satellite that cannot rise says `Never rises` (`STR_NEVER_RISES`).
  * The long form is replaced by short forms that drop " in" (`AOS 12m34s`) or abbreviate when the
    measured text width does not fit (the same rule as Magnitude/mag, `fit_event`): 32 bytes in
    `ScreenState.event` plus two alternatives of 16 bytes (emery and gabbro only).
  * Refresh: a redraw every second while `m:ss` is shown, at the minute boundary for `h:mm`, and on
    the minute tick for the clock forms (§6.2).
  * Right side: the maximum elevation of the pass, `Peak elevation 67°` (whole degrees, rounded,
    `format_pass_max`), for an `AOS` or `LOS` footer whose pass peak is not behind it, kept until
    the LOS. Satellites have no magnitude, so it takes that slot (`ScreenState.magnitude` with
    `magnitude_is_max`, so the window does not prepend "Magnitude") and its fit: the long form
    `Peak elevation 67°`, else `Peak EL 67°` (EL as the screen's caption for a satellite), else nothing,
    in the room left by the event. The event is fitted first
    (its shorter forms, then clipped), so a countdown is never truncated for the maximum, which is
    dropped or shortened first. Not shown for `No pass`, `Never rises` or a pass whose peak was
    passed at the search. Round (gabbro): the same two lines as the magnitude of other objects, the
    maximum above and the event below (fitted to the lower line), or the event alone on its single
    line when `Peak elevation 67°` and `Peak EL 67°` do not fit the upper one.

## 9.7 Error and status presentation (DSP-4, LOC-3)

* When the value is unknown, Az/Alt shows **`---.-°`**. It has the same width as a real value, so the
  layout does not jump.
* The status icon slot shows the highest-priority condition:
  **Location missing/acquiring > Clock invalid > calculation/location warning**.
  The flashlight indicator is shown next to it whenever the flashlight is on.
* Status icons are generated from the original Pebble/Rebble SVGs as PDC images at 25 px
  (emery, gabbro) and 18 px (flint, basalt, diorite, chalk). Each target bundles only its
  own size. The launcher icon is a bitmap.

To regenerate the status icons, use Python 3 and the `svg2pdc.py` converter linked from
the [Pebble developer guide](https://developer.repebble.com/guides/app-resources/converting-svg-to-pdc/).
The converter and SVG checkouts are only needed for regeneration, not for `pebble build`.

```sh
git clone https://github.com/pebble-dev/iconography.git lib/iconography
git -C lib/iconography checkout --detach 27560689e947502a82dedc9354253bd85cbdc146
git clone https://github.com/pebble-examples/cards-example.git lib/cards-example
git -C lib/cards-example checkout --detach f61b461545bd01fd555525afc25f52377ed79bd7
python3 -m pip install svg.path==6.3
python3 tools/build_status_icons.py lib/iconography lib/cards-example/tools/svg2pdc.py
```

**Icon key** (shown at 3× size)

| 25 px | 18 px | Meaning | Source icon |
|:---:|:---:|---|---|
| ![location](../images/icons/location_25.png) | ![location](../images/icons/location_18.png) | Acquiring a location, or using the persisted fix until a fresh one arrives (shown steadily while there is no fix) | `icons/25px_Location` (Rebble) |
| ![location problem](../images/icons/location_problem_25.png) | ![location problem](../images/icons/location_problem_18.png) | No usable location: no fix, GPS error or permission denied | `icons/25px_Location_problem` (Rebble) |
| ![alarm clock](../images/icons/alarm_clock_25.png) | ![alarm clock](../images/icons/alarm_clock_18.png) | Watch clock not set | `pebbleos/Pebble_25x25_Alarm_clock` |
| ![warning](../images/icons/warning_25.png) | ![warning](../images/icons/warning_18.png) | Location is stale (> 75 min), GPS altitude is unknown, or position calculation is unavailable | `pebbleos/Pebble_25x25_Generic_warning` |
| ![flashlight](../images/icons/backlight_25.png) | ![flashlight](../images/icons/backlight_18.png) | Flashlight on (§6.8) | `pebbleos/Pebble_80x80_Backlight`, scaled down |

* Rect screens show a short reason under the placeholder ("No GPS fix", "Clock not set") in
  Gothic 18. Round screens show the icon only.
* Satellites add two reasons, both with the warning icon (`STATUS_ICON_WARNING`):
  "Elements need refresh" (no elements, or older than the age limit of §7.9; on a 144 px screen the
  text is wrapped or truncated by the footer font fit) and "Loading elements" (a blob-1 transfer is
  pending and the elements are missing or too old). `---.-°` is never caused by a satellite's motion.
  Round screens show the icon only.
* Deep-space satellites have positions like any other. A geosynchronous one shows "Geosynchronous"
  in the footer (§7.12) in place of a pass countdown, like "Circumpolar" for a fixed object that
  neither rises nor sets. No pass search or AOS/LOS footer is shown while the elements are missing,
  loading or too old (§7.12).

## 9.8 Theme and backlight

| Setting | Options | Default | Platforms |
|---|---|---|---|
| Colors | Black on white / White on black | Black on white | all |
| Backlight tint | Red / System default | **Red** | **emery only** (compiled out elsewhere) |
| Flashlight (long-press Select) | Enabled / Disabled | **Enabled on emery; Disabled on all others** | all |
| Duration | 1 / 2 / 5 / 10 min | **5 min** | all |

On color displays the themes use pure `GColorBlack` and `GColorWhite` for maximum contrast. The
per-platform flashlight default is set in C (`settings_defaults()`, using
`#if defined(PBL_RGB_BACKLIGHT)`) and on the settings page (from the platform that PKJS reports via
`Pebble.getActiveWatchInfo()`), so the watch and the phone agree.

**When the flashlight is off, the app does not touch the backlight.** Normal PebbleOS behavior
stays in control (a button press or wrist flick lights it for the system timeout, subject to the
user's system backlight settings). On emery only the tint is applied, so those events light up
red.

## 9.9 Button mapping (UX-6, UX-11, LOC-6)

| Button | Action |
|---|---|
| **Down** (click) | Next object in the catalog that passes the filters |
| **Up** (click) | Previous object that passes the filters |
| **Select** (click) | Next catalog (wraps) |
| **Select** (long press, ≥ 700 ms) | **Toggle the flashlight** on or off (short vibration; banner). Does nothing if the flashlight is disabled. While the object banner shows its controls, it steps to the previous catalog instead (Select click steps to the next) |
| **Down** (long press, ≥ 700 ms) | **Force a GPS refresh** (short vibration; "Updating location…" banner; the location icon shows while acquiring). On a satellite it also asks the phone to refresh the orbital elements (§8.8) |
| **Up** (long press, ≥ 700 ms) | **Add the selected object to Favorites, or remove it** (short vibration; banner "Added to Favorites" / "Removed from Favorites", §8.9). Only on the main screen: while the object banner shows its controls, Up and Down are the banner's scroll buttons and there is no long-press action |
| **Back** | Exit the app (the flashlight turns off); while the object banner shows its controls, it closes the banner instead |

## 9.10 About and Credits (phone)

The phone settings page has an About section with the app version, nominal minor-planet coverage
(§7.5), algorithm credits (including Sonia Keys' MIT attribution), the Pebble iconography
Apache-2.0 attribution, the CelesTrak satellite-orbit credit, catalog source and license credits
generated from CSV metadata, the personal/scientific-use notice (§13.2) and the repository URL.

## 9.11 Design mockups

The sheets on this page predate the object type icons (§9.12). These are design mockups (scale 2) with sample values, not captured runtime screenshots. The
location icon and banner content are illustrative. The [README](../../README.md#interface-mockups)
shows emulator screenshots of the current emery and gabbro screens, with the icons. All images use the same scale; the top row
shows required platforms and the bottom row best-effort platforms. Chalk has no footer or
temperature (§9.4); aplite is not supported (§3.2).

**Main**

![Main on all platforms](../images/sheets/main.png)

**No GPS fix**

![No GPS fix on all platforms](../images/sheets/nofix.png)

**Banner**

![Banner on all platforms](../images/sheets/banner.png)

![Banner rows with the object type, on emery, gabbro and flint](../images/sheets/banner_object_type.png)

The second sheet is captured from the emulator with the real catalogs and shows the type row,
the type in the name row, and the preview (§9.3).

**0.01° mode**

![0.01° mode on 128 KB platforms](../images/sheets/precise.png)

The 64 KB platforms cap displayed coordinates at 0.1° even when 0.01° is selected.

**Inverted**

![Inverted on all platforms](../images/sheets/invert.png)

**12-hour clock, local weather on**

![12-hour clock and local weather enabled on all platforms](../images/sheets/weather12h.png)

## 9.12 Object type icons

25 icons: the 16 catalog types (§8.3), satellite, the Sun and the seven planets. The Sun and the
planets are chosen by body, not by type; the generic "planet" (banded disc) is for any other
planet. `update_display` puts the choice in `ScreenState.type_icon`.

| Size | Stroke | Platforms | Used on |
|---|---|---|---|
| 18 px (own drawing) | 2 px (1 px constellation lines) | flint, basalt, chalk, diorite | banner |
| 25 px | 2 px | emery, gabbro | main screen; gabbro banner |
| 50 px | 3 px | emery | banner |

* Black outline and white fill, only the angles of the Pebble style guide, and one PDC resource for
  both themes (recolored like the status icons). A star is a four-point diffraction spike star (a
  five-point star would read as "favorite"); double and multiple add companions; variable is half
  filled; globular cluster and planetary nebula follow star-atlas symbols; only Saturn has large
  tilted rings (Uranus has a steep ring); constellation is Cassiopeia's W, asterism the Big Dipper,
  "other" an eyepiece view.
* The builder cuts off the blank columns at each side, so an image is as wide as its drawing and
  the 4 px gap to the text looks the same for every icon.
* Draw 2 px dots as a 1 px stroked, filled square on pixel centers: a zero-length stroke is gray on
  the antialiased platforms. Unstroked fills lose edge pixels, so stroke solid shapes.
* The icons are loaded with the status icons (`update_icons`), never while drawing: at most one
  image for the shown screen and one for the screen a transition replaces. A failed load logs
  "Could not load icon" and leaves the space empty.
* Sources are `assets/icons/types/<type>_<size>.svg`. `python3 tools/build_type_icons.py` lints
  them (angles, half-pixel grid, bounds, stroke width) and writes the committed
  `resources/icons/types/*.pdc`; `test/tools/test_type_icons.py` fails on a stale file. The
  resources are registered in `package.json` per size in the order of the builder's `NAMES`
  (type codes 0-16, Sun, Mercury to Neptune), which `main_window.c` checks at compile time.
