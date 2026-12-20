[Design index](../DESIGN.md)

# 14. Verification Status

Passing host tests and an SDK build do not replace a complete emulator pass or field validation on
physical watches.

| Level | Result |
|---|---|
| **Unit (host)** | Passing. `make -C test/astro` covers Meeus worked examples and astronomy edge cases. |
| **Reference (host)** | Passing for 66 JPL Horizons cases. Maximum error: 0.00199° azimuth and 0.00140° elevation (full build; the low-memory build omits nutation and aberration and reaches 0.04046° and 0.00616°, inside its constants in §7.9). The sampled set is not a guarantee for all dates, sites or atmospheric conditions. |
| **Build** | `pebble build` succeeds for emery, flint, gabbro, basalt, chalk and diorite. The memory measurements are in §12.2. |
| **Tools / companion** | Python catalog/ephemeris builder tests and Node companion tests pass. Use `python3 -m unittest discover -s test/tools -v` and `node test/pkjs/companion.test.js`. |
| **Emulator** | Spot-checked: flint startup and an emery Pluto display. A complete per-platform UI, button, permission and weather matrix is not covered. |
| **Phone integration** | Spot-checked: the settings page loads on emery with plugins enabled. The full permission, GPS, manual-location and weather matrix is not verified. |
| **Field** | Outstanding: physical-watch performance, battery life, backlight behavior and live sky comparisons. |
