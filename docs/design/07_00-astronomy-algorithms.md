[Design index](../DESIGN.md)

# 7. Astronomy Algorithms

All algorithms are in `src/c/astro/`, use **double** precision, and cite their sources in the code.
Time arguments are **JD(UT)** for Earth rotation and **JDE(TT)** for ephemerides.

Subsections:

- [7.1 Pointing pipeline (two-rate)](07_01-pointing-pipeline.md)
- [7.2 Time \[Meeus Ch. 7, 10\]](07_02-time.md)
- [7.3 Sidereal time \[Meeus Ch. 12\]](07_03-sidereal-time.md)
- [7.4 Fixed objects: J2000 → apparent place](07_04-fixed-objects-j2000-apparent-place.md)
- [7.5 Solar-system bodies](07_05-solar-system-bodies.md)
- [7.6 Equatorial → horizontal \[Meeus Ch. 13\]](07_06-equatorial-horizontal.md)
- [7.7 Atmospheric refraction \[Meeus Ch. 16\]](07_07-atmospheric-refraction.md)
- [7.8 Rise and set \[Meeus Ch. 15\]](07_08-rise-and-set.md)
- [7.9 Accuracy budget vs. display resolution (AST-5, #103)](07_09-accuracy-budget-vs-display-resolution.md)
- [7.10 Magnitudes](07_10-magnitudes.md)
- [7.11 Satellites: SGP4 and SDP4 (issues #105, #125)](07_11-satellites-sgp4-and-sdp4.md)
- [7.12 Satellite passes: AOS, LOS and peak (issue #107)](07_12-satellite-passes-aos-los-and-peak.md)
