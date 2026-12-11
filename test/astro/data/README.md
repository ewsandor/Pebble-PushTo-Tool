# SGP4 verification data

Vallado's SGP4 verification suite, used by `../test_sgp4.c`:

- `SGP4-VER.TLE`: the test element sets (two-line elements, with the start, stop
  and step minutes appended to line 2).
- `tcppver.out`: the expected TEME position (km) and velocity (km/s) from
  Vallado's reference C++ implementation (WGS-72, improved mode) at each time.

Source: https://github.com/brandon-rhodes/python-sgp4 (`sgp4/tests` data, copied
from the files that accompany Vallado, Crawford, Hujsak and Kelso, "Revisiting
Spacetrack Report #3", AIAA 2006-6753, published at
https://celestrak.org/publications/AIAA/2006-6753/). The files are unmodified.
