#include "accuracy.h"

#define EARTH_RADIUS_M 6371000.0
#define AU_M 149597870700.0
#define AU_KM 149597870.7
#define MAX_LOCATION_M 100000.0
#define ZENITH_LIMIT_DEG 89.0
#define MIN_REFRESH_MS 1000.0
#define MAX_REFRESH_MS 60000.0
// A shown error label is removed only below this fraction of the limit (hysteresis).
#define LABEL_RELEASE 0.8
#define EPSILON 1e-12

/* Algorithm constants, degrees of sky angle.
 * Full build: 1.5 times the largest error measured against JPL Horizons. Sun, Moon, planets and
 * minor planets use the 66 vectors in test/astro/test_horizons.c (max of alt error and az error *
 * cos(alt)), which asserts them in both builds. Pluto uses the single Horizons vector in
 * test_ephemeris.c (0.00046 deg); fixed objects use the 2" bound in docs/DESIGN.md section 7.9.
 * The measured errors include the truncated, compact ephemeris (issue #116), whose share is
 * at most 0.002 deg per body (sampled criterion with a 2x margin; test_vsop_truncation
 * measures at most 0.0004 deg daily over 1900-2100).
 * Low-memory build (no nutation or aberration): 1.1 times the sampled low-vs-full maximum of
 * test_accuracy.py (Sun 0.009872, planets 0.009757, minor 0.010179, Pluto 0.009480, fixed
 * 0.010370, Moon 0.004859 deg) plus the full-build constant for the path. The omitted terms are
 * deterministic, so the sampled maxima sit close to the analytic maxima and 10% covers the gap;
 * the sum is a strict bound on the error against the truth.
 * Satellites (both builds): the neglected aberration of the satellite's motion relative to the
 * observer, at most 0.0015 deg (sgp4.h), plus the neglected polar motion (about 10 m of observer
 * position, 0.0014 deg at 400 km). TEME is the true equator of date and the equation of the
 * equinoxes cancels in H = GAST + lon - RA, so the low-memory build adds nothing; the SGP4 code
 * itself is within 3e-6 km of the reference. Element age is a separate term (below). */
#define ALGO_SATELLITE 0.003
#if defined(ASTRO_LOW_MEMORY)
#define ALGO_FIXED 0.01225
#define ALGO_SUN 0.0117
#define ALGO_PLANET 0.01175
#define ALGO_MOON 0.00778
#define ALGO_PLUTO 0.01113
#define ALGO_MINOR 0.0122
#else
#define ALGO_FIXED 0.00084
#define ALGO_SUN 0.00084
#define ALGO_PLANET 0.00101
#define ALGO_MOON 0.00243
#define ALGO_PLUTO 0.0007
#define ALGO_MINOR 0.001
#endif


double astro_error_algorithm_deg(AstroPath path) {
  switch (path) {
    case ASTRO_PATH_FIXED: return ALGO_FIXED;
    case ASTRO_PATH_SUN: return ALGO_SUN;
    case ASTRO_PATH_PLANET: return ALGO_PLANET;
    case ASTRO_PATH_MOON: return ALGO_MOON;
    case ASTRO_PATH_PLUTO: return ALGO_PLUTO;
    case ASTRO_PATH_MINOR: return ALGO_MINOR;
    case ASTRO_PATH_SATELLITE: return ALGO_SATELLITE;
  }
  return ALGO_MINOR;
}

/* Saemundsson refraction in degrees at 10 C and 1010 hPa, as astro_horizontal() applies it
 * (astro_refraction_deg, Meeus chapter 16, eq. 16.4). Below -1 degree the value at -1 is used. */
static double prv_refraction_deg(double altitude_deg) {
  return astro_refraction_deg(astro_fmin(astro_fmax(altitude_deg, -1.0), 90.0));
}

static double prv_nonnegative(double value) {
  return value > 0 ? value : 0;
}

/* Error terms, summed linearly (an upper bound):
 *  - algorithm: constant per path (above);
 *  - minor-planet element age: k * age^2 with k = 6.1e-7 deg/day^2. Fitted offline on the
 *    shipped table (46 sets, 90-day spacing, 4 bodies, 2026-2036): each set propagated
 *    two-body to the epochs of JPL Horizons element sets 5 to 45 days away (5-day steps, both
 *    directions), against the position from that Horizons set (geocentric angle). The worst
 *    err/age^2 was 4.84e-7 (Ceres, x1.25 margin); it is 4.3e-7 at 5 d and 4.8e-7 at 45 d
 *    (0.00098 deg), so the quadratic shape holds. The same method over 60/120/180 d reproduces
 *    the earlier 60-day fit (5.4e-7);
 *  - satellite element age: astro_satellite_element_error_deg(age, range) (below);
 *  - location: tilt of the local vertical, acc/R_earth rad, plus parallax acc/distance rad;
 *  - refraction (altitude only): 10% of the Saemundsson value plus 0.003 deg;
 *  - time: ASTRO_CLOCK_ERROR_S times the axis rate. For a satellite the term is split:
 *    ASTRO_SAT_CLOCK_ERROR_S (the watch clock) times the axis rate, plus ASTRO_DUT1_ERROR_S times
 *    ASTRO_EARTH_ROTATION_DEG_S as a sky-angle term (DUT1 turns only the Earth-fixed frame).
 * Sky-angle terms go into altitude as they are and into azimuth divided by cos(Alt), with the
 * divisor floored at cos(89 deg) so the zenith stays finite. */
void astro_error_estimate(const AstroErrorInput *in, AstroError *out) {
  double location_m = in->location_accuracy_m;
  location_m = astro_isnan(location_m) ? MAX_LOCATION_M :
               astro_fmin(astro_fmax(location_m, 0.0), MAX_LOCATION_M);
  double sky = astro_error_algorithm_deg(in->path);
  if (in->path == ASTRO_PATH_MINOR) {
    double age = prv_nonnegative(in->element_age_days);
    sky += ASTRO_ELEMENT_DRIFT_DEG_PER_DAY2 * age * age;
  } else if (in->path == ASTRO_PATH_SATELLITE) {
    double range_km = in->distance_au * AU_KM;
    sky += (in->deep_space ? astro_satellite_deep_element_error_deg(in->element_age_days, range_km) :
                             astro_satellite_element_error_deg(in->element_age_days, range_km)) +
           ASTRO_DUT1_ERROR_S * ASTRO_EARTH_ROTATION_DEG_S;
  }
  double location_rad = location_m / EARTH_RADIUS_M;
  if (in->distance_au > 0) {
    location_rad += location_m / (in->distance_au * AU_M);
  }
  sky += location_rad / ASTRO_DEG;
  double cos_alt = astro_fmax(astro_cos(in->altitude_deg * ASTRO_DEG),
                             astro_cos(ZENITH_LIMIT_DEG * ASTRO_DEG));
  double clock_s = in->path == ASTRO_PATH_SATELLITE ? ASTRO_SAT_CLOCK_ERROR_S : ASTRO_CLOCK_ERROR_S;
  out->alt_deg = sky + clock_s * prv_nonnegative(in->rate_alt_deg_s);
  if (in->refraction) {
    out->alt_deg += 0.1 * prv_refraction_deg(in->altitude_deg) + 0.003;
  }
  out->az_deg = sky / cos_alt + clock_s * prv_nonnegative(in->rate_az_deg_s);
}

/* SGP4 element-age error (issue #106). Method: CelesTrak serves only current elements, so the
 * 2026-12-11 element sets of the ISS (25544) and HST (20580) were propagated backward 0.25 to
 * 14 days (python sgp4, which sgp4.c matches to 3e-6 km) and compared with JPL Horizons, whose
 * TLE-based trajectories join the published element sets near their own epochs (about 1 km).
 * 4020 geocentric vectors (200-min windows, 1-min steps) and 2770 airless az/el samples of passes
 * at Greenwich and Kitt Peak. Error is mostly along-track and grows about as age^2 (max ISS
 * 1.2 km at 4 d, 21 km at 10 d; HST 4.0 km at 5 d, 36 km at 14 d). The envelope
 * e = 1 + 1 * age + 0.3 * age^2 km keeps every point at or below 0.67 of it (1.5x margin) and its
 * angle, atan(e / range), every topocentric point. E0 = 1 km stands for the SGP4 error at epoch,
 * which a TLE-based reference cannot measure. Backward propagation stands in for forward; no
 * margin covers manoeuvres. Data and script: test/astro/data/satellites,
 * tools/measure_satellite_age_error.py. */
double astro_satellite_element_error_deg(double age_days, double range_km) {
  double age = astro_fabs(age_days);
  double range = range_km >= ASTRO_SAT_MIN_RANGE_KM ? range_km : ASTRO_SAT_MIN_RANGE_KM;
  double e_km = ASTRO_SAT_ERROR_E0_KM + ASTRO_SAT_ERROR_A_KM_PER_DAY * age +
                ASTRO_SAT_ERROR_B_KM_PER_DAY2 * age * age;
  return astro_atan2(e_km, range) / ASTRO_DEG;
}

/* Deep-space envelope (issue #125): 2 + 4 age + 0.4 age^2 km, from SDP4 backward propagation of
 * GOES 18 (NORAD 51850) and GOES 1 (8366) against JPL Horizons, ages 0.25 to 14 days, in
 * tools/measure_satellite_age_error.py (DEEP_MODEL) and DESIGN section 7.9. The rounded-up fit
 * keeps every measured point inside it, the GOES 18 manoeuvre at 6.5 days included. */
double astro_satellite_deep_element_error_deg(double age_days, double range_km) {
  double age = astro_fabs(age_days);
  double range = range_km >= ASTRO_SAT_MIN_RANGE_KM ? range_km : ASTRO_SAT_MIN_RANGE_KM;
  double e_km = ASTRO_SAT_DEEP_ERROR_E0_KM + ASTRO_SAT_DEEP_ERROR_A_KM_PER_DAY * age +
                ASTRO_SAT_DEEP_ERROR_B_KM_PER_DAY2 * age * age;
  return astro_atan2(e_km, range) / ASTRO_DEG;
}

double astro_satellite_perigee_km(double mean_motion_rad_min, double eccentricity) {
  const double mu = 398600.8, radius = 6378.135;  // WGS-72, as in sgp4.c
  double n = mean_motion_rad_min / 60.0;
  if (!(n > 0) || !(eccentricity >= 0 && eccentricity < 1)) return ASTRO_SAT_MIN_RANGE_KM;
  double a = astro_exp(astro_log(mu / (n * n)) / 3.0);  // cube root
  double height = a * (1.0 - eccentricity) - radius;
  return height >= ASTRO_SAT_MIN_RANGE_KM ? height : ASTRO_SAT_MIN_RANGE_KM;
}

/* Solves E0 + A x + B x^2 = tan(limit) * perigee for x > 0. The target exceeds E0 for any
 * perigee of at least ASTRO_SAT_MIN_RANGE_KM (tan(1 deg) * 100 km = 1.75 km). */
double astro_satellite_age_limit_days(double perigee_km) {
  double perigee = perigee_km >= ASTRO_SAT_MIN_RANGE_KM ? perigee_km : ASTRO_SAT_MIN_RANGE_KM;
  double target_km = astro_tan(ASTRO_SAT_AGE_LIMIT_DEG * ASTRO_DEG) * perigee;
  double room_km = astro_fmax(target_km - ASTRO_SAT_ERROR_E0_KM, 0.0);
  double a = ASTRO_SAT_ERROR_A_KM_PER_DAY, b = ASTRO_SAT_ERROR_B_KM_PER_DAY2;
  return (astro_sqrt(a * a + 4.0 * b * room_km) - a) / (2.0 * b);
}

/* The deep-space limit: the root of the deep envelope at the perigee height, capped at the
 * longest age that was measured. Beyond the cap the model is an extrapolation. */
double astro_satellite_deep_age_limit_days(double perigee_km) {
  double perigee = perigee_km >= ASTRO_SAT_MIN_RANGE_KM ? perigee_km : ASTRO_SAT_MIN_RANGE_KM;
  double target_km = astro_tan(ASTRO_SAT_AGE_LIMIT_DEG * ASTRO_DEG) * perigee;
  double room_km = astro_fmax(target_km - ASTRO_SAT_DEEP_ERROR_E0_KM, 0.0);
  double a = ASTRO_SAT_DEEP_ERROR_A_KM_PER_DAY, b = ASTRO_SAT_DEEP_ERROR_B_KM_PER_DAY2;
  double root = (astro_sqrt(a * a + 4.0 * b * room_km) - a) / (2.0 * b);
  return astro_fmin(root, ASTRO_SAT_DEEP_AGE_CAP_DAYS);
}

/* Rounds an error bound up to a fixed 1-2.5-5 series so the shown value is still an upper bound
 * and changes only at series boundaries. Text avoids snprintf %f, which the SDK lacks. */
const char *astro_error_text(double err_deg) {
  static const double values[] = {0.0025, 0.005, 0.01, 0.025, 0.05, 0.1, 0.25, 0.5,
                                  1, 2.5, 5, 10};
  static const char *const texts[] = {"0.0025", "0.005", "0.01", "0.025", "0.05", "0.1",
                                      "0.25", "0.5", "1", "2.5", "5", "10"};
  for (unsigned i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
    if (err_deg <= values[i] + EPSILON) {
      return texts[i];
    }
  }
  return ">10";
}

/* Refresh interval for a displayed resolution res (the last digit's step). The shown value may
 * drift by d = max(res / 2 - static, static / 2) between refreshes, which is the room left inside
 * half a digit, or half the static error when that is already used up. The drift is rate * T / 2
 * (the value is exact at the refresh and off by rate * T at the end of the interval, so the mean
 * is half), hence T = 2 * d / rate, clamped to [1 s, 60 s] and floored to whole seconds. 60 s when
 * the rate is zero. */
uint32_t astro_refresh_ms(double res_deg, double static_err_deg, double rate_deg_s) {
  if (!(rate_deg_s > 0)) {
    return (uint32_t)MAX_REFRESH_MS;
  }
  double static_err = prv_nonnegative(static_err_deg);
  double drift = astro_fmax(res_deg / 2.0 - static_err, static_err / 2.0);
  double ms = 2.0 * drift / rate_deg_s * 1000.0;
  if (!(ms >= MIN_REFRESH_MS)) {
    return (uint32_t)MIN_REFRESH_MS;
  }
  if (ms > MAX_REFRESH_MS) {
    return (uint32_t)MAX_REFRESH_MS;
  }
  return (uint32_t)(ms / 1000.0) * 1000u;
}

// The static error plus the mean drift over a refresh interval, rate * T / 2.
double astro_total_error(double static_err_deg, double rate_deg_s, uint32_t refresh_ms) {
  return prv_nonnegative(static_err_deg) +
         prv_nonnegative(rate_deg_s) * ((double)refresh_ms / 1000.0) / 2.0;
}

/* Whether the error is shown: when the total exceeds half the last digit. While the static error
 * is under res/3, astro_refresh_ms() lets the drift fill the budget, so the total sits at (just
 * under) res/2 and cannot carry the hysteresis; the static error does. A label is shown when the
 * total exceeds res/2 or the static error exceeds res/3, and stays until the static error falls
 * below 0.8 of res/3 and the total is within res/2. An unknown error is shown. */
bool astro_error_label(double static_err_deg, double total_deg, double res_deg, bool shown) {
  if (astro_isnan(static_err_deg) || astro_isnan(total_deg)) {
    return true;
  }
  if (total_deg > res_deg / 2.0 + EPSILON) {
    return true;
  }
  double limit = res_deg / 3.0;
  return shown ? static_err_deg >= LABEL_RELEASE * limit - EPSILON : static_err_deg > limit + EPSILON;
}
