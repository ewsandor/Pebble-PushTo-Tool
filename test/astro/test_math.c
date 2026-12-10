#include "../../src/c/astro/astro.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

static void check(int ok, const char *what) {
  if (!ok) {
    printf("FAIL: %s\n", what);
    failures++;
  }
}

// Error scaled by max(1, |reference|): relative for large values, absolute near 0..1.
static double scaled_error(double got, double want) {
  return fabs(got - want) / fmax(1.0, fabs(want));
}

static double relative_error(double got, double want) {
  return fabs(got - want) / fabs(want);
}

int main(void) {
  const double tolerance = 1e-12;

  double log_max = 0;
  for (int i = 0; i <= 600000; i++) {
    double x = pow(10.0, -300.0 + i * 0.001);
    double e = scaled_error(astro_log(x), log(x));
    if (e > log_max) log_max = e;
    double e10 = scaled_error(astro_log10(x), log10(x));
    if (e10 > log_max) log_max = e10;
  }
  double near_one_max = 0;
  for (int i = 0; i <= 3000000; i++) {
    double x = 0.5 + i * 0.5e-6;
    double e = fabs(astro_log(x) - log(x));
    if (e > near_one_max) near_one_max = e;
  }
  printf("log/log10 max scaled error, 1e-300..1e300: %.3g\n", log_max);
  printf("log max absolute error, [0.5, 2]: %.3g\n", near_one_max);
  check(log_max <= tolerance && near_one_max <= tolerance, "log accuracy");

  double exp_max = 0;
  for (int i = 0; i <= 1454000; i++) {
    double x = -745.0 + i * 0.001;
    double want = exp(x);
    if (want < 2.3e-308) continue;  // allowed to flush subnormals to zero
    double e = relative_error(astro_exp(x), want);
    if (e > exp_max) exp_max = e;
  }
  printf("exp max relative error, [-708, 709.7]: %.3g\n", exp_max);
  check(exp_max <= tolerance, "exp accuracy");
  check(astro_exp(-745.5) == 0 && astro_exp(-1e9) == 0, "exp underflow");
  check(isfinite(astro_exp(709.7)), "exp(709.7) finite");

  check(isnan(astro_log(NAN)), "log(NaN)");
  check(isnan(astro_log(-1.0)), "log(-1)");
  check(isnan(astro_log(-INFINITY)), "log(-inf)");
  check(astro_log(0.0) == -INFINITY, "log(0)");
  check(astro_log(INFINITY) == INFINITY, "log(inf)");
  check(astro_log(1.0) == 0.0, "log(1)");
  check(isfinite(astro_log(5e-324)) &&
            scaled_error(astro_log(5e-324), log(5e-324)) <= tolerance,
        "log(subnormal)");
  check(isnan(astro_log10(-2.0)) && astro_log10(0.0) == -INFINITY &&
            astro_log10(INFINITY) == INFINITY && isnan(astro_log10(NAN)),
        "log10 specials");
  check(isnan(astro_exp(NAN)), "exp(NaN)");
  check(astro_exp(710.0) == INFINITY && astro_exp(INFINITY) == INFINITY, "exp overflow");
  check(astro_exp(-INFINITY) == 0.0, "exp(-inf)");
  check(astro_exp(-746.0) == 0.0, "exp(-746)");
  check(relative_error(astro_exp(0.0), 1.0) <= tolerance, "exp(0)");

  double pressure_max = 0;
  for (int m = -500; m <= 12000; m++) {
    double v = 1.0 - 2.25577e-5 * m;
    double want = 1013.25 * exp(5.25588 * log(v));
    double got = 1013.25 * astro_exp(5.25588 * astro_log(v));
    double e = fabs(got - want);
    if (e > pressure_max) pressure_max = e;
  }
  printf("pressure max error, -500..12000 m: %.3g hPa\n", pressure_max);
  check(pressure_max <= 0.01, "pressure");

  double mag_max = 0;
  for (int i = 0; i <= 100000; i++) {
    double rd = 0.01 * pow(10000.0, i / 100000.0);
    double e = fabs(5 * astro_log10(rd) - 5 * log10(rd));
    if (e > mag_max) mag_max = e;
  }
  printf("5*log10(r*delta) max error, 0.01..100: %.3g mag\n", mag_max);
  check(mag_max <= 0.001, "distance magnitude");

  static const double g[] = {0.32, 0.32, 0.12, 0.11};
  double hg_max = 0;
  for (int b = 0; b < 4; b++) {
    for (int i = 0; i <= 1200; i++) {
      double phase = i * 0.1 * ASTRO_DEG;
      double t = tan(phase / 2);
      double ref_log = t > 0 ? log(t) : -INFINITY;
      double got_log = t > 0 ? astro_log(t) : -INFINITY;
      double rp1 = exp(-3.33 * exp(0.63 * ref_log));
      double rp2 = exp(-1.87 * exp(1.22 * ref_log));
      double gp1 = astro_exp(-3.33 * astro_exp(0.63 * got_log));
      double gp2 = astro_exp(-1.87 * astro_exp(1.22 * got_log));
      double want = -2.5 * log10((1 - g[b]) * rp1 + g[b] * rp2);
      double got = -2.5 * astro_log10((1 - g[b]) * gp1 + g[b] * gp2);
      double e = fabs(got - want);
      if (e > hg_max) hg_max = e;
    }
  }
  printf("H-G phase term max error, 0..120 deg: %.3g mag\n", hg_max);
  check(hg_max <= 0.001, "H-G magnitude");

  if (failures) return EXIT_FAILURE;
  puts("test_math passed");
  return EXIT_SUCCESS;
}
