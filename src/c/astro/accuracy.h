#pragma once

#include "astro.h"

#include <stdbool.h>
#include <stdint.h>

/* Display precision from an estimated error (issue #103). The estimator sums independent error
 * terms linearly, so the result is an upper bound for the displayed azimuth and altitude, not a
 * statistical confidence. The refresh rule and the label decision turn it into a refresh interval and a decision to show the
 * error next to the caption. No Pebble headers: all host-testable. */

typedef enum {
  ASTRO_PATH_FIXED,
  ASTRO_PATH_SUN,
  ASTRO_PATH_PLANET,
  ASTRO_PATH_MOON,
  ASTRO_PATH_PLUTO,
  ASTRO_PATH_MINOR,
  ASTRO_PATH_SATELLITE,  // SGP4 (sgp4.h); the element-age term needs distance_au (the range)
} AstroPath;

typedef struct {
  AstroPath path;
  double element_age_days;     // Minor planets, satellites: t - element epoch (sign ignored).
  double distance_au;          // 0 = effectively infinite (satellites: unknown range, see below).
  double location_accuracy_m;  // Clamped to [0, 100000]; the phone may send 2147483647 for unknown.
  double altitude_deg;         // Apparent altitude.
  bool refraction;             // Refraction correction on.
  bool deep_space;             // Satellites: period of 225 minutes or more (SDP4), the deep envelope.
  double rate_az_deg_s, rate_alt_deg_s;  // >= 0
} AstroErrorInput;

typedef struct {
  double az_deg, alt_deg;  // Static error, excluding the refresh delay.
} AstroError;

// Watch clock (1 s) plus neglected DUT1 (0.9 s): the time error of every path except satellites.
#define ASTRO_CLOCK_ERROR_S 1.9
// Satellite time terms, which are split because a satellite moves much faster than the sky.
// Watch clock offset: a starting value, since the Pebble SDK does not document how accurately the
// watch clock follows the phone's; it multiplies the satellite's own axis rate.
#define ASTRO_SAT_CLOCK_ERROR_S 0.5
// Neglected DUT1 (UT1 - UTC, at most 0.9 s). It moves only the Earth-fixed frame, so it acts at
// the Earth's rotation rate, not at the satellite's.
#define ASTRO_DUT1_ERROR_S 0.9
// Earth rotation rate, 360 / 86164.1 = 0.004178 deg/s, rounded up to a simple bound. It is applied
// to altitude as it is (a conservative bound: the true effect is that times cos(latitude) times
// sin(azimuth)) and to azimuth divided by the floored cos(Alt), like every sky-angle term.
#define ASTRO_EARTH_ROTATION_DEG_S 0.0042
// Minor-planet element drift: error_deg = ASTRO_ELEMENT_DRIFT_DEG_PER_DAY2 * age_days^2.
#define ASTRO_ELEMENT_DRIFT_DEG_PER_DAY2 6.1e-7
// Satellite (SGP4) element age, issue #106: position error bound
// e_km = E0 + A * |age| + B * age^2 (age in days), seen at range r as atan(e_km / r).
// Must match MODEL in tools/measure_satellite_age_error.py.
#define ASTRO_SAT_ERROR_E0_KM 1.0
#define ASTRO_SAT_ERROR_A_KM_PER_DAY 1.0
#define ASTRO_SAT_ERROR_B_KM_PER_DAY2 0.3
// Deep-space satellites (SDP4, period of 225 minutes or more), issue #125: the same form with
// e_km = E0 + A * |age| + B * age^2, rounded up from the geosynchronous measurement (GOES 18 and
// GOES 1, ages to 14 days). Must match DEEP_MODEL in tools/measure_satellite_age_error.py.
#define ASTRO_SAT_DEEP_ERROR_E0_KM 2.0
#define ASTRO_SAT_DEEP_ERROR_A_KM_PER_DAY 4.0
#define ASTRO_SAT_DEEP_ERROR_B_KM_PER_DAY2 0.4
// The longest age measured for deep-space orbits: the age limit never exceeds it.
#define ASTRO_SAT_DEEP_AGE_CAP_DAYS 14.0
// Age at which the element error seen from the perigee height reaches this angle: a satellite
// whose elements are older has no position (the "Elements too old" rule, DESIGN section 7.9).
#define ASTRO_SAT_AGE_LIMIT_DEG 1.0
// Range used when it is unknown (<= 0 or NaN) or smaller: below any satellite SGP4 handles.
#define ASTRO_SAT_MIN_RANGE_KM 100.0

// Algorithm error constant for a path (degrees of sky angle) for this build.
double astro_error_algorithm_deg(AstroPath path);
void astro_error_estimate(const AstroErrorInput *in, AstroError *out);
// SGP4 element-age error bound in degrees of sky angle for elements age_days old (either sign)
// seen at range_km: atan(e_km(|age|) / range_km), the model above. Fitted on 2026-12-11 CelesTrak
// elements for the ISS and HST propagated 0.25 to 14 days back against JPL Horizons (the
// published element sets; tools/measure_satellite_age_error.py, test/astro/data/satellites);
// every measured point is at most 0.67 of the bound. NaN for a NaN age.
double astro_satellite_element_error_deg(double age_days, double range_km);
// The same for a deep-space orbit, with the ASTRO_SAT_DEEP_ERROR_* envelope.
double astro_satellite_deep_element_error_deg(double age_days, double range_km);
// Height of the perigee above the equatorial radius in km from the Kozai mean motion (rad/min) and
// the eccentricity: a(1 - e) - Re with a = (mu / n^2)^(1/3) and the WGS-72 constants of sgp4.c
// (mu = 398600.8 km^3/s^2, Re = 6378.135 km; Vallado et al., AIAA 2006-6753). The mean motion is
// not un-Kozai'd, which is within 0.1% in a. At least ASTRO_SAT_MIN_RANGE_KM; NaN input gives that.
double astro_satellite_perigee_km(double mean_motion_rad_min, double eccentricity);
// The |age| in days at which astro_satellite_element_error_deg(age, perigee_km) reaches
// ASTRO_SAT_AGE_LIMIT_DEG: the positive root of E0 + A age + B age^2 = tan(limit) * perigee_km.
// About 3.2 days for the ISS (perigee 415 km) and 3.8 days for HST (520 km). The perigee, not the
// current range, is used so that the limit does not change during a pass.
double astro_satellite_age_limit_days(double perigee_km);
// The same for a deep-space orbit: the root of the deep envelope, at most ASTRO_SAT_DEEP_AGE_CAP_DAYS
// (the longest age measured). About 14 days (the cap) for a geosynchronous orbit.
double astro_satellite_deep_age_limit_days(double perigee_km);
// Refresh interval in ms for the displayed resolution res (0.01 or 0.1 degree): the shown value may
// drift by d = max(res / 2 - static, static / 2), so T = 2 d / rate, clamped to 1..60 s and floored
// to whole seconds; 60 s for a rate of zero.
uint32_t astro_refresh_ms(double res_deg, double static_err_deg, double rate_deg_s);
// Static error plus the mean drift over the refresh interval, rate * T / 2 (T = refresh_ms).
double astro_total_error(double static_err_deg, double rate_deg_s, uint32_t refresh_ms);
// True when the total error exceeds half the resolution or the static error exceeds res/3; once
// shown it stays until the static error drops below 0.8 of res/3 (see accuracy.c).
bool astro_error_label(double static_err_deg, double total_deg, double res_deg, bool shown);
// The error rounded up to the 1-2.5-5 series 0.0025 ... 10 degrees, as text ("0.025"); ">10"
// above 10 degrees and for NaN.
const char *astro_error_text(double err_deg);
