#include "accuracy.h"

#include <math.h>

#define EARTH_RADIUS_M 6371000.0
#define AU_M 149597870700.0
#define MAX_LOCATION_M 100000.0
#define ZENITH_LIMIT_DEG 89.0
#define MIN_REFRESH_MS 1000.0
#define MAX_REFRESH_MS 60000.0
// Moving to a finer step needs this fraction of the step as margin (hysteresis).
#define FINER_MARGIN 0.8
#define EPSILON 1e-12

/* Algorithm constants, degrees of sky angle.
 * Full build: 1.5 times the largest error measured against JPL Horizons. Sun, Moon, planets and
 * minor planets use the 66 vectors in test/astro/test_horizons.c (max of el error and az error *
 * cos(el)), which asserts them in both builds. Pluto uses the single Horizons vector in
 * test_ephemeris.c (0.0002 deg); fixed objects use the 2" bound in docs/DESIGN.md section 7.9.
 * Low-memory build (no nutation or aberration): 1.1 times the sampled low-vs-full maximum of
 * test_accuracy.py (Sun 0.009872, planets 0.009757, minor 0.010179, Pluto 0.009480, fixed
 * 0.010370, Moon 0.004859 deg) plus the full-build constant for the path. The omitted terms are
 * deterministic, so the sampled maxima sit close to the analytic maxima and 10% covers the gap;
 * the sum is a strict bound on the error against the truth. */
#if defined(ASTRO_LOW_MEMORY)
#define ALGO_FIXED 0.01225
#define ALGO_SUN 0.01169
#define ALGO_PLANET 0.01165
#define ALGO_MOON 0.00778
#define ALGO_PLUTO 0.01073
#define ALGO_MINOR 0.01222
#else
#define ALGO_FIXED 0.00084
#define ALGO_SUN 0.00083
#define ALGO_PLANET 0.00091
#define ALGO_MOON 0.00243
#define ALGO_PLUTO 0.0003
#define ALGO_MINOR 0.00102
#endif

static const double STEPS_DEG[ASTRO_STEP_COUNT] = {0.01, 0.05, 0.1, 0.5, 1.0};

double astro_error_algorithm_deg(AstroPath path) {
  switch (path) {
    case ASTRO_PATH_FIXED: return ALGO_FIXED;
    case ASTRO_PATH_SUN: return ALGO_SUN;
    case ASTRO_PATH_PLANET: return ALGO_PLANET;
    case ASTRO_PATH_MOON: return ALGO_MOON;
    case ASTRO_PATH_PLUTO: return ALGO_PLUTO;
    case ASTRO_PATH_MINOR: return ALGO_MINOR;
  }
  return ALGO_MINOR;
}

/* Saemundsson refraction in degrees at 10 C and 1010 hPa: the formula astro_horizontal() uses
 * (Meeus chapter 16, eq. 16.4) for apparent elevation h. Below -1 degree the value at -1 is used. */
static double prv_refraction_deg(double elevation_deg) {
  double h = fmin(fmax(elevation_deg, -1.0), 90.0);
  return 1.02 / astro_tan((h + 10.3 / (h + 5.11)) * ASTRO_DEG) / 60.0;
}

static double prv_nonnegative(double value) {
  return value > 0 ? value : 0;
}

/* Error terms, summed linearly (an upper bound):
 *  - algorithm: constant per path (above);
 *  - minor-planet element age: k * age^2 with k = 6.8e-7 deg/day^2. Fitted offline on the
 *    shipped table (68 sets, 60-day spacing, 4 bodies): set N propagated two-body to the epoch
 *    of set N+j (j = 1..3, ages 60/120/180 d, both directions) against set N+j itself.
 *    The worst err/age^2 was 5.4e-7 (x1.25 margin); the error grows as age^2 (60 d: 0.0017
 *    deg, 120 d: 0.0070, 180 d: 0.0176 worst case), so the quadratic shape holds;
 *  - location: tilt of the local vertical, acc/R_earth rad, plus parallax acc/distance rad;
 *  - refraction (elevation only): 10% of the Saemundsson value plus 0.003 deg;
 *  - time: ASTRO_CLOCK_ERROR_S times the axis rate.
 * Sky-angle terms go into elevation as they are and into azimuth divided by cos(El), with the
 * divisor floored at cos(89 deg) so the zenith stays finite. */
void astro_error_estimate(const AstroErrorInput *in, AstroError *out) {
  double location_m = in->location_accuracy_m;
  location_m = isnan(location_m) ? MAX_LOCATION_M :
               fmin(fmax(location_m, 0.0), MAX_LOCATION_M);
  double sky = astro_error_algorithm_deg(in->path);
  if (in->path == ASTRO_PATH_MINOR) {
    double age = prv_nonnegative(in->element_age_days);
    sky += ASTRO_ELEMENT_DRIFT_DEG_PER_DAY2 * age * age;
  }
  double location_rad = location_m / EARTH_RADIUS_M;
  if (in->distance_au > 0) {
    location_rad += location_m / (in->distance_au * AU_M);
  }
  sky += location_rad / ASTRO_DEG;
  double cos_el = fmax(astro_cos(in->elevation_deg * ASTRO_DEG),
                       astro_cos(ZENITH_LIMIT_DEG * ASTRO_DEG));
  out->el_deg = sky + ASTRO_CLOCK_ERROR_S * prv_nonnegative(in->rate_el_deg_s);
  if (in->refraction) {
    out->el_deg += 0.1 * prv_refraction_deg(in->elevation_deg) + 0.003;
  }
  out->az_deg = sky / cos_el + ASTRO_CLOCK_ERROR_S * prv_nonnegative(in->rate_az_deg_s);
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

double astro_step_deg(uint8_t index) {
  return STEPS_DEG[index < ASTRO_STEP_COUNT ? index : ASTRO_STEP_COUNT - 1];
}

/* Refresh interval that keeps the shown value within half a step (the half-step rule of
 * docs/DESIGN.md section 6.2): static + rate * T / 2 <= step / 2, so
 * T = (step - 2 * static) / rate, clamped to [1 s, 60 s] and floored to whole seconds. 60 s when
 * the rate is zero; 1 s when the static error already uses the whole step. */
uint32_t astro_refresh_ms(double step_deg, double static_err_deg, double rate_deg_s) {
  if (!(rate_deg_s > 0)) {
    return (uint32_t)MAX_REFRESH_MS;
  }
  double ms = (step_deg - 2.0 * prv_nonnegative(static_err_deg)) / rate_deg_s * 1000.0;
  if (!(ms >= MIN_REFRESH_MS)) {
    return (uint32_t)MIN_REFRESH_MS;
  }
  if (ms > MAX_REFRESH_MS) {
    return (uint32_t)MAX_REFRESH_MS;
  }
  return (uint32_t)(ms / 1000.0) * 1000u;
}

// 2 * static + the drift over the 1 s refresh floor: what the step must cover at the least.
static double prv_required_deg(double static_err_deg, double rate_deg_s) {
  return 2.0 * static_err_deg + prv_nonnegative(rate_deg_s) * MIN_REFRESH_MS / 1000.0;
}

/* A step is feasible when the shown value can stay within half a step: 2 * static + rate * 1 s
 * <= step (the refresh interval can then be set, at worst at its 1 s floor; astro_refresh_ms).
 * Picks the finest feasible step from max_index, else the coarsest. Hysteresis: a step finer than
 * prev_index is taken only when 2 * static + rate * 1 s <= 0.8 * step; coarser steps are taken
 * immediately. prev_index outside [max_index, last] means no history. Call it once per axis. */
uint8_t astro_display_step(double static_err_deg, double rate_deg_s, uint8_t max_index,
                           uint8_t prev_index) {
  const uint8_t last = ASTRO_STEP_COUNT - 1;
  if (max_index > last) {
    max_index = last;
  }
  if (isnan(static_err_deg)) {
    return last;
  }
  double required = prv_required_deg(static_err_deg, rate_deg_s);
  uint8_t index = max_index;
  while (index < last && required > STEPS_DEG[index] + EPSILON) {
    ++index;
  }
  if (prev_index >= max_index && prev_index <= last) {
    while (index < prev_index && required > FINER_MARGIN * STEPS_DEG[index] + EPSILON) {
      ++index;
    }
  }
  return index;
}
