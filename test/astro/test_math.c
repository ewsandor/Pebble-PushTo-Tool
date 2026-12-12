#include "../../src/c/astro/astro.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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


// Deterministic 64-bit generator (splitmix64).
static uint64_t s_state = 0x9e3779b97f4a7c15ULL;

static uint64_t prv_random(void) {
  uint64_t z = (s_state += 0x9e3779b97f4a7c15ULL);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31);
}

static uint64_t prv_bits(double x) {
  uint64_t bits;
  memcpy(&bits, &x, sizeof(bits));
  return bits;
}

static double prv_double(uint64_t bits) {
  double x;
  memcpy(&x, &bits, sizeof(x));
  return x;
}

// A double with random bits: every exponent (subnormals, inf and NaN included) is equally likely.
static double prv_random_bits(void) {
  return prv_double(prv_random());
}

// A finite double with random bits.
static double prv_random_finite(void) {
  double x;
  do {
    x = prv_random_bits();
  } while (!isfinite(x));
  return x;
}

// Uniform in [-limit, limit].
static double prv_random_uniform(double limit) {
  return ((double)(prv_random() >> 11) / 9007199254740992.0 * 2.0 - 1.0) * limit;
}

// Same value and sign bit, or both NaN.
static int prv_same(double a, double b) {
  return (isnan(a) && isnan(b)) || prv_bits(a) == prv_bits(b);
}

// Distance in units in the last place, on the ordered integer line of doubles.
static double prv_ulps(double a, double b) {
  if (isnan(a) || isnan(b)) return isnan(a) && isnan(b) ? 0 : INFINITY;
  int64_t ia = (int64_t)prv_bits(a), ib = (int64_t)prv_bits(b);
  if (ia < 0) ia = INT64_MIN - ia;
  if (ib < 0) ib = INT64_MIN - ib;
  uint64_t distance = ia > ib ? (uint64_t)ia - (uint64_t)ib : (uint64_t)ib - (uint64_t)ia;
  return (double)distance;
}

static const double s_specials[] = {
  0.0, -0.0, 4.9406564584124654e-324, -4.9406564584124654e-324, 2.2250738585072009e-308,
  2.2250738585072014e-308, -2.2250738585072014e-308, 1e-300, -1e-300, 1e-20, 0.25, 0.5,
  -0.5, 0.49999999999999994, -0.49999999999999994, 1.0, -1.0, 1.5, -1.5, 2.0, 2.5, -2.5,
  3.0, 4.0, 1e15, 4503599627370495.5, 4503599627370496.0, 9007199254740993.0, 1e300,
  DBL_MAX, -DBL_MAX, INFINITY, -INFINITY, NAN, -NAN,
};
#define SPECIAL_COUNT (sizeof(s_specials) / sizeof(s_specials[0]))

#define RANDOM_COUNT 10000000

static void test_sqrt(void) {
  unsigned long mismatches = 0;
  for (unsigned i = 0; i < SPECIAL_COUNT; i++) {
    mismatches += !prv_same(astro_sqrt(s_specials[i]), sqrt(s_specials[i]));
  }
  for (unsigned long i = 0; i < RANDOM_COUNT; i++) {
    double x = prv_random_bits();
    double y = fabs(x);
    mismatches += !prv_same(astro_sqrt(x), sqrt(x)) + !prv_same(astro_sqrt(y), sqrt(y));
  }
  // Hard rounding cases: squares of random doubles and their neighbours.
  for (unsigned long i = 0; i < 1000000; i++) {
    double r = prv_random_uniform(1e10);
    double x = r * r;
    double near[3] = {x, nextafter(x, 0), nextafter(x, INFINITY)};
    for (unsigned k = 0; k < 3; k++) {
      mismatches += !prv_same(astro_sqrt(near[k]), sqrt(near[k]));
    }
    uint64_t root = prv_random() >> 38;  // exact squares
    double square = (double)(root * root);
    mismatches += !prv_same(astro_sqrt(square), sqrt(square));
  }
  printf("sqrt: %lu results differ from libm (2.4e7 random, 4e6 squares and neighbours)\n",
         mismatches);
  check(mismatches == 0, "sqrt bit-identical to libm");
}

static void test_atan2(void) {
  unsigned long special_mismatches = 0;
  for (unsigned i = 0; i < SPECIAL_COUNT; i++) {
    for (unsigned j = 0; j < SPECIAL_COUNT; j++) {
      double y = s_specials[i], x = s_specials[j];
      double got = astro_atan2(y, x), want = atan2(y, x);
      // Special cases (zeros, infinities, NaN) must match exactly, sign of zero included.
      bool special = y == 0 || x == 0 || isinf(y) || isinf(x) || isnan(y) || isnan(x);
      if (special ? !prv_same(got, want) : prv_ulps(got, want) > 1) {
        printf("atan2(%g, %g): got %.17g, want %.17g\n", y, x, got, want);
        special_mismatches++;
      }
    }
  }
  double max_ulps = 0, max_ulps_unit = 0;
  unsigned long identical = 0;
  for (unsigned long i = 0; i < RANDOM_COUNT; i++) {
    double y = prv_random_finite(), x = prv_random_finite();
    double e = prv_ulps(astro_atan2(y, x), atan2(y, x));
    if (e > max_ulps) max_ulps = e;
    // Ordinary magnitudes, all quadrants: the app's arguments.
    y = prv_random_uniform(2.0);
    x = prv_random_uniform(2.0);
    double got = astro_atan2(y, x), want = atan2(y, x);
    e = prv_ulps(got, want);
    if (e > max_ulps_unit) max_ulps_unit = e;
    identical += got == want;
  }
  // Against the long double atan2l: fdlibm's atan is below 1 ulp; the rounding of y / x adds up
  // to half an ulp more in atan2.
  double max_true = 0;
  for (unsigned long i = 0; i < 1000000; i++) {
    double y = prv_random_uniform(2.0), x = prv_random_uniform(2.0);
    double got = astro_atan2(y, x);
    double ulp = nextafter(fabs(got), INFINITY) - fabs(got);
    double e = (double)(fabsl((long double)got - atan2l(y, x)) / ulp);
    if (e > max_true) max_true = e;
  }
  printf("atan2: max error %.3f ulp against atan2l\n", max_true);
  check(max_true < 2.0, "atan2 within 2 ulp of the true value");
  printf("atan2: max %.0f ulp (random bits), %.0f ulp (|x|, |y| <= 2, %.4f%% identical); "
         "%lu special-case mismatches\n", max_ulps, max_ulps_unit,
         100.0 * identical / RANDOM_COUNT, special_mismatches);
  check(special_mismatches == 0 && max_ulps <= 1 && max_ulps_unit <= 1, "atan2 within 1 ulp");

  // asin and acos through atan2 and sqrt.
  double max_asin = 0, max_acos = 0;
  for (unsigned long i = 0; i <= 2000000; i++) {
    double x = -1.0 + i * 1e-6;
    if (x > 1.0) x = 1.0;
    double e = fabs(astro_asin(x) - asin(x));
    if (e > max_asin) max_asin = e;
    e = fabs(astro_acos(x) - acos(x));
    if (e > max_acos) max_acos = e;
  }
  for (unsigned long i = 0; i < 1000000; i++) {  // close to +-1
    double x = 1.0 - ldexp((double)(prv_random() >> 11), -53 - (int)(prv_random() % 40));
    if (prv_random() & 1) x = -x;
    double e = fabs(astro_asin(x) - asin(x));
    if (e > max_asin) max_asin = e;
    e = fabs(astro_acos(x) - acos(x));
    if (e > max_acos) max_acos = e;
  }
  printf("asin max error %.3g, acos max error %.3g rad\n", max_asin, max_acos);
  check(max_asin <= 1e-15 && max_acos <= 1e-15, "asin/acos accuracy");
  check(astro_asin(1.0) == asin(1.0) && astro_asin(-1.0) == asin(-1.0) &&
            astro_acos(1.0) == 0.0 && astro_acos(-1.0) == acos(-1.0),
        "asin/acos at +-1");
  check(isnan(astro_asin(1.0000000000000002)) && isnan(astro_acos(-1.0000000000000002)) &&
            isnan(astro_asin(NAN)) && isnan(astro_acos(NAN)),
        "asin/acos outside [-1, 1]");
}

static void test_floor_round(void) {
  unsigned long floor_mismatches = 0, round_mismatches = 0;
  for (unsigned i = 0; i < SPECIAL_COUNT; i++) {
    floor_mismatches += !prv_same(astro_floor(s_specials[i]), floor(s_specials[i]));
  }
  for (unsigned long i = 0; i < RANDOM_COUNT; i++) {
    double x = prv_random_bits();
    floor_mismatches += !prv_same(astro_floor(x), floor(x));
    // Exponents below 2^31, where lround is defined on the watch (32-bit long).
    x = prv_double((prv_random() & 0x800fffffffffffffULL) |
                   ((uint64_t)(prv_random() % (1023 + 31)) << 52));
    floor_mismatches += !prv_same(astro_floor(x), floor(x));
    round_mismatches += astro_lround(x) != lround(x);
    x = prv_random_uniform(2147483647.0);
    round_mismatches += astro_lround(x) != lround(x);
  }
  // Exhaustive around integers and halves: k, k + 0.5 and both neighbours of each.
  for (long k = -2000000; k <= 2000000; k++) {
    double points[2] = {(double)k, k + 0.5};
    for (unsigned j = 0; j < 2; j++) {
      double near[3] = {points[j], nextafter(points[j], -INFINITY), nextafter(points[j], INFINITY)};
      for (unsigned n = 0; n < 3; n++) {
        floor_mismatches += !prv_same(astro_floor(near[n]), floor(near[n]));
        round_mismatches += astro_lround(near[n]) != lround(near[n]);
      }
    }
  }
  // Large magnitudes, up to the edge of the 32-bit range and past 2^52.
  for (int e = 20; e <= 62; e++) {
    for (int k = -64; k <= 64; k++) {
      double base = ldexp(1.0, e) + k * 0.5;
      double near[6] = {base, -base, nextafter(base, 0), nextafter(-base, 0),
                        nextafter(base, INFINITY), nextafter(-base, -INFINITY)};
      for (unsigned n = 0; n < 6; n++) {
        floor_mismatches += !prv_same(astro_floor(near[n]), floor(near[n]));
        if (fabs(near[n]) < 2147483647.0) {
          round_mismatches += astro_lround(near[n]) != lround(near[n]);
        }
      }
    }
  }
  printf("floor: %lu, lround: %lu results differ from libm\n", floor_mismatches,
         round_mismatches);
  check(floor_mismatches == 0, "floor identical to libm");
  check(round_mismatches == 0, "lround identical to libm below 2^31");
  check(astro_lround(NAN) == 0, "lround(NaN) is 0");
  check(astro_lround(0.49999999999999994) == 0 && astro_lround(-0.49999999999999994) == 0 &&
            astro_lround(2.5) == 3 && astro_lround(-2.5) == -3,
        "lround halfway cases");
  check(astro_lround(1e300) == LONG_MAX && astro_lround(-1e300) == LONG_MIN &&
            astro_lround(INFINITY) == LONG_MAX && astro_lround(-INFINITY) == LONG_MIN,
        "lround saturates");

  unsigned long wrap_mismatches = 0;
  for (unsigned long i = 0; i < 1000000; i++) {
    double x = prv_random_uniform(1e9);
    double want = x - ASTRO_TWO_PI * floor(x / ASTRO_TWO_PI);
    want = want >= ASTRO_TWO_PI ? 0 : (want < 0 ? want + ASTRO_TWO_PI : want);
    double got = astro_wrap(x);
    wrap_mismatches += !prv_same(got, want) || !(got >= 0 && got < ASTRO_TWO_PI);
  }
  check(wrap_mismatches == 0, "wrap with exact floor");
}

static void test_min_max(void) {
  unsigned long mismatches = 0;
  for (unsigned i = 0; i < SPECIAL_COUNT; i++) {
    for (unsigned j = 0; j < SPECIAL_COUNT; j++) {
      double a = s_specials[i], b = s_specials[j];
      // Equal values compare equal (fmin(-0, +0) may return either zero).
      double got_min = astro_fmin(a, b), want_min = fmin(a, b);
      double got_max = astro_fmax(a, b), want_max = fmax(a, b);
      mismatches += !(got_min == want_min || (isnan(got_min) && isnan(want_min)));
      mismatches += !(got_max == want_max || (isnan(got_max) && isnan(want_max)));
      mismatches += astro_fabs(a) != fabs(a) && !isnan(a);
      mismatches += astro_isnan(a) != (isnan(a) != 0) || astro_isfinite(a) != (isfinite(a) != 0);
    }
  }
  for (unsigned long i = 0; i < 1000000; i++) {
    double a = prv_random_bits(), b = prv_random_bits();
    double got_min = astro_fmin(a, b), got_max = astro_fmax(a, b);
    if (isnan(a) || isnan(b)) {
      // C99 F.9.9.2 and newlib: the other argument. (glibc follows IEEE 754-2008 minNum
      // instead and returns NaN for a signaling NaN, which the app never produces.)
      double other = isnan(a) ? b : a;
      mismatches += !prv_same(got_min, other) + !prv_same(got_max, other);
    } else {
      mismatches += got_min != fmin(a, b);
      mismatches += got_max != fmax(a, b);
    }
    mismatches += !prv_same(astro_fabs(a), fabs(a));
    mismatches += astro_isnan(a) != (isnan(a) != 0) || astro_isfinite(a) != (isfinite(a) != 0);
  }
  check(mismatches == 0, "fmin/fmax/fabs/isnan/isfinite match C99");
  check(astro_fmin(NAN, 1.0) == 1.0 && astro_fmax(1.0, NAN) == 1.0 &&
            astro_clamp_unit(NAN) == 1.0 && astro_clamp_unit(-3.0) == -1.0,
        "NaN rules of fmin/fmax and clamp_unit");
}

int main(void) {
  test_sqrt();
  test_atan2();
  test_floor_round();
  test_min_max();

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
