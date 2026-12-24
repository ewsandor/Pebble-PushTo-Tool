[Design index](../DESIGN.md)

# 3. Platform Constraints

Constraints come from the SDK 4.44 documentation, platform definitions, build flags and emulator
probe builds.

| Platform | Display | Shape | Colors | App RAM (code + heap) | Backlight | Support |
|---|---|---|---|---|---|---|
| **emery** (Pebble Time 2) | 200×228 | rect | 64 | 128 KB | **RGB** (`PBL_RGB_BACKLIGHT`) | Required |
| **flint** (Pebble 2 Duo) | 144×168 | rect | B/W | 64 KB | White LED | Required |
| **gabbro** (Pebble Round 2) | 260×260 | round | 64 | 128 KB | White LED | Required |
| basalt (Pebble Time) | 144×168 | rect | 64 | 64 KB | White LED | Best effort |
| chalk (Pebble Time Round) | 180×180 | round | 64 | 64 KB | White LED | Best effort |
| diorite (Pebble 2) | 144×168 | rect | B/W | 64 KB | White LED | Best effort |
| aplite (Pebble) | 144×168 | rect | B/W | **24 KB** | White LED | **Not supported** |

## 3.1 ⚠️ No hardware floating point (AST-3)

**Constraint.** The SDK compiles every platform with `-mcpu=cortex-m3 -mthumb`, a soft-float ABI, so
the FPU on flint, emery and gabbro is not used. Forcing FPU flags would depend on undocumented
firmware behavior, and these FPUs are single-precision only. `libm` is linked by default:
double-precision `sin`, `cos`, `tan`, `asin`, `acos`, `atan2`, `fmod`, `sqrt` and `floor`, including
the soft-float routines, are about **14 KB** of code (estimate). The app's complete measured
footprint is in §12.2.

**Decision.** The SDK trig lookups are not used. Measured on the emulator against double-precision
`libm`:

| Function | Max error |
|---|---|
| `sin_lookup` / `cos_lookup` | ≈ 0.0014° |
| `atan2_lookup` | **0.22°** |
| Equatorial → horizontal using lookups | **Alt 0.23°, Az·cos(Alt) 0.22°** |

**Rationale.** A 0.1° display needs a computational error below 0.05° (D-1), which the lookups do not
meet. They would not save meaningful power either: about 17 µs per tick with `libm`.

**Consequence.** The astronomy core uses double-precision soft-float math and links no `libm`
function on any platform: `src/c/astro/astro_math.[ch]` is the only home of math functions
(§12.2). The caching pipeline (§7.1) keeps the CPU cost negligible, and no work is offloaded to the
phone.

## 3.2 ⚠️ Aplite not supported (PLT-3)

**Constraint.** Aplite has 24 KB for code and heap.

**Decision.** Aplite is not in `targetPlatforms`. Basalt, chalk and diorite are supported on a best-effort
basis.

**Consequence.** Their remaining heap is limited (§12.2), and they must not change the required emery,
flint or gabbro targets.

## 3.3 ⚠️ Backlight (UX-4, UX-5, UX-11)

**Constraint.** Only **emery** has an RGB backlight (`PBL_RGB_BACKLIGHT`). The other models have
white LEDs, so a red tint is not possible on them. The Light API
(`light_enable_interaction`, `light_enable`, `light_set_color_rgb888`, `light_set_system_color`) has **no brightness control and cannot suppress the backlight**. On
white-LED models only the system settings can disable or dim it.

**Decision.** On emery the tint is **Red** (default) or **System**. The tint code is compiled only for
`PBL_RGB_BACKLIGHT`, and the settings page shows the tint only for emery. The flashlight (§6.8)
uses `light_enable()` with an `AppTimer` and works on every platform.

**Consequence.** On non-emery models the flashlight is white, which affects dark adaptation, so it is
disabled by default there. The flashlight is turned off (`light_enable(false)`) when the app exits.

## 3.4 Time source (TIM-1)

* The time source is the **watch clock** (`time()`, UTC), which the Pebble mobile app keeps synced
  with the phone.
* A typical clock error of ≤ 1 s is ≤ 0.004° of sky rotation (§7.9).
* A clock earlier than 2000-01-01 is treated as unset: Az/Alt shows `---.-°` and the Alarm clock icon
  is displayed.

## 3.5 PebbleKit JS, permissions and settings page (LOC-1, LOC-2, LOC-4, LOC-5, UX-9)

* PebbleKit JS (PKJS) runs only while the watchapp is open, and on iOS its timers do not fire while
  the Pebble mobile app is suspended. The **watch therefore drives the hourly location refresh**
  with an `AppTimer` and a request message (D-9).
* `navigator.geolocation.getCurrentPosition` may return the last known phone position when it
  times out.
* **Permissions.** SDK 4.44 builds use manifest version 2, where an app can use only the
  permissions it declares in `package.json`. The app declares `Location` and an optional
  `Internet` permission limited to one domain:

  ```json
  "usesPermissions": [
    { "name": "Location",
      "reason": "To determine the observer's location and fetch local weather to correct for atmospheric refraction",
      "required": true },
    { "name": "Internet", "parameters": { "domains": ["celestrak.org"] },
      "reason": "To download orbital elements when satellites are turned on for supported watches", "required": false }
  ]
  ```

  * **Internet (satellites).** Without `Internet` the phone cannot send anything out, so the
    app uses it only when the user turns on **Satellites** (emery and gabbro, §10.1). Each request
    carries a NORAD catalog number only, never the location. Before a fetch batch PKJS calls
    `Pebble.permissions.query('Internet/celestrak.org')` when the API exists: `denied` makes no
    request (the settings page says "internet access off in the Pebble app"); `granted`,
    `prompt` and a missing API attempt the request, and a network or permission failure is a
    temporary failure that keeps the cached elements (§8.8). Declaring `Internet` may change how
    the Pebble mobile app treats `Location`, because it can no longer assume that the app is
    offline: the install-time prompt and the wording of the Location permission may differ. This
    is unverified on a real phone.
  * Until the user answers a permission request, `getCurrentPosition` fails with
    `PERMISSION_DENIED`. The app treats this as temporary and retries (§6.4).
    `Pebble.permissions.query()` distinguishes "prompt" from "denied", and only "denied" is shown
    as "Location denied" on the watch.
  * Emulator testing: `pebble emu-permission Location --deny/--grant/--reset`.
  * **Weather permission and plugin.** The optional "Use local weather" setting subscribes to
    `weather/location` and `preferences/weather_location` through `Pebble.subscribeToSource`
    and picks the weather location for the observer (§7.7). Both sources need `Location`. This is
    separate from standard phone geolocation and depends on the Plugins preview being available
    and enabled. If the subscription API or permission is unavailable, or a reading is invalid or
    expired, no temperature is shown and refraction uses 10°C. Standard
    `navigator.geolocation.getCurrentPosition` remains the location mechanism.
  * **Manual location (LOC-4, LOC-5).** No map picker is implemented. Editable latitude, longitude
    and elevation are stored in PKJS `localStorage`; a button can copy the last saved phone GPS fix
    into the fields. The page shows the stored `manual` flag inverted, as **Use phone GPS** (page
    key `USE_GPS`, on by default), so saved settings need no migration.
  * **Settings page (UX-9).** The app uses `@rebble/clay` 1.1.0. `package.json` declares the configurable capability, not a `configPage`.
    `src/pkjs/index.js` handles `showConfiguration`, builds the layout from `src/pkjs/config.js`,
    opens it with `Pebble.openURL(clay.generateUrl())`, then reads the response on `webviewclosed`.
    The page has a **Save** action. PKJS validates and stores values in `localStorage`, sends
    watch-relevant settings over AppMessage, and responds to manual-location changes. Help text
    appears only where a control's behavior is not obvious from its label or visible on the watch
    (for example the magnitude scale, the Down long-press, refraction and the weather source).
    Sections, in order: Catalogs, Favorites, Filters, Display, Backlight, Location (GPS or manual
    coordinates, then local weather, which shares the Location permission), Advanced, **Save**,
    then About with the catalog sources and terms collapsed in a `<details>` block. Items that
    depend on a toggle carry an `id` and are hidden while it is off (`REVEALED_BY` in the page
    script): the two filter sliders, flashlight duration, the advanced items, the manual
    coordinates (shown when GPS is off) and the GPS refresh note (shown when it is on), the NGC/IC
    list and the satellite items. The Satellites help text also shows only while its toggle is on.
    Clay still saves hidden items, so their values return with the toggle.
  * **Links.** The settings page can load only the declared `Internet` domains, so a plain link to
    another site does not open. The custom lists guide link calls `Pebble.openUrl` on the page
    instead: the Pebble app shows the address and opens it in the phone's browser, with no permission.
    A Pebble app without that function follows the link. Unverified on a phone.
  * **User text on the page.** `Clay.generateUrl()` writes settings, config, components and
    `userData` unescaped into the page script with `String.replace`, so `</script>` or `$&` in a
    value breaks the page. The custom-list name and text are percent-encoded in both directions
    (custom components, `list_fields.js`), and user text is shown with `textContent` only. The
    page needs no permission for **Choose file** (a file input and `FileReader`); whether the
    Pebble app's web view opens a file chooser is unverified on a phone. The page is a data URI
    and its answer a URL; four full lists make both large, which is unverified on a phone too.

## 3.6 Fonts (UX-3)

Only the LECO numeric system fonts have monospaced digits together with `.` and `°`, so values do
not shift sideways as they change. Measured widths of `"359.9°"`: LECO 42 is 135 px and LECO 38 Bold
is 124 px. `FONT_KEY_BITHAM_42_BOLD` has proportional digits, and
`FONT_KEY_ROBOTO_BOLD_SUBSET_49` lacks `.` and `°`. The per-platform choice is in §9.5.

## 3.7 Buttons (UX-6, UX-11, LOC-6)

All gestures use the standard `window_single_click_subscribe` and `window_long_click_subscribe`
handlers (long-click delay 700 ms). With a long-click handler registered, the SDK delivers either
the single click or the long click, never both.

## 3.8 Storage and other limits

* Persistent storage is **1 MB per app** on flint, emery and gabbro (4 KB on older platforms). Each
  key costs about 12 B on top of its data (§8.8). Catalogs held on the phone (§8.8) are offered on
  emery and gabbro only, because their code does not fit the 64 KB platforms (§12.2).
* App resources can be up to **256 KB**.
* The SDK `snprintf` does not support `%f`, so numbers are formatted with fixed-point integer code
  (§9.6).
