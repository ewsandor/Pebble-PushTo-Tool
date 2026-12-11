#include "astro.h"

#include <math.h>
#include <stddef.h>

#define TWO_PI (2.0 * ASTRO_PI)
#define ARCSEC (ASTRO_DEG / 3600.0)
#define AU_KM 149597870.7

// TAI-UTC = 37 s (last leap second at the end of 2016-12-31; none announced
// since, checked 2026-11-18); TT = TAI + 32.184 s.
// CGPM Resolution 5 (2026) makes UTC continuous from 2027-05-20, when this
// value is final. Before then, update it if IERS Bulletin C announces a leap.
// https://www.bipm.org/en/cgpm-2026/resolution-5
// https://hpiers.obspm.fr/iers/bul/bulc/bulletinc.dat
#define TT_MINUS_UTC_SECONDS 69.184

double astro_wrap(double angle) {
  double result = angle - TWO_PI * floor(angle / TWO_PI);
  return result >= TWO_PI ? 0 : (result < 0 ? result + TWO_PI : result);
}

double astro_asin(double value) {
  return atan2(value, sqrt((1.0 - value) * (1.0 + value)));
}

double astro_acos(double value) {
  return atan2(sqrt((1.0 - value) * (1.0 + value)), value);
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
  if (!isfinite(angle)) {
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
  if (fabs(angle) > SINCOS_REDUCTION_LIMIT) angle = astro_wrap(angle);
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

#define wrap astro_wrap

static double clamp_unit(double value) {
  return fmax(-1.0, fmin(1.0, value));
}

static void from_vector(double x, double y, double z, AstroEquatorial *position) {
  position->ra = wrap(atan2(y, x));
  position->dec = atan2(z, sqrt(x * x + y * y));
}

double astro_julian_day(int64_t unix_seconds) {
  return 2440587.5 + (double)unix_seconds / 86400.0;
}

double astro_julian_tt(double jd_utc) {
  return jd_utc + TT_MINUS_UTC_SECONDS / 86400.0;
}

double astro_gmst(double jd_utc) {
  // Meeus, Astronomical Algorithms, equation 12.4.
  double t = (jd_utc - 2451545.0) / 36525.0;
  return wrap((280.46061837 + 360.98564736629 * (jd_utc - 2451545.0) +
               t * t * (0.000387933 - t / 38710000.0)) * ASTRO_DEG);
}

double astro_mean_obliquity(double jd_tt) {
  double t = (jd_tt - 2451545.0) / 36525.0;
  return (23.0 + 26.0 / 60.0 + 21.448 / 3600.0) * ASTRO_DEG -
         (46.8150 * t + 0.00059 * t * t -
          0.001813 * t * t * t) * ARCSEC;
}

#if !defined(ASTRO_LOW_MEMORY)
void astro_nutation(double jd_tt, double *longitude, double *obliquity,
                    double *mean_obliquity) {
  // Meeus chapter 22, four-term approximation.
  double t = (jd_tt - 2451545.0) / 36525.0;
  double omega = (125.04452 - 1934.136261 * t + 0.0020708 * t * t +
                  t * t * t / 450000.0) * ASTRO_DEG;
  double sun = (280.4665 + 36000.7698 * t) * ASTRO_DEG;
  double moon = (218.3165 + 481267.8813 * t) * ASTRO_DEG;
  *longitude = (-17.20 * astro_sin(omega) - 1.32 * astro_sin(2 * sun) -
                0.23 * astro_sin(2 * moon) + 0.21 * astro_sin(2 * omega)) * ARCSEC;
  *obliquity = (9.20 * astro_cos(omega) + 0.57 * astro_cos(2 * sun) +
                0.10 * astro_cos(2 * moon) - 0.09 * astro_cos(2 * omega)) * ARCSEC;
  *mean_obliquity = astro_mean_obliquity(jd_tt);
}
#endif

double astro_local_sidereal(double jd_utc, double longitude_deg) {
  double dpsi, deps, epsilon;
  astro_nutation(astro_julian_tt(jd_utc), &dpsi, &deps, &epsilon);
  return wrap(astro_gmst(jd_utc) + dpsi * astro_cos(epsilon + deps) +
              longitude_deg * ASTRO_DEG);
}

void astro_precess(double from_jd_tt, double to_jd_tt, AstroEquatorial *position) {
  // Meeus chapter 21, equations 21.2-21.4.
  double base = (from_jd_tt - 2451545.0) / 36525.0;
  double t = (to_jd_tt - from_jd_tt) / 36525.0;
  double zeta = ((2306.2181 + 1.39656 * base - 0.000139 * base * base) * t +
                 (0.30188 - 0.000344 * base) * t * t + 0.017998 * t * t * t) * ARCSEC;
  double z = ((2306.2181 + 1.39656 * base - 0.000139 * base * base) * t +
              (1.09468 + 0.000066 * base) * t * t + 0.018203 * t * t * t) * ARCSEC;
  double theta = ((2004.3109 - 0.85330 * base - 0.000217 * base * base) * t -
                  (0.42665 + 0.000217 * base) * t * t - 0.041833 * t * t * t) * ARCSEC;
  double a = astro_cos(position->dec) * astro_sin(position->ra + zeta);
  double b = astro_cos(theta) * astro_cos(position->dec) * astro_cos(position->ra + zeta) -
             astro_sin(theta) * astro_sin(position->dec);
  double c = astro_sin(theta) * astro_cos(position->dec) * astro_cos(position->ra + zeta) +
             astro_cos(theta) * astro_sin(position->dec);
  position->ra = wrap(atan2(a, b) + z);
  position->dec = astro_asin(clamp_unit(c));
}

void astro_precess_j2000(double jd_tt, AstroEquatorial *position) {
  astro_precess(2451545.0, jd_tt, position);
}

#if !defined(ASTRO_LOW_MEMORY)
static void apply_nutation(double jd_tt, AstroEquatorial *position) {
  double dpsi, deps, epsilon;
  astro_nutation(jd_tt, &dpsi, &deps, &epsilon);
  double x = astro_cos(position->dec) * astro_cos(position->ra);
  double y = astro_cos(position->dec) * astro_sin(position->ra);
  double z = astro_sin(position->dec);
  double ecliptic_y = astro_cos(epsilon) * y + astro_sin(epsilon) * z;
  double ecliptic_z = -astro_sin(epsilon) * y + astro_cos(epsilon) * z;
  double rotated_x = astro_cos(dpsi) * x - astro_sin(dpsi) * ecliptic_y;
  double rotated_y = astro_sin(dpsi) * x + astro_cos(dpsi) * ecliptic_y;
  double true_epsilon = epsilon + deps;
  from_vector(rotated_x, astro_cos(true_epsilon) * rotated_y - astro_sin(true_epsilon) * ecliptic_z,
              astro_sin(true_epsilon) * rotated_y + astro_cos(true_epsilon) * ecliptic_z, position);
}

static void apply_annual_aberration(double jd_tt, AstroEquatorial *position) {
  // Meeus chapter 23, equation 23.3, applied in the tangent plane.
  double t = (jd_tt - 2451545.0) / 36525.0;
  double mean_longitude = (280.46646 + 36000.76983 * t + 0.0003032 * t * t) * ASTRO_DEG;
  double mean_anomaly = (357.52911 + 35999.05029 * t - 0.0001537 * t * t) * ASTRO_DEG;
  double sun = mean_longitude +
    ((1.914602 - 0.004817 * t - 0.000014 * t * t) * astro_sin(mean_anomaly) +
     (0.019993 - 0.000101 * t) * astro_sin(2 * mean_anomaly) +
     0.000289 * astro_sin(3 * mean_anomaly)) * ASTRO_DEG;
  double e = 0.016708634 - 0.000042037 * t - 0.0000001267 * t * t;
  double peri = (102.93735 + 1.71946 * t + 0.00046 * t * t) * ASTRO_DEG;
  double dpsi, deps, epsilon;
  astro_nutation(jd_tt, &dpsi, &deps, &epsilon);
  double sa, ca, sd, cd;
  astro_sincos(position->ra, &sa, &ca);
  astro_sincos(position->dec, &sd, &cd);
  double q1 = ca * astro_cos(epsilon);
  double q2 = astro_sin(epsilon) * cd - astro_cos(epsilon) * sa * sd;
  double q3 = ca * sd;
  double dra_cos_dec = 20.49552 * ARCSEC *
    (e * (q1 * astro_cos(peri) + sa * astro_sin(peri)) - q1 * astro_cos(sun) - sa * astro_sin(sun));
  double ddec = 20.49552 * ARCSEC *
    (e * (astro_cos(peri) * q2 + astro_sin(peri) * q3) - astro_cos(sun) * q2 - astro_sin(sun) * q3);
  from_vector(cd * ca - dra_cos_dec * sa - ddec * sd * ca,
              cd * sa + dra_cos_dec * ca - ddec * sd * sa,
              sd + ddec * cd, position);
}

void astro_apply_apparent_corrections(double jd_tt, AstroEquatorial *position) {
  apply_annual_aberration(jd_tt, position);
  apply_nutation(jd_tt, position);
}

void astro_apply_ecliptic_aberration(double jd_tt, double *longitude, double *latitude,
                                     double distance_au, bool sun) {
  if (sun) {
    *longitude -= 20.4898 * ARCSEC / distance_au;
    return;
  }
  // Meeus chapter 23, equation 23.2.
  double t = (jd_tt - 2451545.0) / 36525.0;
  double m = (357.52911 + 35999.05029 * t - 0.0001537 * t * t) * ASTRO_DEG;
  double sun_longitude = (280.46646 + 36000.76983 * t + 0.0003032 * t * t +
                          (1.914602 - 0.004817 * t - 0.000014 * t * t) * astro_sin(m) +
                          (0.019993 - 0.000101 * t) * astro_sin(2 * m) +
                          0.000289 * astro_sin(3 * m)) * ASTRO_DEG;
  double e = 0.016708634 - 0.000042037 * t - 0.0000001267 * t * t;
  double peri = (102.93735 + 1.71946 * t + 0.00046 * t * t) * ASTRO_DEG;
  double lambda = *longitude, beta = *latitude;
  *longitude += 20.49552 * ARCSEC *
    (e * astro_cos(peri - lambda) - astro_cos(sun_longitude - lambda)) / astro_cos(beta);
  *latitude -= 20.49552 * ARCSEC * astro_sin(beta) *
    (astro_sin(sun_longitude - lambda) - e * astro_sin(peri - lambda));
}
#endif

bool astro_fixed_apparent(double jd_tt, double ra_deg, double dec_deg,
                          double pm_ra_mas, double pm_dec_mas,
                          AstroEquatorial *position) {
  if (!position || !isfinite(jd_tt) || !isfinite(ra_deg) ||
      !isfinite(dec_deg) || !isfinite(pm_ra_mas) || !isfinite(pm_dec_mas) ||
      ra_deg < 0 || ra_deg >= 360 || dec_deg < -90 || dec_deg > 90) {
    return false;
  }
  double ra = ra_deg * ASTRO_DEG, dec = dec_deg * ASTRO_DEG;
  double years = (jd_tt - 2451545.0) / 365.25;
  double da = pm_ra_mas * years * ARCSEC / 1000.0;
  double dd = pm_dec_mas * years * ARCSEC / 1000.0;
  double sa, ca, sd, cd;
  astro_sincos(ra, &sa, &ca);
  astro_sincos(dec, &sd, &cd);
  from_vector(cd * ca - da * sa - dd * sd * ca,
              cd * sa + da * ca - dd * sd * sa,
              sd + dd * cd, position);
  position->distance_au = 0;
  astro_precess_j2000(jd_tt, position);
  astro_apply_apparent_corrections(jd_tt, position);
  return true;
}

bool astro_horizontal(double jd_utc, const AstroObserver *observer,
                      const AstroEquatorial *position, bool refraction,
                      double temperature_c, AstroHorizontal *horizontal) {
  if (!observer || !position || !horizontal || !isfinite(jd_utc) ||
      !isfinite(observer->latitude_deg) || !isfinite(observer->longitude_deg) ||
      !isfinite(observer->elevation_m) || !isfinite(position->ra) ||
      !isfinite(position->dec) || !isfinite(position->distance_au) ||
      !isfinite(temperature_c) || observer->latitude_deg < -90 ||
      observer->latitude_deg > 90 || observer->longitude_deg < -180 ||
      observer->longitude_deg > 180 || observer->elevation_m < -500 ||
      observer->elevation_m > 12000 || position->dec < -ASTRO_PI / 2 ||
      position->dec > ASTRO_PI / 2 || position->distance_au < 0 ||
      temperature_c <= -273.0) {
    return false;
  }
  double phi = observer->latitude_deg * ASTRO_DEG;
  double hour_angle = astro_local_sidereal(jd_utc, observer->longitude_deg) - position->ra;
  double dec = position->dec;
  if (position->distance_au > 0) {
    // Meeus chapters 11 and 40, ellipsoidal topocentric correction.
    double u = atan2(0.99664719 * astro_sin(phi), astro_cos(phi));
    double height_ratio = observer->elevation_m / 6378140.0;
    double rho_sin = 0.99664719 * astro_sin(u) + height_ratio * astro_sin(phi);
    double rho_cos = astro_cos(u) + height_ratio * astro_cos(phi);
    double sin_parallax = (6378.14 / AU_KM) / position->distance_au;
    if (sin_parallax >= 1.0) {
      return false;
    }
    // The topocentric cos(dec) is the length of (parallax_y, parallax_x), which stays
    // correct when delta_ra exceeds 90 degrees (a satellite close to the observer). Meeus
    // equation 40.3, cos(delta_ra) in the numerator, gives the wrong dec quadrant there.
    double parallax_y = -rho_cos * sin_parallax * astro_sin(hour_angle);
    double parallax_x = astro_cos(dec) - rho_cos * sin_parallax * astro_cos(hour_angle);
    double delta_ra = atan2(parallax_y, parallax_x);
    dec = atan2(astro_sin(dec) - rho_sin * sin_parallax,
                sqrt(parallax_y * parallax_y + parallax_x * parallax_x));
    hour_angle -= delta_ra;
  }
  double altitude = astro_asin(clamp_unit(astro_sin(phi) * astro_sin(dec) +
                                         astro_cos(phi) * astro_cos(dec) * astro_cos(hour_angle)));
  double azimuth = wrap(atan2(-astro_sin(hour_angle) * astro_cos(dec),
                              astro_sin(dec) * astro_cos(phi) -
                              astro_cos(dec) * astro_sin(phi) * astro_cos(hour_angle)));
  horizontal->azimuth_defined = fabs(altitude / ASTRO_DEG) <= 89.99;
  horizontal->azimuth_deg = azimuth / ASTRO_DEG;
  horizontal->elevation_deg = altitude / ASTRO_DEG;
  if (refraction && horizontal->elevation_deg > -1.0) {
    // Saemundsson/Meeus chapter 16, pressure from the standard atmosphere.
    double h = horizontal->elevation_deg;
    double pressure =
        1013.25 * astro_exp(5.25588 * astro_log(1.0 - 2.25577e-5 * observer->elevation_m));
    double correction = 1.02 / astro_tan((h + 10.3 / (h + 5.11)) * ASTRO_DEG);
    horizontal->elevation_deg += correction / 60.0 * (pressure / 1010.0) *
                                 (283.0 / (273.0 + temperature_c));
  }
  return true;
}

#if defined(ASTRO_LOW_MEMORY)
// The 64 KB platforms do not link newlib's exp/log/log10 (about 2.6 KB of
// .text). These self-contained replacements are accurate to about 1e-15
// relative, far inside the display budget.
static double bits_to_double(uint64_t bits) {
  union {
    double d;
    uint64_t u;
  } v = {.u = bits};
  return v.d;
}

static uint64_t double_to_bits(double value) {
  union {
    double d;
    uint64_t u;
  } v = {.d = value};
  return v.u;
}

double astro_log(double x) {
  if (!(x > 0)) {
    return x == 0 ? -INFINITY : NAN;  // NaN and negative inputs give NaN
  }
  if (x == INFINITY) {
    return x;
  }
  int exponent = 0;
  if (x < 2.2250738585072014e-308) {  // subnormal: scale by 2^54
    x *= 18014398509481984.0;
    exponent = -54;
  }
  uint64_t bits = double_to_bits(x);
  exponent += (int)(bits >> 52) - 1023;
  double m = bits_to_double((bits & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL);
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
    return x + INFINITY;  // NaN stays NaN; anything else overflows to +inf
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
  return (1.0 + r * e) * bits_to_double((uint64_t)(k + 1023) << 52);
}

double astro_log10(double x) {
  return astro_log(x) * 0.43429448190325176;
}
#else
double astro_exp(double x) { return exp(x); }
double astro_log(double x) { return log(x); }
double astro_log10(double x) { return log10(x); }
#endif
