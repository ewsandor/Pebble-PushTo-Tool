[Design index](../DESIGN.md)

# 14. Verification Status

The following results describe the implemented baseline. Passing host tests and an SDK build do not
replace a complete emulator pass or field validation on physical watches.

| Level | Result |
|---|---|---|
| **Unit (host)** | Passed. `make -C test/astro` covers Meeus worked examples and astronomy edge cases. |
| **Reference (host)** | Passed for 66 JPL Horizons cases. Maximum observed error: 0.00152° azimuth and 0.00110° elevation. The sampled set is not a guarantee for all dates, sites or atmospheric conditions. |
| **Build** | `pebble build` passed for emery, flint, gabbro, basalt, chalk and diorite. The memory measurements are in §12.2. |
| **Tools / companion** | Python catalog/ephemeris builder tests and Node companion tests passed. Use `python3 -m unittest discover -s test/tools -v` and `node test/pkjs/companion.test.js`. |
| **Emulator** | Flint startup and an Emery Pluto display were checked. This was not a complete per-platform UI, button, permission or weather matrix. The Moon was below the default elevation filter during its attempted emulator check. |
| **Phone integration** | The user reported that the settings page loaded on an up-to-date Emery with plugins enabled. The full permission, GPS, manual-location and weather matrix has not been verified here. |
| **Field** | Not completed: physical-watch performance, battery life, backlight behavior and live sky comparisons remain outstanding. |
