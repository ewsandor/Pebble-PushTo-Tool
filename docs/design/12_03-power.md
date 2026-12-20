[Design index](../DESIGN.md) · [§12 Performance, Memory and Power Budgets](12_00-performance-memory-and-power-budgets.md)

# 12.3 Power

* The app invalidates a custom canvas when its screen state changes; actual drawing cost has not
  been measured on physical hardware.
* The app subscribes to `MINUTE_UNIT` only. Position updates use a single `app_timer` whose interval
  adapts to the object's motion and the display precision (§6.2), typically about 12 s at 0.1°
  and 1 s at 0.01° or near the zenith, instead of waking every second.
* Accuracy and refresh are linked: a larger static error leaves less of the half digit for drift,
  so the timer fires more often. The 0.002° ephemeris share (§7.9) would at most bring planets to
  1 s refreshes at 0.01° and about 4% more refreshes at 0.1°; with the measured constants the
  intervals are unchanged. 0.01° is expected to be used rarely and to cost battery anyway. A
  refresh runs only the fast path (< 1 ms) and a redraw; the slow path stays at 60 s.
* No background worker. Bluetooth is used about once an hour for location, plus for configuration
  and, when enabled, a message when the local temperature changes.
* Location requests use `maximumAge` of 60 s, except forced (long-press Down) refreshes.
* **The flashlight is the largest single power cost** while it is on. It is bounded by its timer
  (default 5 min, maximum 10 min), always turns off when the app exits, and is never restored at
  launch.
