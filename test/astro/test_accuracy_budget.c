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
    near(out.alt_deg, algorithm, 1e-12, "zero inputs give the algorithm term in altitude");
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
  near(estimate(&in).alt_deg, base + 6.1e-7 * 900, 1e-12, "30-day element age");
  in.element_age_days = 120;
  near(estimate(&in).alt_deg, base + 6.1e-7 * 14400, 1e-12, "120-day element age");
#if !defined(ASTRO_LOW_MEMORY)
  // Half the 90-day element spacing with a manual (30 m) location keeps the static error
  // under res/3 at 0.01 degrees, so no error label is shown (docs/DESIGN.md section 7.9).
  in.element_age_days = 45;
  in.location_accuracy_m = 30;
  in.distance_au = 1;
  check(estimate(&in).alt_deg < 0.01 / 3 && estimate(&in).az_deg < 0.01 / 3,
        "45-day element age stays under res/3 at 0.01 degrees");
  in.location_accuracy_m = 0;
  in.distance_au = 0;
#endif
  in.element_age_days = 65535;  // Saturated age: large but finite.
  check(isfinite(estimate(&in).alt_deg), "saturated age is finite");
  in.element_age_days = -5;
  near(estimate(&in).alt_deg, base, 1e-12, "negative age is ignored");
  AstroErrorInput planet = input(ASTRO_PATH_PLANET);
  planet.element_age_days = 100;
  near(estimate(&planet).alt_deg, astro_error_algorithm_deg(ASTRO_PATH_PLANET), 1e-12,
       "element age applies only to minor planets");
}

static void test_location(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  double base = astro_error_algorithm_deg(ASTRO_PATH_FIXED);
  in.location_accuracy_m = 100;
  double tilt_deg = 100.0 / 6371000.0 * 180.0 / ASTRO_PI;
  near(estimate(&in).alt_deg - base, tilt_deg, 1e-12, "local vertical tilt");
  in.distance_au = 0.00257;  // About the Moon's distance.
  double parallax_deg = 100.0 / (0.00257 * 149597870700.0) * 180.0 / ASTRO_PI;
  near(estimate(&in).alt_deg - base, tilt_deg + parallax_deg, 1e-12, "parallax at the Moon");
  in.location_accuracy_m = 2147483647.0;
  AstroError huge = estimate(&in);
  in.location_accuracy_m = 100000.0;
  AstroError limit = estimate(&in);
  near(huge.alt_deg, limit.alt_deg, 1e-12, "huge location accuracy is clamped (altitude)");
  near(huge.az_deg, limit.az_deg, 1e-12, "huge location accuracy is clamped (azimuth)");
  check(limit.alt_deg - base < 1.0, "clamped location error is below a degree");
  in.location_accuracy_m = -50;
  near(estimate(&in).alt_deg, base, 1e-12, "negative location accuracy is zero");
  in.location_accuracy_m = NAN;
  near(estimate(&in).alt_deg, limit.alt_deg, 1e-12, "unknown location accuracy is the maximum");
}

static void test_refraction(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  double base = astro_error_algorithm_deg(ASTRO_PATH_FIXED);
  in.altitude_deg = 10;
  AstroError off = estimate(&in);
  in.refraction = true;
  AstroError on = estimate(&in);
  near(on.alt_deg - off.alt_deg, 0.1 * refraction_deg(10) + 0.003, 1e-9, "refraction at 10 degrees");
  near(on.az_deg, off.az_deg, 1e-12, "refraction does not touch azimuth");
  in.altitude_deg = 0.5;
  near(estimate(&in).alt_deg - base, 0.1 * refraction_deg(0.5) + 0.003, 1e-9,
       "refraction at 0.5 degrees");
  in.altitude_deg = -1;
  double at_minus_one = estimate(&in).alt_deg;
  near(at_minus_one - base, 0.1 * refraction_deg(-1) + 0.003, 1e-9, "refraction at -1 degree");
  in.altitude_deg = -20;
  near(estimate(&in).alt_deg, at_minus_one, 1e-12, "below -1 degree the value at -1 is used");
  in.altitude_deg = 90;
  near(estimate(&in).alt_deg - base, 0.1 * refraction_deg(90) + 0.003, 1e-9, "refraction at zenith");
}

static void test_time(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  double base = astro_error_algorithm_deg(ASTRO_PATH_FIXED);
  in.rate_az_deg_s = 0.004;
  AstroError out = estimate(&in);
  near(out.az_deg - base, 1.9 * 0.004, 1e-12, "clock error times the azimuth rate");
  near(out.alt_deg, base, 1e-12, "azimuth rate does not touch altitude");
  in.rate_az_deg_s = 0;
  in.rate_alt_deg_s = 0.003;
  out = estimate(&in);
  near(out.alt_deg - base, 1.9 * 0.003, 1e-12, "clock error times the altitude rate");
  near(out.az_deg, base, 1e-12, "altitude rate does not touch azimuth");
}

static void test_azimuth_scaling(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  in.location_accuracy_m = 1000;
  in.rate_az_deg_s = 0.002;  // The time term is per axis and is not scaled.
  double sky = astro_error_algorithm_deg(ASTRO_PATH_FIXED) + 1000.0 / 6371000.0 * 180.0 / ASTRO_PI;
  in.altitude_deg = 60;
  near(estimate(&in).az_deg, sky / 0.5 + 1.9 * 0.002, 1e-9, "azimuth is divided by cos(60)");
  near(estimate(&in).alt_deg, sky, 1e-12, "altitude is not scaled");
  double capped = sky / cos(89.0 * ASTRO_PI / 180.0) + 1.9 * 0.002;
  in.altitude_deg = 89;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling reaches the cap at 89 degrees");
  in.altitude_deg = 89.9;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling is capped above 89 degrees");
  in.altitude_deg = 90;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling is capped at the zenith");
  in.altitude_deg = -90;
  near(estimate(&in).az_deg, capped, 1e-9, "scaling is capped at the nadir");
}

static void test_refresh(void) {
  // d = max(res / 2 - static, static / 2); T = 2 d / rate, clamped to 1..60 s, whole seconds.
  check(astro_refresh_ms(0.1, 0, 0) == 60000, "zero rate refreshes every 60 s");
  check(astro_refresh_ms(0.1, 0, -1) == 60000, "negative rate refreshes every 60 s");
  check(astro_refresh_ms(0.1, 0, NAN) == 60000, "unknown rate refreshes every 60 s");
  check(astro_refresh_ms(0.1, 0, 0.004) == 25000, "no static error: 0.1 / 0.004 = 25 s");
  check(astro_refresh_ms(0.1, 0.02, 0.004) == 15000, "static 0.02 leaves 0.03: 2 * 0.03 / 0.004 = 15 s");
  check(astro_refresh_ms(0.1, 0.05, 0.004) == 12000, "static at half the resolution: d = static / 2 = 0.025, 12 s");
  check(astro_refresh_ms(0.1, 0.06, 0.004) == 15000, "static above half the resolution: d = 0.03, 15 s");
  check(astro_refresh_ms(0.1, -1, 0.004) == 25000, "negative static error is zero");
  check(astro_refresh_ms(0.01, 0, 0.0045) == 2000, "0.01 / 0.0045 = 2.2 s rounds down to 2 s");
  check(astro_refresh_ms(0.1, 0, 0.1) == 1000, "exactly the 1 s floor");
  check(astro_refresh_ms(0.01, 0.0, 0.1) == 1000, "0.1 s is raised to the 1 s floor");
  check(astro_refresh_ms(0.1, 0, INFINITY) == 1000, "infinite rate gives the floor");
  check(astro_refresh_ms(0.002, 0, 0.002) == 1000, "exactly 1 s");
  check(astro_refresh_ms(0.003, 0, 0.002) == 1000, "1.5 s rounds down to 1 s");
  check(astro_refresh_ms(1.0, 0, 0.004) == 60000, "250 s is capped at 60 s");
  check(astro_refresh_ms(0.5, 0, 0.0045) == 60000, "111 s is capped at 60 s");
  check(astro_refresh_ms(0.25, 0, 0.0045) == 55000, "55.6 s rounds down to 55 s");
}

static void test_total_and_label(void) {
  near(astro_total_error(0.01, 0.004, 5000), 0.02, 1e-12, "total = static + rate * T / 2");
  near(astro_total_error(0.01, 0, 60000), 0.01, 1e-12, "zero rate adds no drift");
  near(astro_total_error(-1, 0.004, 0), 0, 1e-12, "negative static error is zero");
  // With room left (static < res / 2) the refresh uses exactly the room: total = res / 2.
  uint32_t ms = astro_refresh_ms(0.1, 0.02, 0.004);
  near(astro_total_error(0.02, 0.004, ms), 0.05, 1e-12, "the refresh uses the room left");
  check(!astro_error_label(0.02, astro_total_error(0.02, 0.004, ms), 0.1, false),
        "total at half the resolution is not labelled");
  // Static error already above half the resolution: labelled with 1.5 * static.
  ms = astro_refresh_ms(0.1, 0.06, 0.004);
  near(astro_total_error(0.06, 0.004, ms), 0.09, 1e-12, "total is 1.5 * static");
  check(astro_error_label(0.06, astro_total_error(0.06, 0.004, ms), 0.1, false), "0.09 > 0.05: labelled");
  // A 1 s floor leaves the drift over budget: labelled.
  ms = astro_refresh_ms(0.01, 0.0, 0.05);
  check(astro_error_label(0.0, astro_total_error(0.0, 0.05, ms), 0.01, false), "floor-limited: labelled");
  check(!astro_error_label(0.02, 0.05, 0.1, false), "exactly half the resolution is not labelled");
  check(astro_error_label(0.02, 0.0501, 0.1, false), "total just above half is labelled");
  check(astro_error_label(0.034, 0.049, 0.1, false), "static above res/3 is labelled");
  // Hysteresis on the static error (res/3 = 0.0333; release below 0.0267).
  check(astro_error_label(0.030, 0.049, 0.1, true), "shown label holds at 0.9 of res/3");
  check(!astro_error_label(0.030, 0.049, 0.1, false), "not shown stays off at 0.9 of res/3");
  check(!astro_error_label(0.026, 0.049, 0.1, true), "shown label clears below 0.8 of res/3");
  // Regression: a label shown once must clear when the refresh fills the budget (total ~ res/2).
  ms = astro_refresh_ms(0.1, 0.01, 0.004);
  check(!astro_error_label(0.01, astro_total_error(0.01, 0.004, ms), 0.1, true),
        "a shown label clears once the static error is small");
  check(astro_error_label(NAN, 0.0, 0.1, false), "unknown error is labelled");
  check(astro_error_label(0.0, NAN, 0.1, true), "unknown total stays labelled");
  check(!astro_error_label(0.0, 0.0, 0.01, true), "zero error clears the label");
}

typedef struct {
  uint32_t ms;
  double total;
  bool label;
} Axis;

static Axis axis(double static_err, double rate, double res) {
  Axis a;
  a.ms = astro_refresh_ms(res, static_err, rate);
  a.total = astro_total_error(static_err, rate, a.ms);
  a.label = astro_error_label(static_err, a.total, res, false);
  return a;
}

// Default settings: fixed objects and planets at 20-60 degrees (70 in the full build), 0.0045
// deg/s, 10 m, refraction on, res 0.1: no label on either axis.
static void test_default_outcomes(void) {
#if defined(ASTRO_LOW_MEMORY)
  static const int altitudes[] = {20, 30, 45, 60};
#else
  static const int altitudes[] = {20, 30, 45, 60, 70};
#endif
  for (int path = 0; path < 2; ++path) {
    for (size_t i = 0; i < sizeof(altitudes) / sizeof(altitudes[0]); ++i) {
      AstroErrorInput in = input(path ? ASTRO_PATH_PLANET : ASTRO_PATH_FIXED);
      in.distance_au = path ? 5 : 0;
      in.location_accuracy_m = 10;
      in.altitude_deg = altitudes[i];
      in.refraction = true;
      in.rate_az_deg_s = in.rate_alt_deg_s = 0.0045;
      AstroError out = estimate(&in);
      Axis az = axis(out.az_deg, 0.0045, 0.1);
      Axis alt = axis(out.alt_deg, 0.0045, 0.1);
      if (az.label || alt.label) {
        printf("  path %d alt %d: az %.5f total %.5f, alt %.5f total %.5f\n", path, altitudes[i],
               out.az_deg, az.total, out.alt_deg, alt.total);
      }
      check(!az.label && !alt.label, "default settings show no label");
    }
  }
}

// A star at 45 degrees at res 0.01.
static void test_star_at_precise(void) {
  AstroErrorInput in = input(ASTRO_PATH_FIXED);
  in.location_accuracy_m = 30;
  in.altitude_deg = 45;
  in.refraction = true;
  in.rate_az_deg_s = in.rate_alt_deg_s = 0.0035;
  AstroError out = estimate(&in);
  Axis az = axis(out.az_deg, 0.0035, 0.01);
  Axis alt = axis(out.alt_deg, 0.0035, 0.01);
  printf("  star 45 deg res 0.01: az static %.5f T %u total %.5f %s, alt static %.5f T %u total %.5f %s\n",
         out.az_deg, (unsigned)az.ms, az.total, astro_error_text(az.total), out.alt_deg,
         (unsigned)alt.ms, alt.total, astro_error_text(alt.total));
#if !defined(ASTRO_LOW_MEMORY)
  check(az.label && alt.label, "star at 45 deg and res 0.01 is labelled");
  check(strcmp(astro_error_text(alt.total), "0.025") == 0, "altitude label is 0.025");
  check(strcmp(astro_error_text(az.total), "0.025") == 0, "azimuth label is 0.025");
  check(alt.ms >= 1000 && alt.ms <= 5000 && az.ms >= 1000 && az.ms <= 5000,
        "refresh interval is between 1 and 5 s");
#else
  check(az.label && alt.label, "low-memory star at res 0.01 is labelled");
#endif
}

/* Satellite element age (issue #106). The measured maxima are the table printed by
 * tools/measure_satellite_age_error.py from test/astro/data/satellites (the 2026-12-11 ISS and
 * HST elements propagated back against JPL Horizons). */
static void test_satellite(void) {
  check(astro_error_algorithm_deg(ASTRO_PATH_SATELLITE) > 0 &&
        astro_error_algorithm_deg(ASTRO_PATH_SATELLITE) < 0.01, "satellite algorithm constant");
  near(astro_satellite_element_error_deg(0, 500), atan(1.0 / 500) * 180 / ASTRO_PI, 1e-12,
       "satellite error at epoch is E0 at the range");
  near(astro_satellite_element_error_deg(-3, 800), astro_satellite_element_error_deg(3, 800),
       1e-15, "satellite error uses |age|");
  double previous = -1;
  for (int step = 0; step <= 600; ++step) {
    double age = step * 0.05;
    double err = astro_satellite_element_error_deg(age, 700);
    check(err > previous, "satellite error grows with age");
    check(astro_satellite_element_error_deg(age, 1500) < err, "satellite error falls with range");
    previous = err;
  }
  check(isnan(astro_satellite_element_error_deg(NAN, 500)), "NaN age gives NaN");
  near(astro_satellite_element_error_deg(1, 0), astro_satellite_element_error_deg(1, 100), 1e-15,
       "unknown range uses the minimum range");
  near(astro_satellite_element_error_deg(1, NAN), astro_satellite_element_error_deg(1, 100),
       1e-15, "NaN range uses the minimum range");

  // Cutoff ages: 1 degree (no position, #107) at 3.68 d (500 km) and 7.65 d (1500 km); 0.1 and
  // 0.05 degree at 1.19 d and 0.28 d at 1500 km, and already at epoch at 500 km.
  static const struct { double limit, range, age; } cutoffs[] = {
    {1.0, 500, 3.6753}, {1.0, 1500, 7.6457}, {0.1, 1500, 1.1918}, {0.05, 1500, 0.2847},
  };
  for (unsigned i = 0; i < sizeof(cutoffs) / sizeof(cutoffs[0]); ++i) {
    check(astro_satellite_element_error_deg(cutoffs[i].age - 0.001, cutoffs[i].range) <
          cutoffs[i].limit, "below the limit just before the cutoff age");
    check(astro_satellite_element_error_deg(cutoffs[i].age + 0.001, cutoffs[i].range) >
          cutoffs[i].limit, "above the limit just after the cutoff age");
  }
  check(astro_satellite_element_error_deg(0, 500) > 0.1, "0.1 degree is out of reach at 500 km");

  // Measured km maxima (age of the maximum, km) per age window, ISS and HST. The bound at a
  // 1000 km range, converted back to km, must exceed each by a 1.4x margin.
  static const double km[][2] = {
    {0.216, 0.230}, {0.303, 0.094}, {0.483, 0.127}, {0.569, 0.128}, {1.034, 0.241},
    {1.038, 0.140}, {1.998, 0.438}, {2.045, 0.236}, {3.027, 1.165}, {3.017, 0.610},
    {3.932, 1.228}, {4.058, 1.987}, {5.059, 1.562}, {5.036, 3.981}, {7.054, 9.476},
    {7.056, 12.209}, {10.020, 21.215}, {10.054, 27.768}, {13.954, 15.286}, {14.029, 35.940},
  };
  for (unsigned i = 0; i < sizeof(km) / sizeof(km[0]); ++i) {
    double bound_km = tan(astro_satellite_element_error_deg(km[i][0], 1000) * ASTRO_PI / 180) *
                      1000;
    if (!(bound_km >= 1.4 * km[i][1])) {
      printf("FAIL: satellite km bound at %.3f d: %.3f for measured %.3f\n", km[i][0], bound_km,
             km[i][1]);
      failures++;
    }
  }
  // Measured topocentric maxima (age, sky-angle degrees, range km) per +-1 day window.
  static const double angle[][3] = {
    {0.046, 0.0257, 487.8}, {1.215, 0.0046, 1569.5}, {1.420, 0.0145, 816.4},
    {1.979, 0.0324, 576.6}, {2.946, 0.0729, 716.2}, {3.013, 0.1261, 443.0},
    {3.304, 0.0365, 652.5}, {4.281, 0.1548, 604.8}, {5.980, 0.5458, 419.3},
    {5.258, 0.3456, 629.7}, {7.913, 1.6054, 451.3}, {7.211, 1.1101, 619.8},
    {10.948, 2.9869, 420.5}, {10.142, 2.4198, 623.2}, {13.848, 1.9396, 423.2},
    {13.072, 3.1395, 624.9},
  };
  for (unsigned i = 0; i < sizeof(angle) / sizeof(angle[0]); ++i) {
    double bound = astro_satellite_element_error_deg(angle[i][0], angle[i][2]);
    if (!(bound >= 1.4 * angle[i][1])) {
      printf("FAIL: satellite angle bound at %.3f d: %.4f for measured %.4f\n", angle[i][0],
             bound, angle[i][1]);
      failures++;
    }
  }

  // The estimate adds the term to the sky angle, with the range from distance_au.
  AstroErrorInput in = input(ASTRO_PATH_SATELLITE);
  in.element_age_days = 2;
  in.distance_au = 500.0 / 149597870.7;
  in.altitude_deg = 30;
  AstroError out = estimate(&in);
  double sky = astro_error_algorithm_deg(ASTRO_PATH_SATELLITE) +
               astro_satellite_element_error_deg(2, 500) +
               ASTRO_DUT1_ERROR_S * ASTRO_EARTH_ROTATION_DEG_S;
  near(out.alt_deg, sky, 1e-12, "satellite estimate in altitude");
  near(out.az_deg, sky / cos(30 * ASTRO_PI / 180), 1e-9, "satellite estimate in azimuth");

  // Deep-space orbits use the deep envelope 2 + 4 age + 0.4 age^2 km (issue #125).
  near(ASTRO_SAT_DEEP_ERROR_E0_KM, 2.0, 0, "deep E0");
  near(ASTRO_SAT_DEEP_ERROR_A_KM_PER_DAY, 4.0, 0, "deep A");
  near(ASTRO_SAT_DEEP_ERROR_B_KM_PER_DAY2, 0.4, 0, "deep B");
  near(astro_satellite_deep_element_error_deg(0, 36000), atan(2.0 / 36000) * 180 / ASTRO_PI, 1e-12,
       "deep error at the epoch is E0");
  near(astro_satellite_deep_element_error_deg(-10, 36000),
       atan((2.0 + 40.0 + 40.0) / 36000) * 180 / ASTRO_PI, 1e-12, "deep error at 10 days, either sign");
  near(astro_satellite_deep_element_error_deg(10, 36000), astro_satellite_deep_element_error_deg(-10, 36000),
       1e-15, "deep error ignores the sign of the age");
  check(astro_satellite_deep_element_error_deg(5, 36000) > astro_satellite_element_error_deg(5, 36000),
        "the deep envelope is above the low-orbit one");
  check(isnan(astro_satellite_deep_element_error_deg(NAN, 36000)), "deep: NaN age gives NaN");
  near(astro_satellite_deep_element_error_deg(1, 0), astro_satellite_deep_element_error_deg(1, 100),
       1e-15, "deep: unknown range clamps");
  AstroErrorInput deep = input(ASTRO_PATH_SATELLITE);
  deep.element_age_days = 6;
  deep.distance_au = 37000.0 / 149597870.7;
  deep.altitude_deg = 30;
  AstroError deep_out;
  double deep_sky = astro_error_algorithm_deg(ASTRO_PATH_SATELLITE) +
                    astro_satellite_deep_element_error_deg(6, 37000) +
                    ASTRO_DUT1_ERROR_S * ASTRO_EARTH_ROTATION_DEG_S;
  deep.deep_space = true;
  deep_out = estimate(&deep);
  near(deep_out.alt_deg, deep_sky, 1e-12, "deep-space estimate uses the deep envelope");
  deep.deep_space = false;
  check(estimate(&deep).alt_deg < deep_out.alt_deg, "the same input without the flag has the LOW envelope");

  // Clock term: 0.5 s times the axis rate for a satellite (and 1.9 s for any other path); DUT1
  // enters as Earth rotation only, so a moving satellite adds nothing for DUT1 beyond that.
  in.rate_alt_deg_s = 1.0;
  in.rate_az_deg_s = 2.0;
  AstroError moving = estimate(&in);
  near(moving.alt_deg - out.alt_deg, ASTRO_SAT_CLOCK_ERROR_S * 1.0, 1e-12,
       "satellite clock term in altitude");
  near(moving.az_deg - out.az_deg, ASTRO_SAT_CLOCK_ERROR_S * 2.0, 1e-12,
       "satellite clock term in azimuth");
  near(ASTRO_SAT_CLOCK_ERROR_S, 0.5, 0, "satellite watch clock offset");
  near(ASTRO_DUT1_ERROR_S * ASTRO_EARTH_ROTATION_DEG_S, 0.00378, 1e-9, "DUT1 sky term");
  // A stationary satellite's time term is the DUT1 Earth-rotation bound alone (about 0.004 deg).
  AstroErrorInput still = input(ASTRO_PATH_SATELLITE);
  still.distance_au = 500.0 / 149597870.7;
  still.altitude_deg = 0;
  AstroError at_epoch = estimate(&still);
  near(at_epoch.alt_deg, astro_error_algorithm_deg(ASTRO_PATH_SATELLITE) +
       astro_satellite_element_error_deg(0, 500) + 0.00378, 1e-12, "stationary satellite");
  // The other paths keep the 1.9 s term.
  AstroErrorInput star = input(ASTRO_PATH_FIXED);
  star.rate_alt_deg_s = 0.001;
  star.altitude_deg = 0;
  near(estimate(&star).alt_deg - astro_error_algorithm_deg(ASTRO_PATH_FIXED), 1.9 * 0.001, 1e-12, "other paths keep 1.9 s");
}

// Age limit: the |age| at which the element error seen at the perigee height reaches 1 degree.
static void test_age_limit(void) {
  // ISS perigee about 415 km, HST about 520 km: 3.2 d and 3.8 d (issue #107).
  double iss = astro_satellite_age_limit_days(415);
  double hst = astro_satellite_age_limit_days(520);
  near(iss, 3.19, 0.02, "ISS age limit about 3.2 d");
  near(hst, 3.77, 0.03, "HST age limit about 3.8 d");
  // The definition: the error at the limit is 1 degree at the perigee height.
  for (double perigee = 100; perigee <= 3000; perigee += 130) {
    double limit = astro_satellite_age_limit_days(perigee);
    near(astro_satellite_element_error_deg(limit, perigee), 1.0, 1e-9, "error at the limit is 1 degree");
    check(astro_satellite_element_error_deg(limit * 0.99, perigee) < 1.0, "below the limit");
    check(astro_satellite_element_error_deg(limit * 1.01, perigee) > 1.0, "above the limit");
  }
  near(astro_satellite_age_limit_days(0), astro_satellite_age_limit_days(100), 1e-12,
       "low perigee clamps to the minimum range");
  near(astro_satellite_age_limit_days(NAN), astro_satellite_age_limit_days(100), 1e-12,
       "NaN perigee clamps to the minimum range");
  // Perigee from the mean motion: ISS 15.49835282 rev/day, e 0.0007181 -> about 414 km.
  near(astro_satellite_perigee_km(15.49835282 * 2 * ASTRO_PI / 1440, 0.0007181), 414, 3,
       "ISS perigee height");
  near(astro_satellite_perigee_km(0.0, 0.1), 100, 0, "no mean motion clamps");
  near(astro_satellite_perigee_km(1.0, 0.0), 100, 0, "a decayed orbit clamps");
  near(astro_satellite_perigee_km(NAN, 0.1), 100, 0, "NaN clamps");
}

// Deep-space age limit: the root of the deep envelope at the perigee height, at most 14 days.
static void test_deep_age_limit(void) {
  near(ASTRO_SAT_DEEP_AGE_CAP_DAYS, 14.0, 0, "the cap is 14 days");
  // A geosynchronous perigee (about 35 700 km): the root is far beyond 14 days, the cap applies.
  near(astro_satellite_deep_age_limit_days(35700), 14.0, 0, "geosynchronous: capped at 14 days");
  // A low deep-space perigee: below the cap, the 1 degree root of the deep envelope.
  // (Below 115 km, E0 alone exceeds 1 degree and the limit is 0.)
  for (double perigee = 150; perigee <= 600; perigee += 50) {
    double limit = astro_satellite_deep_age_limit_days(perigee);
    check(limit <= ASTRO_SAT_DEEP_AGE_CAP_DAYS, "never beyond the cap");
    if (limit < ASTRO_SAT_DEEP_AGE_CAP_DAYS) {
      near(astro_satellite_deep_element_error_deg(limit, perigee), 1.0, 1e-9,
           "deep: error at the limit is 1 degree");
      check(astro_satellite_deep_element_error_deg(limit * 1.01, perigee) > 1.0, "deep: above the limit");
    }
  }
  // 2 + 4 x + 0.4 x^2 = tan(1 deg) * perigee: 500 km gives 8.73 - 2 = 6.73 km of room.
  near(astro_satellite_deep_age_limit_days(500), (sqrt(16.0 + 1.6 * (tan(ASTRO_PI / 180) * 500 - 2.0)) - 4.0) / 0.8,
       1e-9, "deep root at 500 km");
  // The knee: the root reaches 14 days where tan(1 deg) * perigee = 2 + 56 + 78.4 km.
  double knee = (2.0 + 4.0 * 14 + 0.4 * 196) / tan(ASTRO_PI / 180);
  check(astro_satellite_deep_age_limit_days(knee * 0.99) < 14.0 &&
        astro_satellite_deep_age_limit_days(knee * 1.01) == 14.0, "the cap starts at the knee perigee");
  near(astro_satellite_deep_age_limit_days(0), astro_satellite_deep_age_limit_days(100), 1e-12,
       "deep: low perigee clamps");
  near(astro_satellite_deep_age_limit_days(NAN), astro_satellite_deep_age_limit_days(100), 1e-12,
       "deep: NaN perigee clamps");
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
  test_refresh();
  test_total_and_label();
  test_default_outcomes();
  test_star_at_precise();
  test_error_text();
  test_satellite();
  test_age_limit();
  test_deep_age_limit();
  if (failures) {
    printf("%d accuracy budget checks failed\n", failures);
    return 1;
  }
  puts("accuracy budget tests passed");
  return 0;
}
