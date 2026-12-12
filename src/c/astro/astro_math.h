#pragma once

/* The only home of math functions in app code (issue #120). Nothing here calls newlib's libm,
 * which on the watch would link soft-float code, argument-reduction tables and the errno and
 * stdio state its wrappers use. Do not include <math.h> in app code: call these instead.
 *
 * Accuracy: astro_sqrt, astro_floor, astro_lround, astro_fabs, astro_fmin and astro_fmax are
 * exact (the same results as IEEE 754 and C99); astro_atan2 is fdlibm's, within 1 ulp; sin, cos,
 * tan, exp, log and log10 are within a few ulp (about 1e-15 relative, see astro_math.c). The host
 * tests in test/astro/test_math.c check each against libm over its domain. */

#include <stdbool.h>

#define ASTRO_PI 3.14159265358979323846
#define ASTRO_TWO_PI (2.0 * ASTRO_PI)
#define ASTRO_DEG (ASTRO_PI / 180.0)
#define ASTRO_ARCSEC (ASTRO_DEG / 3600.0)
#define ASTRO_INFINITY (__builtin_inf())
#define ASTRO_NAN (__builtin_nan(""))

// Compiler built-ins: inline bit tests and compares, never a libm call (newlib's isfinite and
// isnan macros call __fpclassifyd).
static inline bool astro_isfinite(double x) { return __builtin_isfinite(x); }
static inline bool astro_isnan(double x) { return __builtin_isnan(x); }
static inline double astro_fabs(double x) { return __builtin_fabs(x); }

// C99 fmin/fmax (and newlib's): when one argument is NaN, the other is returned.
static inline double astro_fmin(double a, double b) {
  return astro_isnan(a) ? b : (astro_isnan(b) ? a : (a < b ? a : b));
}

static inline double astro_fmax(double a, double b) {
  return astro_isnan(a) ? b : (astro_isnan(b) ? a : (a > b ? a : b));
}

// Clamps to [-1, 1] for asin and acos; NaN gives 1, as fmax(-1, fmin(1, NaN)) does.
static inline double astro_clamp_unit(double x) {
  return astro_fmax(-1.0, astro_fmin(1.0, x));
}

// Correctly rounded square root (fdlibm e_sqrt.c); sqrt(-x) is NaN.
double astro_sqrt(double x);
// atan2(y, x) in [-pi, pi] (fdlibm e_atan2.c and s_atan.c), within 1 ulp.
double astro_atan2(double y, double x);
// asin and acos through atan2 and sqrt; arguments outside [-1, 1] give NaN.
double astro_asin(double value);
double astro_acos(double value);
// sin/cos without newlib's arbitrary-size argument reduction (see astro_math.c).
void astro_sincos(double angle, double *sine, double *cosine);
double astro_sin(double angle);
double astro_cos(double angle);
double astro_tan(double angle);
double astro_exp(double x);
double astro_log(double x);
double astro_log10(double x);
// Largest integer not greater than x, exact for every double; +-0, inf and NaN pass through.
double astro_floor(double x);
// C99 lround: nearest integer, halfway cases away from zero. NaN gives 0 and results outside
// the range of long saturate, as the watch's (long) conversion of lround does.
long astro_lround(double x);
// The angle reduced to [0, 2 pi).
double astro_wrap(double angle);
