[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.7 Atmospheric refraction [Meeus Ch. 16]

The Sæmundsson formula (eq. 16.4) converts true altitude to apparent altitude:
`R[′] = 1.02 / tan(h + 10.3/(h + 5.11))`, with h in degrees, for 1010 hPa and 10°C. It is scaled
for local conditions by `P/1010 × 283/(273 + T)` [Meeus Ch. 16, p. 107]:

* **Pressure P** is derived from the observer's elevation with the standard-atmosphere barometric
  formula, `P = 1013.25 · (1 − 2.25577·10⁻⁵ · h_m)^5.25588` hPa. At 1500 m this reduces refraction
  by about 16% (≈ 0.09° at the horizon).
* **Temperature T** is 10°C unless "Use local weather" is on. Then PKJS subscribes to the Plugins
  `weather/location` source (`Pebble.subscribeToSource`), reads `temperature` from the instance
  for the observer's location, and sends `WX_TEMP_DC` (in °C), `WX_TEMP_UNIT` (the unit the user
  chose for weather in the Pebble mobile app) and `WX_EXPIRES`. The same reading is shown in the
  status bar (§9.2).
  * **Which location.** `weather/location` serves one instance per weather location the user saved
    in the Pebble app, and can't be asked for coordinates. PKJS also subscribes to
    `preferences/weather_location`, whose instances share `instanceId`s and carry `latitude`,
    `longitude` (absent for the current-location entry) and `current`. It waits for both, then
    picks by `instanceId`: in GPS mode the entry with `current` true, else the saved location
    nearest the last GPS fix; in manual mode the saved location nearest the manual coordinates (the
    current-location entry is not used). A saved location counts only within 50 km
    (great-circle, haversine on a 6371 km sphere). With no match, a missing reading or an error
    from either source, PKJS sends `WX_CLEAR`. It picks again when either source updates, after
    each GPS fix and when the manual coordinates change; switching between GPS and manual
    resubscribes. A web weather service for the exact coordinates was not used: it would need
    another `Internet` domain and a third-party dependency.
  * **Refresh.** The weather plugin decides how often it sends updates (its
    `suggestedRefreshIntervalSec`); the SDK gives the subscriber no interval or force-refresh
    control. PKJS also unsubscribes and subscribes again at every location request (launch, hourly
    and long-press Down, §6.4), which gives the plugin a chance to send newer data.
  * **Expiry.** `WX_EXPIRES` is the update's `validUntilMs` converted to UTC seconds. If the update
    has no `validUntilMs`, PKJS uses the time of receipt plus 3 hours. The watch drops the reading
    once the watch clock passes `WX_EXPIRES`.
  Turning the option on first checks and, if needed, requests the `Location` permission that guards
  the source (§3.5). If the permission is missing or not yet granted, the source is unavailable, a
  read fails, or the reading has expired, refraction uses 10°C and the status bar shows
  no temperature. The weather source is part of the SDK's
  Plugins (Preview), so it requires plugins to be turned on in the Pebble mobile app.

Refraction is applied only for apparent altitudes above −1°. Below that, the object is not visible
and the uncorrected value is shown. It can be turned off under Advanced (AST-8).
