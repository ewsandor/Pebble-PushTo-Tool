[Design index](../DESIGN.md)

# 6. Behavior and Sequence Diagrams

## 6.1 App startup

```mermaid
sequenceDiagram
    autonumber
    participant OS as PebbleOS
    participant M as src/c/pebble_pushto_tool.c
    participant S as settings
    participant BL as backlight
    participant L as location
    participant R as catalog.c
    participant UI as main_window
    participant JS as PKJS on phone

    OS->>M: launch
    M->>S: settings_load - load versioned struct or defaults
    M->>BL: backlight_apply - emery tint, flashlight OFF
    M->>R: catalog_init - validate catalog pack
    M->>M: open ephemeris resource and restore catalog/object selection
    M->>UI: ui_init - create main canvas
    M->>OS: open AppMessage, initialize location, subscribe connection and tick
    OS-->>JS: start PKJS
    JS->>JS: ready event, read settings from localStorage
    JS->>M: JS_READY and current settings
    M->>L: location_phone_ready - enable queued request
    L->>JS: REQ_LOCATION - fresh fix at every launch, LOC-2
    alt manual location enabled
        JS->>M: LOCATION with manual lat, lon, elevation
    else GPS
        JS->>JS: navigator.geolocation.getCurrentPosition
        JS->>M: LOCATION with lat, lon, elevation, accuracy
    end
    M->>L: location_process_message - persist fix, next request in 60 min
    L->>M: location changed callback
    M->>UI: render live Az/El
```

## 6.2 Adaptive refresh timer and minute tick

```mermaid
sequenceDiagram
    autonumber
    participant T as Pebble minute tick / refresh app_timer
    participant C as src/c/pebble_pushto_tool.c
    participant E as position cache and catalog API
    participant A as src/c/astro
    participant UI as main_window

    T->>C: minute tick, or refresh timer
    C->>E: calculate selected object's apparent place if cache expired
    alt satellite (no cache): SGP4 at every refresh, time with milliseconds
        E->>A: catalog_satellite_position (propagator state rebuilt only when the element record changes)
        A-->>E: apparent RA/Dec, range and element age
    else fixed object cache older than 3600 s, or solar cache older than 10/60 s
        E->>A: catalog_apparent / astro_ephemeris_position
        A-->>E: apparent RA/Dec, distance and magnitude
        E->>E: cache current position and keep per-object solar cache
    end
    C->>A: sidereal time, topocentric parallax, horizontal coordinates, refraction
    A-->>C: Az/El
    opt rise/set due - object/location/settings change or 10-minute refresh
        C->>A: astro_next_event, moving bodies use timer-sliced sampling if needed
    end
    A-->>C: Az/El and next event
    C->>UI: ui_update - redraw custom canvas
    C->>C: schedule next refresh timer
```

Refresh interval (issues #16, #103):

* The digits always have the resolution of the coordinate precision setting, `res` = 0.1° or 0.01°.
  The readout should stay within half a digit (`res / 2`) of the true value. Stars, planets and DSOs
  move at most about 0.25°/min (0.004°/s) in alt/az, but azimuth speeds up as 1/cos(El) near the
  zenith.
* Each recompute also evaluates the horizontal position at `now + 1 s` (positions are computed, not
  measured, so there is no noise to filter) and keeps the azimuth change (wrapped) and the altitude
  change as two separate rates `r`.
* For each axis, with the static error `s` (the §7.9 budget without the time-delay term of the
  refresh), `astro_refresh_ms()` allows a drift `d = max(res/2 − s, s/2)` and returns
  `T = 2·d / r`, clamped to 1–60 s and rounded down to whole seconds (60 s when `r` is zero). The
  drift error is `r·T/2`, the mean over an interval, as in the issue's table. When the static error
  leaves room, the interval spends it, so the total `s + r·T/2` is `res / 2`; when `s` is above `res / 3`
  the drift is `s / 2` and the total is `1.5·s`. The next `app_timer` fires after the shorter of the two
  axes' intervals.
* `astro_total_error(s, r, T)` is that total, and the caption label of §9.5 is shown when it exceeds
  `res / 2` or `s` exceeds `res / 3` (`astro_error_label()`, with hysteresis on `s`, because the
  total sits at `res / 2` whenever the refresh fills the budget).
* Typical results: about 12 s at 0.1° and 2–3 s at 0.01° for a star at mid elevation, 1 s near the
  zenith. With no location or no valid position the interval is 60 s.
* The OS `MINUTE_UNIT` tick refreshes the clock, weather expiry and rise/set checks, recomputes the
  position and reschedules the timer, so nothing wakes every second. Selecting an object or
  changing settings also recomputes and reschedules immediately.
* The legacy `refresh_seconds` settings byte is kept as reserved and ignored.
* While a satellite footer shows a countdown (§9.6) the refresh interval is also capped at the time
  to the next displayed change: every second while `m:ss` is shown, at the minute boundary
  (plus 15 ms of slack) while `h:mm` is shown. The clock forms (`AOS 21:34`) change on the minute
  tick. A satellite is redrawn every second anyway (§12.2), so this adds nothing there; it only
  matters if the position refresh is longer (it never is for a satellite that moves).
  A geosynchronous satellite does not move among the Earth-fixed directions: its axis rates are
  near zero, so `astro_refresh_ms` gives the 60 s maximum (measured on the emery emulator: a
  refresh every 60 s for GOES-like elements, 14 s for a GPS satellite, 1 s for the ISS) and nothing
  forces a shorter interval, since a `GEOSYNCHRONOUS` footer has no countdown to redraw.
* Satellites (#107) bypass the position cache (`position_validity` 0): every refresh runs SGP4
  (about 85 µs) on the time from `time_ms()`, whole seconds would put the position up to 7 km (a
  degree near the zenith) off, and the rate comes from a second propagation at `now + 1 s`, because
  a satellite moves among the stars. The 1 s minimum interval stays even near the zenith: the
  error label grows instead (it may exceed 1°, best effort). `---.-°` is never caused by motion;
  it appears only for the reasons of §9.7 (no elements, elements too old). The
  propagator state is one static `AstroSgp4State` in `catalog.c`, rebuilt only when the object or
  its element record changes (the record's 40 bytes are compared), not on each call.

## 6.3 Object and catalog navigation (with filters and banner)

```mermaid
sequenceDiagram
    autonumber
    participant User
    participant App as src/c/pebble_pushto_tool.c
    participant Catalog as catalog.c
    participant Astro as src/c/astro
    participant Screen as main_window.c

    User->>App: Down click
    App->>Catalog: read candidate record
    loop each candidate, wrapping at most one full cycle
        Catalog->>App: fixed or solar-system object data
        App->>Astro: compute apparent place and elevation as needed
        App->>App: magnitude and minimum-elevation filter checks
    end
    alt match found
        Catalog-->>App: matching object
        App->>App: retain current selection, debounce persistent save
        opt banner enabled
            App->>Screen: show catalog, ID/name and ordinal for 1.5 s
        end
        App->>Screen: render
    else no object passes the filters
        App->>Screen: show "No objects match filters" notice
    end
```

Select (next catalog) and Up (previous object) follow the same flow.

## 6.4 Location refresh

```mermaid
sequenceDiagram
    autonumber
    actor U as User
    participant L as location on watch
    participant JS as PKJS
    participant G as Phone geolocation

    alt hourly AppTimer fires
        L->>L: state REQUESTING
    else user long-presses Down
        U->>L: location_request with force
        L->>U: short vibe and Updating location banner
    end
    L->>JS: REQ_LOCATION with force flag
    opt Use local weather on
        JS->>JS: unsubscribe, then subscribeToSource weather/location and preferences/weather_location again
    end
    alt manual mode
        JS-->>L: LOCATION with manual lat, lon, elevation
    else GPS mode
        JS->>G: getCurrentPosition - timeout 30 s, maximumAge 0 if forced, else 60 s
        alt success
            G-->>JS: coords
            JS-->>L: LOCATION with lat, lon, elevation, accuracy
            opt Use local weather on
                JS->>JS: pick the weather location again for the new fix
            end
        else permission pending or denied, or timeout
            JS-->>L: LOC_ERROR with code
        end
    end
    alt LOCATION received
        L->>L: state FIX, persist the fix
        L->>L: schedule next request in 60 min
    else error, no reply in 45 s, or phone disconnected
        L->>L: keep last fix, STALE if older than 75 min, ERROR if none
        L->>L: retry with backoff 1, 2, 5, 10, 15 min
    end
    Note over L: On Bluetooth reconnect with a pending or failed request, retry immediately
```

## 6.5 Location state machine

```mermaid
stateDiagram-v2
    [*] --> MISSING: no persisted fix
    [*] --> ACQUIRING: persisted fix loaded; fresh fix not yet received
    MISSING --> ACQUIRING: launch / request
    ACQUIRING --> VALID: valid LOCATION message with known altitude
    ACQUIRING --> WARNING: valid fix without altitude
    ACQUIRING --> ERROR: error or timeout and no usable fix
    ACQUIRING --> WARNING: error or timeout while a fix exists
    VALID --> ACQUIRING: hourly timer or long-press Down
    VALID --> WARNING: fix older than 75 min
    WARNING --> ACQUIRING: retry timer, reconnect or long-press Down
    ERROR --> ACQUIRING: retry timer, reconnect or long-press Down
```

**Persisted fix (LOC-7).** A fresh fix is requested at every launch (LOC-2). Until it arrives, the
last persisted fix is used, so Az/El is shown immediately and the app keeps working when the phone
is out of range. While a request is pending, the Location icon is shown. A fix older than 75 minutes
or one without a known altitude is marked with the Warning icon; unknown GPS altitude is treated as
sea level. There is no separate 12-hour "Old location" state.

| State | Az/El | Status icon |
|---|---|---|
| MISSING / ACQUIRING (no fix) | `---.-°` | Location icon while requesting (shown steadily while requesting); otherwise location problem. Rect screens show a short reason. |
| ACQUIRING with a persisted fix | live from saved fix | Location icon until a new fix arrives |
| WARNING | live from saved fix | Warning icon; fix age > 75 min or GPS altitude unknown |
| VALID | live | No location icon |
| Clock before 2000-01-01 or invalid | `---.-°` | Alarm clock icon |

## 6.6 Configuration change

```mermaid
sequenceDiagram
    autonumber
    participant User
    participant PhoneApp as Pebble mobile app
    participant Page as Clay settings UI
    participant PKJS as PKJS index.js
    participant Watch

    User->>PhoneApp: open PushTo Tool settings
    PhoneApp->>PKJS: showConfiguration event
    PKJS->>Page: generate Clay layout and URL with current values
    User->>Page: edit settings, press Save
    Page->>PKJS: webviewclosed with form response
    PKJS->>PKJS: validate and store in localStorage
    PKJS->>Watch: AppMessage with changed CFG keys
    Watch->>Watch: settings_apply, persist, update refresh/backlight/event state
    opt manual location turned on or edited
        PKJS->>Watch: LOCATION with manual coordinates
    end
    opt switched back to GPS
        PKJS->>PKJS: getCurrentPosition, then send LOCATION
    end
    opt local weather turned on
        PKJS->>PKJS: query Location permission and attempt weather subscription
        PKJS->>Watch: WX_TEMP_DC and WX_EXPIRES if a valid reading arrives
    end
    opt manual coordinates changed with local weather on
        PKJS->>PKJS: pick the weather location again from the last updates
        PKJS->>Watch: WX_TEMP_DC and WX_EXPIRES, or WX_CLEAR if none within 50 km
    end
```

If the `Location` permission is `"prompt"`, the weather subscription may trigger the mobile app's
permission flow. A denied permission leaves the setting on, but PKJS skips the subscription and
sends `WX_CLEAR`, so refraction uses 10°C. The settings page shows a warning. Details are in §3.5.

## 6.7 UI modes

```mermaid
stateDiagram-v2
    [*] --> Main
    Main --> Banner: object or catalog changed, banner enabled
    Banner --> Main: 1.5 s timeout
    Banner --> Banner: Up, Down or Select click - navigate, restart timer
    Main --> [*]: Back - exit app, flashlight off
```

## 6.8 Flashlight (UX-11)

```mermaid
stateDiagram-v2
    [*] --> LightOff
    LightOff --> LightOn: long-press Select, flashlight enabled
    LightOn --> LightOff: long-press Select
    LightOn --> LightOff: timer expires
    LightOn --> LightOff: app exit or setting disabled
```

Long-pressing Select while the flashlight setting is disabled does nothing.

* **LightOff → LightOn:** `light_enable(true)`, start an `AppTimer` for the configured duration, short vibe.
* **LightOn → LightOff:** `light_enable(false)` and cancel the timer. A manual toggle also gives a short vibe.
* While the flashlight is on, the flashlight indicator (the PebbleOS Backlight icon, §9.7) is shown
  in the status row.
* Other buttons keep their normal functions while the flashlight is on.
* On emery, the light uses the configured tint.
