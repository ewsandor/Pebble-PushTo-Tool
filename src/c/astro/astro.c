#include "astro.h"

#include <stddef.h>

// TAI-UTC = 37 s (last leap second at the end of 2016-12-31; none announced
// since, checked 2026-11-18); TT = TAI + 32.184 s.
// CGPM Resolution 5 (2026) makes UTC continuous from 2027-05-20, when this
// value is final. Before then, update it if IERS Bulletin C announces a leap.
// https://www.bipm.org/en/cgpm-2026/resolution-5
// https://hpiers.obspm.fr/iers/bul/bulc/bulletinc.dat
#define TT_MINUS_UTC_SECONDS 69.184

static void from_vector(double x, double y, double z, AstroEquatorial *position) {
  position->ra = astro_wrap(astro_atan2(y, x));
  position->dec = astro_atan2(z, astro_sqrt(x * x + y * y));
}

/* Moves the direction (ra, dec), given as sin and cos of each, by small offsets dra_cos_dec
 * east and ddec north in the tangent plane (first order in the offsets), and stores the new
 * direction in position. Used for aberration (Meeus equation 23.3) and proper motion. */
static void prv_offset(double sa, double ca, double sd, double cd, double dra_cos_dec,
                       double ddec, AstroEquatorial *position) {
  from_vector(cd * ca - dra_cos_dec * sa - ddec * sd * ca,
              cd * sa + dra_cos_dec * ca - ddec * sd * sa,
              sd + ddec * cd, position);
}

double astro_julian_day(int64_t unix_seconds) {
  return 2440587.5 + (double)unix_seconds / 86400.0;
}

double astro_julian_tt(double jd_utc) {
  return jd_utc + TT_MINUS_UTC_SECONDS / 86400.0;
}

double astro_gmst(double jd_utc) {
  // Meeus, Astronomical Algorithms, equation 12.4.
  double t = astro_julian_centuries(jd_utc);
  return astro_wrap((280.46061837 + 360.98564736629 * (jd_utc - ASTRO_J2000) +
                     t * t * (0.000387933 - t / 38710000.0)) * ASTRO_DEG);
}

double astro_mean_obliquity(double jd_tt) {
  double t = astro_julian_centuries(jd_tt);
  return (23.0 + 26.0 / 60.0 + 21.448 / 3600.0) * ASTRO_DEG -
         (46.8150 * t + 0.00059 * t * t -
          0.001813 * t * t * t) * ASTRO_ARCSEC;
}

#if !defined(ASTRO_LOW_MEMORY)
void astro_nutation(double jd_tt, double *longitude, double *obliquity,
                    double *mean_obliquity) {
  // Meeus chapter 22, four-term approximation.
  double t = astro_julian_centuries(jd_tt);
  double omega = (125.04452 - 1934.136261 * t + 0.0020708 * t * t +
                  t * t * t / 450000.0) * ASTRO_DEG;
  double sun = (280.4665 + 36000.7698 * t) * ASTRO_DEG;
  double moon = (218.3165 + 481267.8813 * t) * ASTRO_DEG;
  *longitude = (-17.20 * astro_sin(omega) - 1.32 * astro_sin(2 * sun) -
                0.23 * astro_sin(2 * moon) + 0.21 * astro_sin(2 * omega)) * ASTRO_ARCSEC;
  *obliquity = (9.20 * astro_cos(omega) + 0.57 * astro_cos(2 * sun) +
                0.10 * astro_cos(2 * moon) - 0.09 * astro_cos(2 * omega)) * ASTRO_ARCSEC;
  *mean_obliquity = astro_mean_obliquity(jd_tt);
}
#endif

double astro_local_sidereal(double jd_utc, double longitude_deg) {
  double dpsi, deps, epsilon;
  astro_nutation(astro_julian_tt(jd_utc), &dpsi, &deps, &epsilon);
  return astro_wrap(astro_gmst(jd_utc) + dpsi * astro_cos(epsilon + deps) +
              longitude_deg * ASTRO_DEG);
}

void astro_precess(double from_jd_tt, double to_jd_tt, AstroEquatorial *position) {
  // Meeus chapter 21, equations 21.2-21.4.
  double base = astro_julian_centuries(from_jd_tt);
  double t = (to_jd_tt - from_jd_tt) / 36525.0;
  double zeta = ((2306.2181 + 1.39656 * base - 0.000139 * base * base) * t +
                 (0.30188 - 0.000344 * base) * t * t + 0.017998 * t * t * t) * ASTRO_ARCSEC;
  double z = ((2306.2181 + 1.39656 * base - 0.000139 * base * base) * t +
              (1.09468 + 0.000066 * base) * t * t + 0.018203 * t * t * t) * ASTRO_ARCSEC;
  double theta = ((2004.3109 - 0.85330 * base - 0.000217 * base * base) * t -
                  (0.42665 + 0.000217 * base) * t * t - 0.041833 * t * t * t) * ASTRO_ARCSEC;
  double a = astro_cos(position->dec) * astro_sin(position->ra + zeta);
  double b = astro_cos(theta) * astro_cos(position->dec) * astro_cos(position->ra + zeta) -
             astro_sin(theta) * astro_sin(position->dec);
  double c = astro_sin(theta) * astro_cos(position->dec) * astro_cos(position->ra + zeta) +
             astro_cos(theta) * astro_sin(position->dec);
  position->ra = astro_wrap(astro_atan2(a, b) + z);
  position->dec = astro_asin(astro_clamp_unit(c));
}

void astro_precess_j2000(double jd_tt, AstroEquatorial *position) {
  astro_precess(ASTRO_J2000, jd_tt, position);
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

/* The Sun's true geometric longitude (Meeus equations 25.2 to 25.4) and the eccentricity and
 * perihelion longitude of the Earth's orbit (Meeus chapter 23), as the aberration formulas use
 * them. */
static void prv_sun_elements(double jd_tt, double *sun_longitude, double *e, double *peri) {
  double t = astro_julian_centuries(jd_tt);
  double m = (357.52911 + 35999.05029 * t - 0.0001537 * t * t) * ASTRO_DEG;
  *sun_longitude = (280.46646 + 36000.76983 * t + 0.0003032 * t * t +
                    (1.914602 - 0.004817 * t - 0.000014 * t * t) * astro_sin(m) +
                    (0.019993 - 0.000101 * t) * astro_sin(2 * m) +
                    0.000289 * astro_sin(3 * m)) * ASTRO_DEG;
  *e = 0.016708634 - 0.000042037 * t - 0.0000001267 * t * t;
  *peri = (102.93735 + 1.71946 * t + 0.00046 * t * t) * ASTRO_DEG;
}

static void apply_annual_aberration(double jd_tt, AstroEquatorial *position) {
  // Meeus chapter 23, equation 23.3, applied in the tangent plane.
  double sun, e, peri;
  prv_sun_elements(jd_tt, &sun, &e, &peri);
  double dpsi, deps, epsilon;
  astro_nutation(jd_tt, &dpsi, &deps, &epsilon);
  double sa, ca, sd, cd;
  astro_sincos(position->ra, &sa, &ca);
  astro_sincos(position->dec, &sd, &cd);
  double q1 = ca * astro_cos(epsilon);
  double q2 = astro_sin(epsilon) * cd - astro_cos(epsilon) * sa * sd;
  double q3 = ca * sd;
  double dra_cos_dec = 20.49552 * ASTRO_ARCSEC *
    (e * (q1 * astro_cos(peri) + sa * astro_sin(peri)) - q1 * astro_cos(sun) - sa * astro_sin(sun));
  double ddec = 20.49552 * ASTRO_ARCSEC *
    (e * (astro_cos(peri) * q2 + astro_sin(peri) * q3) - astro_cos(sun) * q2 - astro_sin(sun) * q3);
  prv_offset(sa, ca, sd, cd, dra_cos_dec, ddec, position);
}

void astro_apply_apparent_corrections(double jd_tt, AstroEquatorial *position) {
  apply_annual_aberration(jd_tt, position);
  apply_nutation(jd_tt, position);
}

void astro_apply_ecliptic_aberration(double jd_tt, double *longitude, double *latitude,
                                     double distance_au, bool sun) {
  if (sun) {
    *longitude -= 20.4898 * ASTRO_ARCSEC / distance_au;
    return;
  }
  // Meeus chapter 23, equation 23.2.
  double sun_longitude, e, peri;
  prv_sun_elements(jd_tt, &sun_longitude, &e, &peri);
  double lambda = *longitude, beta = *latitude;
  *longitude += 20.49552 * ASTRO_ARCSEC *
    (e * astro_cos(peri - lambda) - astro_cos(sun_longitude - lambda)) / astro_cos(beta);
  *latitude -= 20.49552 * ASTRO_ARCSEC * astro_sin(beta) *
    (astro_sin(sun_longitude - lambda) - e * astro_sin(peri - lambda));
}
#endif

bool astro_fixed_apparent(double jd_tt, double ra_deg, double dec_deg,
                          double pm_ra_mas, double pm_dec_mas,
                          AstroEquatorial *position) {
  if (!position || !astro_isfinite(jd_tt) || !astro_isfinite(ra_deg) ||
      !astro_isfinite(dec_deg) || !astro_isfinite(pm_ra_mas) || !astro_isfinite(pm_dec_mas) ||
      ra_deg < 0 || ra_deg >= 360 || dec_deg < -90 || dec_deg > 90) {
    return false;
  }
  double ra = ra_deg * ASTRO_DEG, dec = dec_deg * ASTRO_DEG;
  double years = (jd_tt - ASTRO_J2000) / 365.25;
  double da = pm_ra_mas * years * ASTRO_ARCSEC / 1000.0;
  double dd = pm_dec_mas * years * ASTRO_ARCSEC / 1000.0;
  double sa, ca, sd, cd;
  astro_sincos(ra, &sa, &ca);
  astro_sincos(dec, &sd, &cd);
  prv_offset(sa, ca, sd, cd, da, dd, position);
  position->distance_au = 0;
  astro_precess_j2000(jd_tt, position);
  astro_apply_apparent_corrections(jd_tt, position);
  return true;
}

bool astro_horizontal(double jd_utc, const AstroObserver *observer,
                      const AstroEquatorial *position, bool refraction,
                      double temperature_c, AstroHorizontal *horizontal) {
  if (!observer || !position || !horizontal || !astro_isfinite(jd_utc) ||
      !astro_isfinite(observer->latitude_deg) || !astro_isfinite(observer->longitude_deg) ||
      !astro_isfinite(observer->elevation_m) || !astro_isfinite(position->ra) ||
      !astro_isfinite(position->dec) || !astro_isfinite(position->distance_au) ||
      !astro_isfinite(temperature_c) || observer->latitude_deg < -90 ||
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
    double u = astro_atan2(0.99664719 * astro_sin(phi), astro_cos(phi));
    double height_ratio = observer->elevation_m / (ASTRO_EARTH_RADIUS_KM * 1000.0);
    double rho_sin = 0.99664719 * astro_sin(u) + height_ratio * astro_sin(phi);
    double rho_cos = astro_cos(u) + height_ratio * astro_cos(phi);
    double sin_parallax = (ASTRO_EARTH_RADIUS_KM / ASTRO_AU_KM) / position->distance_au;
    if (sin_parallax >= 1.0) {
      return false;
    }
    // The topocentric cos(dec) is the length of (parallax_y, parallax_x), which stays
    // correct when delta_ra exceeds 90 degrees (a satellite close to the observer). Meeus
    // equation 40.3, cos(delta_ra) in the numerator, gives the wrong dec quadrant there.
    double parallax_y = -rho_cos * sin_parallax * astro_sin(hour_angle);
    double parallax_x = astro_cos(dec) - rho_cos * sin_parallax * astro_cos(hour_angle);
    double delta_ra = astro_atan2(parallax_y, parallax_x);
    dec = astro_atan2(astro_sin(dec) - rho_sin * sin_parallax,
                      astro_sqrt(parallax_y * parallax_y + parallax_x * parallax_x));
    hour_angle -= delta_ra;
  }
  double altitude = astro_asin(astro_clamp_unit(
      astro_sin(phi) * astro_sin(dec) + astro_cos(phi) * astro_cos(dec) * astro_cos(hour_angle)));
  double azimuth = astro_wrap(astro_atan2(-astro_sin(hour_angle) * astro_cos(dec),
                                          astro_sin(dec) * astro_cos(phi) -
                                          astro_cos(dec) * astro_sin(phi) * astro_cos(hour_angle)));
  horizontal->azimuth_defined = astro_fabs(altitude / ASTRO_DEG) <= 89.99;
  horizontal->azimuth_deg = azimuth / ASTRO_DEG;
  horizontal->elevation_deg = altitude / ASTRO_DEG;
  if (refraction && horizontal->elevation_deg > -1.0) {
    // Saemundsson/Meeus chapter 16, pressure from the standard atmosphere.
    double pressure =
        1013.25 * astro_exp(5.25588 * astro_log(1.0 - 2.25577e-5 * observer->elevation_m));
    horizontal->elevation_deg += astro_refraction_deg(horizontal->elevation_deg) *
                                 (pressure / 1010.0) * (283.0 / (273.0 + temperature_c));
  }
  return true;
}

// Saemundsson's formula, Meeus equation 16.4: R = 1.02' / tan(h + 10.3 / (h + 5.11)), h in
// degrees, at 10 C and 1010 hPa.
double astro_refraction_deg(double h_deg) {
  return 1.02 / astro_tan((h_deg + 10.3 / (h_deg + 5.11)) * ASTRO_DEG) / 60.0;
}
