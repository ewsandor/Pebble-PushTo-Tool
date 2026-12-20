[Design index](../DESIGN.md) · [§7 Astronomy Algorithms](07_00-astronomy-algorithms.md)

# 7.10 Magnitudes

| Body | Method | Reference |
|---|---|---|
| Fixed objects | Catalog V magnitude. Constellations have none, so the magnitude filter lets them pass. | Catalog source |
| Planets | Phase-angle formulas; Saturn includes ring tilt B [Meeus Ch. 45, ring B only] | [Meeus Ch. 41] |
| Moon | `m = −12.73 + 0.026·\|ψ\| + 4·10⁻⁹·ψ⁴ + 5·log10(r·Δ/384400 km)` (ψ = phase angle in degrees, r = Sun–Moon distance in AU, Δ = Earth–Moon distance in km) | Allen, *Astrophysical Quantities* |
| Sun | `−26.74 + 5·log10(R)`, R = Earth–Sun distance in AU | |
| Pluto | `−1.0 + 5·log10(r·Δ)` (r, Δ in AU) | |
| Minor planets | IAU H, G system (H, G from the JPL Small-Body Database) | Bowell et al. (1989); [Meeus eq. 33.14] |
