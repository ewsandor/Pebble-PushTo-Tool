[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.4 Fixed objects: J2000 → apparent place

For stars, Messier objects and constellation centers:

1. **Proper motion** (linear; stars only): `α += μα*/cos δ · t` and `δ += μδ · t`, with t in years
   since J2000.0. The largest effect in the catalog is about 0.03° (α Cen).
2. **Precession**, rigorous ζ, z, θ [Meeus Ch. 21, eq. 21.2–21.4]. About 0.36° by 2026, so it is
   **mandatory**.
3. **Nutation** in longitude and obliquity (Δψ, Δε), using the low-precision 4-term form
   [Meeus Ch. 22, p. 144], good to about 0.5″. True obliquity ε from eq. 22.2.
4. **Annual aberration** [Meeus Ch. 23, eq. 23.3], using the Sun's true longitude from the
   low-precision formula [Meeus Ch. 25]. Up to 20″.
5. Nutation applied to α and δ [Meeus eq. 23.1].

On the 64 KB targets, `ASTRO_LOW_MEMORY` omits annual aberration and nutation corrections but
still computes mean obliquity for coordinate rotations. Host comparisons across four epochs and a
full-sky star grid found a maximum difference of 0.010370° (stars; solar-system bodies in §7.5), so
the low-memory app uses 0.1° display precision even if the 0.01° option is selected. Emery and
Gabbro use the full-accuracy path.

Annual parallax (< 1″) and light deflection by the Sun are ignored.
