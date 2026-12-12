#include "astro_math.h"

#include <stddef.h>
#include <stdint.h>
#include <limits.h>

/* astro_sqrt, astro_atan2 and prv_atan are ports of fdlibm 5.3 (e_sqrt.c, e_atan2.c, s_atan.c),
 * which newlib's libm, used on the watch until issue #120, also is. They keep fdlibm's
 * algorithms, constants and operation order, so the watch results are unchanged. The notice
 * below covers those three functions (see also LICENSES/fdlibm.txt):
 *
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

#define SIGN_BIT 0x8000000000000000ULL
#define EXPONENT_MASK 0x7ff0000000000000ULL
#define MANTISSA_MASK 0x000fffffffffffffULL
#define IMPLICIT_BIT 0x0010000000000000ULL

static uint64_t prv_bits(double value) {
  union {
    double d;
    uint64_t u;
  } v = {.d = value};
  return v.u;
}

static double prv_double(uint64_t bits) {
  union {
    double d;
    uint64_t u;
  } v = {.u = bits};
  return v.d;
}

/* fdlibm e_sqrt.c (__ieee754_sqrt): the root is generated bit by bit in integer arithmetic,
 * then rounded to nearest with the remainder as sticky bit, so the result is the correctly
 * rounded IEEE 754 square root for every input. fdlibm holds the 64-bit quantities in two
 * 32-bit words; here they are uint64_t, with the same values at every step. The app runs only
 * in round-to-nearest (soft float), so fdlibm's rounding-mode probe is left out. */
double astro_sqrt(double x) {
  uint64_t bits = prv_bits(x);
  if ((bits & EXPONENT_MASK) == EXPONENT_MASK) {
    return x * x + x;  // sqrt(NaN) = NaN, sqrt(+inf) = +inf, sqrt(-inf) = NaN
  }
  if ((bits & ~SIGN_BIT) == 0) {
    return x;  // sqrt(+-0) = +-0
  }
  if (bits & SIGN_BIT) {
    return (x - x) / (x - x);  // sqrt(negative) = NaN
  }
  // Normalize: x = m * 2^(exponent - 52) with m in [2^52, 2^53).
  int exponent = (int)(bits >> 52);
  uint64_t m = bits & MANTISSA_MASK;
  if (exponent == 0) {  // subnormal
    exponent = 1;
    while (!(m & IMPLICIT_BIT)) {
      m <<= 1;
      exponent--;
    }
  } else {
    m |= IMPLICIT_BIT;
  }
  exponent -= 1023;
  if (exponent & 1) {  // odd exponent: double m to make it even
    m <<= 1;
  }
  exponent = (exponent - (exponent & 1)) / 2;
  // Generate sqrt(m) bit by bit: q gets 54 bits, the last one a rounding bit.
  m <<= 1;
  uint64_t q = 0, s = 0;
  for (uint64_t r = 1ULL << 53; r != 0; r >>= 1) {
    uint64_t t = s + r;
    if (t <= m) {
      s = t + r;
      m -= t;
      q += r;
    }
    m <<= 1;
  }
  // A nonzero remainder means the root is not exact, so it cannot be a tie: round to nearest.
  if (m != 0) {
    q += q & 1;
  }
  return prv_double((q >> 1) + ((uint64_t)(0x3fe + exponent) << 52));
}

/* fdlibm s_atan.c: atan(x) by argument reduction to |t| <= 7/16 around the breakpoints 0.5, 1,
 * 1.5 and infinity, atan(t) = t - t^3 (a1 + a2 t^2 + ... + a11 t^20) and atan(b) split into
 * high and low parts. Error below 1 ulp. */
static const double atanhi[] = {
  4.63647609000806093515e-01,  // atan(0.5) hi 0x3FDDAC67 0x0561BB4F
  7.85398163397448278999e-01,  // atan(1.0) hi 0x3FE921FB 0x54442D18
  9.82793723247329054082e-01,  // atan(1.5) hi 0x3FEF730B 0xD281F69B
  1.57079632679489655800e+00,  // atan(inf) hi 0x3FF921FB 0x54442D18
};

static const double atanlo[] = {
  2.26987774529616870924e-17,  // atan(0.5) lo 0x3C7A2B7F 0x222F65E2
  3.06161699786838301793e-17,  // atan(1.0) lo 0x3C81A626 0x33145C07
  1.39033110312309984516e-17,  // atan(1.5) lo 0x3C700788 0x7AF0CBBD
  6.12323399573676603587e-17,  // atan(inf) lo 0x3C91A626 0x33145C07
};

static const double aT[] = {
  3.33333333333329318027e-01,   // 0x3FD55555 0x5555550D
  -1.99999999998764832476e-01,  // 0xBFC99999 0x9998EBC4
  1.42857142725034663711e-01,   // 0x3FC24924 0x920083FF
  -1.11111104054623557880e-01,  // 0xBFBC71C6 0xFE231671
  9.09088713343650656196e-02,   // 0x3FB745CD 0xC54C206E
  -7.69187620504482999495e-02,  // 0xBFB3B0F2 0xAF749A6D
  6.66107313738753120669e-02,   // 0x3FB10D66 0xA0D03D51
  -5.83357013379057348645e-02,  // 0xBFADDE2D 0x52DEFD9A
  4.97687799461593236017e-02,   // 0x3FA97B4B 0x24760DEB
  -3.65315727442169155270e-02,  // 0xBFA2B444 0x2C6A6C2F
  1.62858201153657823623e-02,   // 0x3F90AD3A 0xE322DA11
};

static double prv_atan(double x) {
  uint64_t bits = prv_bits(x);
  uint32_t ix = (uint32_t)(bits >> 32) & 0x7fffffffu;
  bool negative = (bits & SIGN_BIT) != 0;
  int id;
  if (ix >= 0x44100000u) {  // |x| >= 2^66, inf or NaN
    if (astro_isnan(x)) {
      return x + x;
    }
    return negative ? -atanhi[3] - atanlo[3] : atanhi[3] + atanlo[3];
  }
  if (ix < 0x3fdc0000u) {  // |x| < 0.4375
    if (ix < 0x3e200000u) {  // |x| < 2^-29: atan(x) rounds to x
      return x;
    }
    id = -1;
  } else {
    x = astro_fabs(x);
    if (ix < 0x3ff30000u) {  // |x| < 1.1875
      if (ix < 0x3fe60000u) {  // 7/16 <= |x| < 11/16
        id = 0;
        x = (2.0 * x - 1.0) / (2.0 + x);
      } else {  // 11/16 <= |x| < 19/16
        id = 1;
        x = (x - 1.0) / (x + 1.0);
      }
    } else if (ix < 0x40038000u) {  // |x| < 2.4375
      id = 2;
      x = (x - 1.5) / (1.0 + 1.5 * x);
    } else {  // 2.4375 <= |x| < 2^66
      id = 3;
      x = -1.0 / x;
    }
  }
  double z = x * x;
  double w = z * z;
  // The sum over aT[i] z^(i+1), split into odd and even polynomials.
  double s1 = z * (aT[0] + w * (aT[2] + w * (aT[4] + w * (aT[6] + w * (aT[8] + w * aT[10])))));
  double s2 = w * (aT[1] + w * (aT[3] + w * (aT[5] + w * (aT[7] + w * aT[9]))));
  if (id < 0) {
    return x - x * (s1 + s2);
  }
  z = atanhi[id] - ((x * (s1 + s2) - atanlo[id]) - x);
  return negative ? -z : z;
}

/* fdlibm e_atan2.c (__ieee754_atan2): the special cases of C99 F.9.1.4 (signed zeros,
 * infinities, NaN), then atan(|y / x|) moved to the quadrant with pi split into pi and pi_lo.
 * Within 1 ulp. */
#define PI_O_4 7.8539816339744827900e-01  // 0x3FE921FB 0x54442D18
#define PI_O_2 1.5707963267948965580e+00  // 0x3FF921FB 0x54442D18
#define PI_HI 3.1415926535897931160e+00   // 0x400921FB 0x54442D18
#define PI_LO 1.2246467991473531772e-16   // 0x3CA1A626 0x33145C07

double astro_atan2(double y, double x) {
  if (astro_isnan(x) || astro_isnan(y)) {
    return x + y;
  }
  if (x == 1.0) {
    return prv_atan(y);
  }
  uint64_t xbits = prv_bits(x), ybits = prv_bits(y);
  int32_t ix = (int32_t)((xbits >> 32) & 0x7fffffffu);
  int32_t iy = (int32_t)((ybits >> 32) & 0x7fffffffu);
  bool x_negative = (xbits & SIGN_BIT) != 0, y_negative = (ybits & SIGN_BIT) != 0;
  unsigned m = (y_negative ? 1u : 0u) | (x_negative ? 2u : 0u);  // 2 sign(x) + sign(y)
  if (y == 0) {
    switch (m) {
      case 0:
      case 1: return y;  // atan(+-0, +anything) = +-0
      case 2: return PI_HI;  // atan(+0, -anything) = pi
      default: return -PI_HI;  // atan(-0, -anything) = -pi
    }
  }
  if (x == 0) {
    return y_negative ? -PI_O_2 : PI_O_2;
  }
  if (ix == 0x7ff00000) {  // x is infinite
    if (iy == 0x7ff00000) {
      switch (m) {
        case 0: return PI_O_4;  // atan(+inf, +inf)
        case 1: return -PI_O_4;  // atan(-inf, +inf)
        case 2: return 3.0 * PI_O_4;  // atan(+inf, -inf)
        default: return -3.0 * PI_O_4;  // atan(-inf, -inf)
      }
    }
    switch (m) {
      case 0: return 0.0;  // atan(+finite, +inf)
      case 1: return -0.0;  // atan(-finite, +inf)
      case 2: return PI_HI;  // atan(+finite, -inf)
      default: return -PI_HI;  // atan(-finite, -inf)
    }
  }
  if (iy == 0x7ff00000) {  // y is infinite
    return y_negative ? -PI_O_2 : PI_O_2;
  }
  int32_t k = (iy - ix) >> 20;
  double z;
  if (k > 60) {  // |y / x| > 2^60
    z = PI_O_2 + 0.5 * PI_LO;
  } else if (x_negative && k < -60) {  // |y| / x < -2^60
    z = 0.0;
  } else {
    z = prv_atan(astro_fabs(y / x));
  }
  switch (m) {
    case 0: return z;  // atan(+, +)
    case 1: return -z;  // atan(-, +)
    case 2: return PI_HI - (z - PI_LO);  // atan(+, -)
    default: return (z - PI_LO) - PI_HI;  // atan(-, -)
  }
}

// asin(x) = atan2(x, sqrt(1 - x^2)), acos(x) = atan2(sqrt(1 - x^2), x), with 1 - x^2 factored
// as (1 - x)(1 + x) to keep precision near +-1.
double astro_asin(double value) {
  return astro_atan2(value, astro_sqrt((1.0 - value) * (1.0 + value)));
}

double astro_acos(double value) {
  return astro_atan2(astro_sqrt((1.0 - value) * (1.0 + value)), value);
}

/* Floor by masking the fraction bits of the IEEE 754 representation (the method of fdlibm
 * s_floor.c, written for one 64-bit word): exact for every double. */
double astro_floor(double x) {
  uint64_t bits = prv_bits(x);
  int exponent = (int)((bits >> 52) & 0x7ff) - 1023;
  if (exponent >= 52) {
    return x;  // already an integer, or inf or NaN
  }
  bool negative = (bits & SIGN_BIT) != 0;
  if (exponent < 0) {  // |x| < 1
    if ((bits & ~SIGN_BIT) == 0) {
      return x;  // +-0
    }
    return negative ? -1.0 : 0.0;
  }
  uint64_t fraction = MANTISSA_MASK >> exponent;
  if ((bits & fraction) == 0) {
    return x;  // integral
  }
  if (negative) {
    bits += IMPLICIT_BIT >> exponent;  // one unit more in magnitude; a carry raises the exponent
  }
  return prv_double(bits & ~fraction);
}

/* C99 lround (7.12.9.7): |x| - floor(|x|) is exact, so comparing it with 0.5 rounds halfway
 * cases away from zero with no double rounding (floor(|x| + 0.5) fails for 0.5 - 2^-54). */
long astro_lround(double x) {
  if (astro_isnan(x)) {
    return 0;
  }
  double magnitude = astro_fabs(x);
  double rounded = astro_floor(magnitude);
  if (magnitude - rounded >= 0.5) {
    rounded += 1.0;
  }
  if (!(rounded < -(double)LONG_MIN)) {  // 2^31 on the watch
    return x < 0 ? LONG_MIN : LONG_MAX;
  }
  long result = (long)rounded;
  return x < 0 ? -result : result;
}

double astro_wrap(double angle) {
  double result = angle - ASTRO_TWO_PI * astro_floor(angle / ASTRO_TWO_PI);
  return result >= ASTRO_TWO_PI ? 0 : (result < 0 ? result + ASTRO_TWO_PI : result);
}

// sin/cos without newlib's arbitrary-size argument reduction
// (__ieee754_rem_pio2 and __kernel_rem_pio2, about 4.5 KB of code and tables
// that 64 KB watches load into the app's RAM).
//
// 0. Non-finite input gives NaN, as libm does; zero returns sin(+-0) = +-0 and
//    cos = 1 directly.
// 1. Cody-Waite reduction: k = nearest integer to x / (pi/2), then
//    r = (x - k * PIO2_HI) - k * PIO2_LO, with r in about [-pi/4, pi/4].
//    PIO2_HI holds the first 33 bits of pi/2, so k * PIO2_HI is exact for
//    |k| < 2^20; PIO2_LO = pi/2 - PIO2_HI rounded to double. The reduction
//    error is below 1e-20 for |k| < 2^20 (|x| < ~1.6e6 rad).
// 2. Taylor series on r: sin through r^15, cos through r^16. At |r| = pi/4
//    the truncation errors are 4.6e-17 and 2.0e-18.
// 3. The quadrant k mod 4 selects and signs sin(r) and cos(r).
// Results are within a few ulp of correctly rounded values; host tests check
// <= 1e-13 against libm for |x| <= 2pi and <= 1e-10 for |x| <= 1e5.
// Larger arguments, which the app never produces, are first wrapped into
// [0, 2pi) and so lose about |x| * 1e-16 of absolute accuracy.
#define PIO2_HI 1.57079632673412561417e+00  // 0x3FF921FB54400000
#define PIO2_LO 6.07710050650619224932e-11  // 0x3DD0B4611A626331
#define TWO_OVER_PI 6.36619772367581382433e-01
#define SINCOS_REDUCTION_LIMIT 8.0e5  // |k| < 2^19, well inside the exact range

void astro_sincos(double angle, double *sine, double *cosine) {
  if (!astro_isfinite(angle)) {
    double nan = angle - angle;
    if (sine) *sine = nan;
    if (cosine) *cosine = nan;
    return;
  }
  if (angle == 0) {
    if (sine) *sine = angle;
    if (cosine) *cosine = 1.0;
    return;
  }
  if (astro_fabs(angle) > SINCOS_REDUCTION_LIMIT) angle = astro_wrap(angle);
  double scaled = angle * TWO_OVER_PI;
  long k = (long)(scaled + (scaled < 0 ? -0.5 : 0.5));
  double r = (angle - (double)k * PIO2_HI) - (double)k * PIO2_LO;
  double z = r * r;
  double s = r + r * z * (-1.0 / 6.0 + z * (1.0 / 120.0 + z * (-1.0 / 5040.0 +
    z * (1.0 / 362880.0 + z * (-1.0 / 39916800.0 + z * (1.0 / 6227020800.0 +
    z * (-1.0 / 1307674368000.0)))))));
  double c = 1.0 + z * (-1.0 / 2.0 + z * (1.0 / 24.0 + z * (-1.0 / 720.0 +
    z * (1.0 / 40320.0 + z * (-1.0 / 3628800.0 + z * (1.0 / 479001600.0 +
    z * (-1.0 / 87178291200.0 + z * (1.0 / 20922789888000.0))))))));
  double out_sin, out_cos;
  switch ((unsigned long)k & 3u) {
    case 0: out_sin = s; out_cos = c; break;
    case 1: out_sin = c; out_cos = -s; break;
    case 2: out_sin = -s; out_cos = -c; break;
    default: out_sin = -c; out_cos = s; break;
  }
  if (sine) *sine = out_sin;
  if (cosine) *cosine = out_cos;
}

double astro_sin(double angle) {
  double result;
  astro_sincos(angle, &result, NULL);
  return result;
}

double astro_cos(double angle) {
  double result;
  astro_sincos(angle, NULL, &result);
  return result;
}

double astro_tan(double angle) {
  double s, c;
  astro_sincos(angle, &s, &c);
  return s / c;
}

/* exp, log and log10 without newlib's (about 2.6 KB of .text), accurate to about 1e-15
 * relative, far inside the display budget. Range reduction to the mantissa and power series
 * (Abramowitz and Stegun 4.1.27 for log, 4.2.1 for exp). */
double astro_log(double x) {
  if (!(x > 0)) {
    return x == 0 ? -ASTRO_INFINITY : ASTRO_NAN;  // NaN and negative inputs give NaN
  }
  if (x == ASTRO_INFINITY) {
    return x;
  }
  int exponent = 0;
  if (x < 2.2250738585072014e-308) {  // subnormal: scale by 2^54
    x *= 18014398509481984.0;
    exponent = -54;
  }
  uint64_t bits = prv_bits(x);
  exponent += (int)(bits >> 52) - 1023;
  double m = prv_double((bits & MANTISSA_MASK) | 0x3ff0000000000000ULL);
  if (m > 1.4142135623730951) {
    m *= 0.5;
    exponent++;
  }
  // ln(m) = 2 atanh(s), s = (m - 1) / (m + 1), |s| < 0.172.
  double s = (m - 1.0) / (m + 1.0);
  double s2 = s * s;
  double series = 0;
  for (int k = 19; k >= 1; k -= 2) {
    series = series * s2 + 1.0 / k;
  }
  return exponent * 0.6931471805599453 + 2.0 * s * series;
}

double astro_exp(double x) {
  if (!(x <= 709.7)) {
    return x + ASTRO_INFINITY;  // NaN stays NaN; anything else overflows to +inf
  }
  if (x < -708.39) {
    return 0;  // the result would be subnormal
  }
  // x = k ln 2 + r with k truncated toward zero, so |r| < ln 2 and
  // -1021 <= k <= 1023: 2^k is always a normal double.
  int k = (int)(x * 1.4426950408889634);
  double r = (x - k * 0.693147180369123816490) - k * 1.90821492927058770002e-10;
  double e = 0;
  for (int n = 17; n >= 1; n--) {
    e = (e * r + 1.0) / n;
  }
  return (1.0 + r * e) * prv_double((uint64_t)(k + 1023) << 52);
}

double astro_log10(double x) {
  return astro_log(x) * 0.43429448190325176;
}
