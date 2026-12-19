#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "astro.h"
#include "sgp4.h"

// Satellite next-pass search: the next AOS (acquisition of signal, the satellite rises above the
// geometric 0 degree horizon) and LOS (loss of signal, it sets) of an SGP4 satellite, and the
// time and elevation of the pass's maximum, as a resumable state machine that the app runs in short slices (DESIGN section 7.12).
//
// Sources: Vallado, Crawford, Hujsak, Kelso, "Revisiting Spacetrack Report #3", AIAA 2006-6753
// (SGP4, the TEME frame); Meeus, Astronomical Algorithms, chapter 12 (equation 12.4, GMST) and
// chapter 11 (the observer's place on the Earth ellipsoid, the same one astro.c uses: equatorial
// radius 6378.14 km, b / a = 0.99664719).
//
// Elevation: the TEME position rotated about the polar axis by GMST to the Earth-fixed frame (no
// nutation, no polar motion, UT1 = UTC: together under 0.002 degrees, a fraction of a second of
// time at the horizon), minus the observer's ECEF position, against the observer's geodetic
// vertical. Geometric: no refraction, no parallax beyond the vector difference, the horizon is
// elevation 0 (the usual AOS/LOS for radio). Compiled only when ASTRO_SATELLITES is defined.

typedef enum {
  ASTRO_PASS_NONE,         // below the horizon, and no AOS within the window
  ASTRO_PASS_NEVER_RISES,  // the inclination cannot reach the observer's latitude, or (a
                           // geosynchronous orbit) it stays below the horizon all day
  ASTRO_PASS_ABOVE,        // above the horizon at the start: los_jd_utc is valid
  ASTRO_PASS_NEXT,         // below the horizon at the start: aos_jd_utc and los_jd_utc are valid
  ASTRO_PASS_FAILED,       // SGP4 refused a time (decayed orbit) or the search did not converge
  ASTRO_PASS_GEOSYNCHRONOUS,  // a geosynchronous orbit that stays above the horizon all day (last, so
                              // that the values the debug log prints for the others are unchanged)
} AstroPassKind;

typedef struct {
  AstroPassKind kind;
  double aos_jd_utc;     // UTC Julian date, to within 1 s
  double los_jd_utc;     // the LOS of the pass that is under way, or of the next pass
  double peak_jd_utc;    // the maximum elevation, to within about 1 s (valid unless peak_passed)
  double max_elevation;  // radians, geometric; for ABOVE the maximum of the rest of the pass
  bool peak_passed;      // ABOVE only: the satellite is already descending, the peak is behind
  double window_days;    // the part of the 48 h that was searched (shorter when the elements age)
} AstroPass;

// The search window: 48 hours from the start, cut where |element age| would pass the age limit.
#define ASTRO_PASS_WINDOW_DAYS 2.0
// 0.25 degrees, in radians.
#define ASTRO_PASS_LATITUDE_MARGIN (0.25 * ASTRO_DEG)
// Geosynchronous orbits (DESIGN section 7.12): this many elevation samples evenly over one
// sidereal day (1436.07 minutes) decide whether the satellite stays above or below the horizon.
#define ASTRO_PASS_GEO_SAMPLES 24
#define ASTRO_PASS_GEO_PERIOD_S (1436.07 * 60.0)
// The sampled elevations must all be beyond +-0.5 degrees: between two samples (1/24 of the day,
// 7.5 degrees of orbital phase) the elevation can pass an extremum that the samples miss by at
// most A * (1 - cos(pi / 24)) < 0.1 degree for an elevation swing A of up to 10 degrees.
#define ASTRO_PASS_GEO_MARGIN_SIN 0.0087265355  // sin(0.5 degrees)

typedef enum {
  ASTRO_PASS_PHASE_GEO,  // geosynchronous orbits only: 24 samples over a sidereal day
  ASTRO_PASS_PHASE_START,
  ASTRO_PASS_PHASE_SCAN,
  ASTRO_PASS_PHASE_PEAK,
  ASTRO_PASS_PHASE_AOS_BISECT,
  ASTRO_PASS_PHASE_LOS_SCAN,
  ASTRO_PASS_PHASE_LOS_BISECT,
  ASTRO_PASS_PHASE_TOP,  // golden-section search for the maximum between the AOS (or start) and LOS
  ASTRO_PASS_PHASE_DONE,
} AstroPassPhase;

// Resumable search state, about 330 bytes. It points at the propagator state instead of holding a
// copy (248 bytes): the caller keeps it unchanged until the search is done or abandoned.
typedef struct {
  const AstroSgp4State *sgp4;
  double start_jd_utc;
  double epoch_minutes;     // minutes from the element epoch to start_jd_utc
  double observer_km[3];    // observer, Earth-fixed
  double up[3];             // the observer's geodetic vertical, Earth-fixed
  double window_s;          // seconds after start_jd_utc
  double t_prev, s_prev;    // the last sample: seconds after the start, sine of elevation
  double t_pp, s_pp;        // the one before it
  double t_lo, t_hi;        // the bracket being bisected, or the golden-section interval
  double t_c, s_c, t_d, s_d;  // golden-section points
  double t_los_lo, t_los_hi;  // the LOS bracket found together with a peak
  AstroPass result;
  uint32_t evaluations;
  uint8_t phase;
  uint8_t iterations;
  uint8_t geo_samples;      // geosynchronous phase: samples taken
  bool geo_above, geo_below;  // geosynchronous phase: every sample so far is above +0.5 / below -0.5
  bool have_pp;
  bool have_los_bracket;
} AstroPassSearch;

/* Starts a search from `start_jd_utc` for the satellite with propagator `sgp4` and elements
 * `elements` (the epoch, inclination, eccentricity and mean motion are read; the pointer is not
 * kept), `age_limit_days` being astro_satellite_age_limit_days for it. `sgp4` must stay valid and
 * unchanged until the search is done. Decides NEVER_RISES from the latitude here, before any propagation. A
 * geosynchronous-class orbit (astro_sat_is_geosynchronous) first runs the 24-sample phase, which
 * can end the search with GEOSYNCHRONOUS or NEVER_RISES. */
void astro_pass_begin(AstroPassSearch *search, const AstroSgp4State *sgp4,
                      const AstroSatElements *elements, double age_limit_days,
                      const AstroObserver *observer, double start_jd_utc);

/* Runs at most `max_evaluations` elevation evaluations (one SGP4 propagation each; at least one
 * is done, and a call with 0 does one). Returns true when the search is done, which stays true on further calls. */
bool astro_pass_step(AstroPassSearch *search, unsigned max_evaluations);

// The result, valid once astro_pass_step has returned true.
const AstroPass *astro_pass_result(const AstroPassSearch *search);
// Evaluations used so far.
uint32_t astro_pass_evaluations(const AstroPassSearch *search);

/* The highest geodetic latitude in radians, as an absolute value, from which a satellite with this
 * inclination (radians; the supplement for a retrograde orbit) and apogee radius (km) can ever be
 * above the horizon at an observer at `latitude` (radians; it fixes the ellipsoid's tangent plane
 * under the observer): inclination plus the horizon's central angle acos(support / apogee), where
 * `support` is the distance from the Earth's centre to that plane, plus a margin of
 * ASTRO_PASS_LATITUDE_MARGIN for the short-period variation of SGP4's mean elements. */
double astro_pass_latitude_limit(double inclination, double apogee_km, double latitude);
