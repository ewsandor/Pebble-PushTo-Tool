#include "../../src/c/astro/accuracy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void check(int ok, const char *what) {
  if (!ok) {
    printf("FAIL: %s\n", what);
    failures++;
  }
}

static void near(double got, double want, double tolerance, const char *what) {
  if (!(fabs(got - want) <= tolerance)) {
    printf("FAIL: %s: got %.9f, want %.9f\n", what, got, want);
    failures++;
  }
}

static AstroErrorInput input(AstroPath path) {
  AstroErrorInput in = {0};
  in.path = path;
  return in;
}

static AstroError estimate(const AstroErrorInput *in) {
  AstroError out;
  astro_error_estimate(in, &out);
  return out;
}

// Reference Saemundsson refraction in degrees at 10 C / 1010 hPa, written independently.
static double refraction_deg(double h) {
  return 1.02 / tan((h + 10.3 / (h + 5.11)) * ASTRO_PI / 180.0) / 60.0;
}

static void test_algorithm(void) {
  for (int path = ASTRO_PATH_FIXED; path <= ASTRO_PATH_MINOR; ++path) {
    AstroErrorInput in = input((AstroPath)path);
    AstroError out = estimate(&in);
    double algorithm = astro_error_algorithm_deg((AstroPath)path);
    check(algorithm > 0 && algorithm < 0.02, "algorithm constant is in range");
    near(out.el_deg, algorithm, 1e-12, "zero inputs give the algorithm term in elevation");
    near(out.az_deg, algorithm, 1e-12, "zero inputs give the algorithm term in azimuth");
  }
#if defined(ASTRO_LOW_MEMORY)
  check(astro_error_algorithm_deg(ASTRO_PATH_PLANET) > 0.005,
        "low build includes the missing nutation and aberration");
#else
  check(astro_error_algorithm_deg(ASTRO_PATH_PLANET) < 0.002, "full build is sub-0.002 degrees");
#endif
}

static void test_element_age(void) {
  AstroErrorInput in = input(ASTRO_PATH_MINOR);
  double base = astro_error_algorithm_deg(ASTRO_PATH_MINOR);
  in.element_age_days = 30;
  near(estimate(&in).el_deg, base + 6.8e-7 * 900, 1e-12, "30-day element age");
  in.element_age_days = 120;
  near(estimate(&in).el_deg, base + 6.8e-7 * 14400, 1e-12, "120-day element age");
  in.element_age_days = 65535;  // Saturated age: large but finite.
  check(isfinite(estimate(&in).el_deg), "saturated age is finite");
  in.element_age_days = -5;
  near(estimate(&in).el_deg, base, 1e-12, "negative age is ignored");
  AstroErrorInput planet = input(ASTRO_PATH_PLANET);
  planet.element_age_days = 100;
  near(estimate(&planet).el_deg, astro_error_algorithm_deg(ASTRO_PATH_PLANET), 1e-12,
       "element age applies only to minor planets");
}

static void test_location(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  double base = astro_error_algorithm_deg(ASTRO_PATH_FIXED);
  in.location_accuracy_m = 100;
  double tilt_deg = 100.0 / 6371000.0 * 180.0 / ASTRO_PI;
  near(estimate(&in).el_deg - base, tilt_deg, 1e-12, "local vertical tilt");
  in.distance_au = 0.00257;  // About the Moon's distance.
  double parallax_deg = 100.0 / (0.00257 * 149597870700.0) * 180.0 / ASTRO_PI;
  near(estimate(&in).el_deg - base, tilt_deg + parallax_deg, 1e-12, "parallax at the Moon");
  in.location_accuracy_m = 2147483647.0;
  AstroError huge = estimate(&in);
  in.location_accuracy_m = 100000.0;
  AstroError limit = estimate(&in);
  near(huge.el_deg, limit.el_deg, 1e-12, "huge location accuracy is clamped (elevation)");
  near(huge.az_deg, limit.az_deg, 1e-12, "huge location accuracy is clamped (azimuth)");
  check(limit.el_deg - base < 1.0, "clamped location error is below a degree");
  in.location_accuracy_m = -50;
  near(estimate(&in).el_deg, base, 1e-12, "negative location accuracy is zero");
  in.location_accuracy_m = NAN;
  near(estimate(&in).el_deg, limit.el_deg, 1e-12, "unknown location accuracy is the maximum");
}

static void test_refraction(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  double base = astro_error_algorithm_deg(ASTRO_PATH_FIXED);
  in.elevation_deg = 10;
  AstroError off = estimate(&in);
  in.refraction = true;
  AstroError on = estimate(&in);
  near(on.el_deg - off.el_deg, 0.1 * refraction_deg(10) + 0.003, 1e-9, "refraction at 10 degrees");
  near(on.az_deg, off.az_deg, 1e-12, "refraction does not touch azimuth");
  in.elevation_deg = 0.5;
  near(estimate(&in).el_deg - base, 0.1 * refraction_deg(0.5) + 0.003, 1e-9,
       "refraction at 0.5 degrees");
  in.elevation_deg = -1;
  double at_minus_one = estimate(&in).el_deg;
  near(at_minus_one - base, 0.1 * refraction_deg(-1) + 0.003, 1e-9, "refraction at -1 degree");
  in.elevation_deg = -20;
  near(estimate(&in).el_deg, at_minus_one, 1e-12, "below -1 degree the value at -1 is used");
  in.elevation_deg = 90;
  near(estimate(&in).el_deg - base, 0.1 * refraction_deg(90) + 0.003, 1e-9, "refraction at zenith");
}

static void test_time(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  double base = astro_error_algorithm_deg(ASTRO_PATH_FIXED);
  in.rate_az_deg_s = 0.004;
  AstroError out = estimate(&in);
  near(out.az_deg - base, 1.9 * 0.004, 1e-12, "clock error times the azimuth rate");
  near(out.el_deg, base, 1e-12, "azimuth rate does not touch elevation");
  in.rate_az_deg_s = 0;
  in.rate_el_deg_s = 0.003;
  out = estimate(&in);
  near(out.el_deg - base, 1.9 * 0.003, 1e-12, "clock error times the elevation rate");
  near(out.az_deg, base, 1e-12, "elevation rate does not touch azimuth");
}

static void test_azimuth_scaling(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  in.location_accuracy_m = 1000;
  in.rate_az_deg_s = 0.002;  // The time term is per axis and is not scaled.
  double sky = astro_error_algorithm_deg(ASTRO_PATH_FIXED) + 1000.0 / 6371000.0 * 180.0 / ASTRO_PI;
  in.elevation_deg = 60;
  near(estimate(&in).az_deg, sky / 0.5 + 1.9 * 0.002, 1e-9, "azimuth is divided by cos(60)");
  near(estimate(&in).el_deg, sky, 1e-12, "elevation is not scaled");
  double capped = sky / cos(89.0 * ASTRO_PI / 180.0) + 1.9 * 0.002;
  in.elevation_deg = 89;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling reaches the cap at 89 degrees");
  in.elevation_deg = 89.9;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling is capped above 89 degrees");
  in.elevation_deg = 90;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling is capped at the zenith");
  in.elevation_deg = -90;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling is capped at the nadir");
}

static void test_steps_and_refresh(void) {
  near(astro_step_deg(0), 0.01, 0, "step 0");
  near(astro_step_deg(1), 0.05, 0, "step 1");
  near(astro_step_deg(2), 0.1, 0, "step 2");
  near(astro_step_deg(3), 0.5, 0, "step 3");
  near(astro_step_deg(4), 1.0, 0, "step 4");
  near(astro_step_deg(200), 1.0, 0, "step out of range is the coarsest");
  check(astro_refresh_ms(0.1, 0, 0) == 60000, "zero rate refreshes every 60 s");
  check(astro_refresh_ms(0.1, 0, -1) == 60000, "negative rate refreshes every 60 s");
  check(astro_refresh_ms(0.1, 0, NAN) == 60000, "unknown rate refreshes every 60 s");
  check(astro_refresh_ms(0.1, 0, 0.004) == 25000, "no static error: 0.1 / 0.004 = 25 s");
  check(astro_refresh_ms(0.1, 0.02, 0.004) == 15000, "static error 0.02 leaves 0.06: 15 s");
  check(astro_refresh_ms(0.1, 0, 0.1) == 1000, "exactly the 1 s floor");
  check(astro_refresh_ms(0.1, 0.01, 0.1) == 1000, "0.8 s is raised to the 1 s floor");
  check(astro_refresh_ms(0.1, 0.05, 0.004) == 1000, "static error uses the whole step: 1 s");
  check(astro_refresh_ms(0.1, 0.06, 0.004) == 1000, "static error above half a step: 1 s");
  check(astro_refresh_ms(0.1, 0, INFINITY) == 1000, "infinite rate gives the floor");
  check(astro_refresh_ms(0.002, 0, 0.002) == 1000, "exactly 1 s");
  check(astro_refresh_ms(0.003, 0, 0.002) == 1000, "1.5 s rounds down to 1 s");
  check(astro_refresh_ms(1.0, 0, 0.004) == 60000, "250 s is capped at 60 s");
  check(astro_refresh_ms(0.25, 0, 0.0045) == 55000, "55.6 s rounds down to 55 s");
  check(astro_refresh_ms(0.25, -1, 0.0045) == 55000, "negative static error is zero");
}

static void test_display_step(void) {
  // Star at 0.1 max stays at 0.1: 2 * 0.002 + 0.004 = 0.008 <= 0.1.
  check(astro_display_step(0.002, 0.004, 2, 255) == 2, "star at max 0.1 stays at index 2");
  // An honest star budget (time term 1.9 s * 0.004 plus algorithm and location) gives 0.05.
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  in.location_accuracy_m = 10;
  in.elevation_deg = 45;
  in.rate_az_deg_s = in.rate_el_deg_s = 0.004;
  AstroError honest = estimate(&in);
#if defined(ASTRO_LOW_MEMORY)
  // The low-memory star constant (0.01225) is above the 0.05 step's reach in azimuth at 45
  // degrees (2 * 0.0251 + 0.004 > 0.05): azimuth gives 0.1, elevation still gives 0.05.
  check(astro_display_step(honest.az_deg, 0.004, 0, 255) == 2 &&
        astro_display_step(honest.el_deg, 0.004, 0, 255) == 1,
        "low build: honest star at max 0.01 gives 0.1 in azimuth and 0.05 in elevation");
#else
  check(astro_display_step(honest.az_deg, 0.004, 0, 255) == 1 &&
        astro_display_step(honest.el_deg, 0.004, 0, 255) == 1,
        "star at max 0.01 with an honest budget gives index 1");
#endif
  // Near the horizon with refraction, an elevation error of about 0.06 degrees gives 0.5.
  check(astro_display_step(0.06, 0.004, 2, 255) == 3, "0.06 degree error gives index 3");
  check(astro_display_step(0.06, 0.004, 0, 255) == 3, "0.06 degree error gives index 3 at max 0");
  in.elevation_deg = 0.5;
  in.refraction = true;
  AstroError horizon = estimate(&in);
  check(horizon.el_deg > 0.03 && horizon.el_deg < 0.1, "horizon elevation error is a few hundredths");
  // A fast target: the 1 s floor still drifts 0.1 degrees.
  check(astro_display_step(0.0, 0.1, 2, 255) == 2, "boundary: 0.1 needed meets 0.1");
  check(astro_display_step(0.01, 0.1, 2, 255) == 3, "static 0.01 makes 0.1 infeasible: 0.5");
  check(astro_display_step(0.0, 0.1, 0, 255) == 2, "fast target at max 0.01 reaches 0.1");
  // Nothing qualifies: fall back to the coarsest step.
  check(astro_display_step(1.0, 0.004, 0, 255) == 4, "huge error falls back to index 4");
  check(astro_display_step(NAN, 0.004, 0, 255) == 4, "unknown error falls back to index 4");
  check(astro_display_step(0.0, 0.004, 9, 255) == 4, "max index is clamped");
  // Hysteresis. At rate 0 the limits are error <= 0.05 (index 2) and 0.04 with the margin.
  check(astro_display_step(0.045, 0, 2, 3) == 3, "hysteresis holds the coarser step");
  check(astro_display_step(0.035, 0, 2, 3) == 2, "moves finer once clearly inside the limit");
  check(astro_display_step(0.045, 0, 2, 255) == 2, "no history: 255 takes the plain result");
  check(astro_display_step(0.045, 0, 2, 1) == 2, "prev below max_index means no history");
  check(astro_display_step(0.045, 0, 2, 2) == 2, "same step stays");
  check(astro_display_step(0.06, 0, 2, 2) == 3, "going coarser is immediate");
  check(astro_display_step(0.045, 0, 2, 4) == 3, "hysteresis stops at the first coarser step that qualifies");
  check(astro_display_step(0.0045, 0, 0, 1) == 1, "hysteresis at index 0");
  check(astro_display_step(0.003, 0, 0, 1) == 0, "finer at index 0 once inside the margin");
}

// Default settings: fixed objects and planets at 20-70 degrees, 0.0045 deg/s, 10 m, max 0.1.
// Each axis picks its own step; both must stay at index 2.
static void test_default_outcomes(void) {
  static const int elevations[] = {20, 30, 45, 60, 70};
  for (int path = 0; path < 2; ++path) {
    for (size_t i = 0; i < sizeof(elevations) / sizeof(elevations[0]); ++i) {
      AstroErrorInput in = input(path ? ASTRO_PATH_PLANET : ASTRO_PATH_FIXED);
      in.distance_au = path ? 5 : 0;
      in.location_accuracy_m = 10;
      in.elevation_deg = elevations[i];
      in.refraction = true;
      in.rate_az_deg_s = in.rate_el_deg_s = 0.0045;
      AstroError out = estimate(&in);
      uint8_t az = astro_display_step(out.az_deg, 0.0045, 2, 255);
      uint8_t el = astro_display_step(out.el_deg, 0.0045, 2, 255);
      if (az != 2 || el != 2) {
        printf("  path %d el %d: az %.5f -> %u, el %.5f -> %u\n", path, elevations[i], out.az_deg,
               az, out.el_deg, el);
      }
      check(az == 2 && el == 2, "default settings keep index 2 (no visible change)");
    }
  }
}

static void test_error_text(void) {
  struct { double err; const char *text; } cases[] = {
    {0, "0.0025"}, {0.0025, "0.0025"}, {0.0026, "0.005"}, {0.0446, "0.05"}, {0.051, "0.1"},
    {0.13, "0.25"}, {0.5, "0.5"}, {0.62, "1"}, {2.4, "2.5"}, {10, "10"}, {10.5, ">10"},
    {NAN, ">10"},
  };
  for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    const char *got = astro_error_text(cases[i].err);
    if (strcmp(got, cases[i].text) != 0) {
      printf("FAIL: error text %.4f: got %s, want %s\n", cases[i].err, got, cases[i].text);
      failures++;
    }
  }
}

int main(void) {
#if defined(ASTRO_LOW_MEMORY)
  puts("accuracy budget: low");
#else
  puts("accuracy budget: full");
#endif
  test_algorithm();
  test_element_age();
  test_location();
  test_refraction();
  test_time();
  test_azimuth_scaling();
  test_steps_and_refresh();
  test_display_step();
  test_default_outcomes();
  test_error_text();
  if (failures) {
    printf("%d accuracy budget checks failed\n", failures);
    return 1;
  }
  puts("accuracy budget tests passed");
  return 0;
}
