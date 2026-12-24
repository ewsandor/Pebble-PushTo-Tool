[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.1 Pointing pipeline (two-rate)

The apparent RA/Dec is the expensive part and changes slowly, so the app coordinator caches it for
the selected object. A separate 14-entry solar-system cache (48 B entries, doubles as computed, so
a cache hit is bit-identical to the calculation; §7.9) supports prefetch. After a Solar System
selection settles, an idle prefetch computes the next and previous catalog entries (raw
neighbours, filters not applied) into that cache, one per timer callback, so the next single step
is normally a cache hit. It starts 300 ms after the selection (100 ms without animations). It
retries every 40 ms, computing nothing, during a screen transition, while the rise/set job is
running, during a pending or `...` step and while a button is held. It runs once per selection and
stops quietly on any failure.

The app recomputes horizontal coordinates at the adaptive refresh interval (§6.2):

```mermaid
flowchart TB
    subgraph SLOW["Slow path - recomputed when stale"]
        S1["Catalog record: J2000 RA/Dec, proper motion<br/>or solar-system body"] --> S2["Geocentric apparent RA/Dec<br/>plus distance and magnitude"]
    end
    subgraph FAST["Fast path - every refresh"]
        F1["UTC from the watch clock to JD of UT"] --> F2["GAST, Meeus 12"]
        F2 --> F3["LST = GAST + east longitude"]
        F3 --> F4["Hour angle H = LST - RA"]
        F4 --> F5["Equatorial to horizontal, Meeus 13"]
        F5 --> F6["Topocentric parallax, Meeus 40"]
        F6 --> F7["Refraction, Meeus 16"]
        F7 --> F8["Az from North, Alt"]
    end
    S2 -->|"cached RA, Dec, distance"| F4
```

| Body type | Slow-path validity (recompute interval) | Worst-case motion in that interval |
|---|---|---|
| Stars, Messier, constellations | 60 min | < 0.0002° (nutation/aberration drift) |
| Sun, planets, Pluto, minor planets | 60 s | Sun ≈ 0.0007°; fastest planet (Mercury) < 0.0015° |
| Moon | 10 s | ≈ 0.0015° |
| Satellites | none: recomputed at every refresh (time with milliseconds, §6.2) | not applicable |

Selecting a different catalog object replaces the cached position. Observer changes do not
invalidate geocentric RA/Dec, because observer parallax and horizontal coordinates are applied
afterward.
