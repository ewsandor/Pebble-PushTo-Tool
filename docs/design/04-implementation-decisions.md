[Design index](../DESIGN.md)

# 4. Implementation Decisions

Requirements are in §2. This section records the implementation choices that shape the design, each as
a decision, its rationale (with the alternatives considered) and its consequence.

**D-1: Double-precision soft-float math in `astro_math.c`, no `libm`.**
* Decision: fdlibm `sqrt`/`atan2`, plus own range-reduced sin/cos/tan and exp/log.
* Rationale: SDK lookup errors exceed the 0.1° display budget (§3.1). Newlib `libm` links unused
  argument reduction, errno and stdio state, and the FPU is not used by the SDK ABI (§3.1).
* Consequence: `astro_math.[ch]` is the only home of math functions in app code. The complete-app
  memory use is in §12.2.

**D-2: Truncated VSOP87D for the Sun and planets [Meeus Ch. 32].**
* Decision: evaluate truncated VSOP87D series from a packed resource.
* Rationale: the alternative, JPL approximate elements, omits Pluto and has up to 0.17° error.
* Consequence: the ephemeris resource is 28,700 B (§8.3, §12.2).

**D-3: Meeus Ch. 47 abridged ELP-2000/82 for the Moon, with topocentric parallax.**
* Decision: use the abridged lunar series and apply topocentric parallax.
* Rationale: about 10″ accuracy, where a lower-precision lunar model is not enough. Parallax is
  essential for pointing.
* Consequence: the lunar series and the parallax step are specified in §7.5.

**D-4: Meeus Ch. 37 for Pluto.**
* Decision: use the Chapter 37 series.
* Rationale: about 1″ accuracy within 1885–2099, where Keplerian elements are not accurate enough.
* Consequence: Pluto is valid only within that span (§7.5).

**D-5: Two-body Kepler propagation from JPL Horizons elements for minor planets (AST-7).**
* Decision: propagate each minor planet from a table of element sets.
* Rationale: a single element set per release drifts by about 0.1° within months, and
  phone-supplied positions would need the phone for every calculation (AST-1).
* Consequence: the table is precomputed at build time with a configurable spacing, and positions are
  computed on the watch (§7.5).

**D-6: Sæmundsson refraction model (AST-8).**
* Decision: correct the apparent altitude with the Sæmundsson formula.
* Rationale: no refraction, or standard conditions only, leaves the altitude error uncorrected.
* Consequence: pressure derives from elevation, with an optional weather temperature (§7.7).

**D-7: Compile CSV catalogs into one packed binary resource.**
* Decision: the build packs all catalogs into a single binary resource.
* Rationale: the alternatives, C arrays and on-watch JSON parsing, keep catalog data in code or
  parse text on the watch.
* Consequence: catalog data stays in resources and records are read on demand (§8.3).

**D-8: Two catalog provider kinds, dispatched by `catalog.c`.**
* Decision: fixed objects and solar-system bodies share the catalog API through a switch in
  `catalog.c`.
* Rationale: a generic function-table interface is more machinery than two kinds need.
* Consequence: a new kind of provider requires C changes (§5.3, §8.4).

**D-9: Watch-driven location refresh (LOC-2).**
* Decision: the watch refreshes the location with an `AppTimer` and a request message.
* Rationale: PKJS timers (`setInterval`) may be suspended on iOS (§3.5).
* Consequence: the phone only answers requests; the retry and timeout logic lives on the watch (§6.4).

**D-10: PebbleOS and Rebble status icons from Pebble iconography.**
* Decision: use the established Pebble ecosystem icons (LOC-3, §9.7).
* Rationale: they are familiar to users, where custom icons would not be.
* Consequence: the icons are third-party assets that need attribution (§13).

**D-11: LECO with a per-platform font ladder (UX-3).**
* Decision: show Az/Alt in the LECO system fonts, sized per platform.
* Rationale: only LECO has monospaced digits (§3.6), so values do not shift as they change, and no
  font resource is added.
* Consequence: the font choice per platform is in §9.5.
