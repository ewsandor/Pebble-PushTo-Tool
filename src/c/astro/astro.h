#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "astro_math.h"

// Shared constants. Angles in radians.
#define ASTRO_J2000 2451545.0  // JD of the J2000.0 epoch (2000-01-01 12:00 TT)
#define ASTRO_J2000_OBLIQUITY (23.4392911111 * ASTRO_DEG)  // Mean obliquity at J2000 (IAU 1976)
#define ASTRO_AU_KM 149597870.7  // IAU 2012 astronomical unit
#define ASTRO_EARTH_RADIUS_KM 6378.14  // Equatorial radius, IAU 1976 (Meeus chapter 11)

// True when this build includes the satellite propagator (sgp4.h). The wscript
// ASTRO_SATELLITES platform list decides; app code asks here, not with the macro.
static inline bool astro_satellites_supported(void) {
#if defined(ASTRO_SATELLITES)
  return true;
#else
  return false;
#endif
}

typedef struct {
  double ra;
  double dec;
  double distance_au;  // Zero for effectively infinite distance.
} AstroEquatorial;

typedef struct {
  double latitude_deg;
  double longitude_deg;
  double elevation_m;
} AstroObserver;

typedef struct {
  double azimuth_deg;
  double elevation_deg;
  bool azimuth_defined;
} AstroHorizontal;

// Julian centuries of 36525 days from J2000.0 (Meeus equation 22.1).
static inline double astro_julian_centuries(double jd) {
  return (jd - ASTRO_J2000) / 36525.0;
}

double astro_julian_day(int64_t unix_seconds);
double astro_julian_tt(double jd_utc);
double astro_gmst(double jd_utc);
double astro_local_sidereal(double jd_utc, double longitude_deg);
double astro_mean_obliquity(double jd_tt);
#if defined(ASTRO_LOW_MEMORY)
static inline void astro_nutation(double jd_tt, double *longitude, double *obliquity,
                                  double *mean_obliquity) {
  *longitude = 0;
  *obliquity = 0;
  *mean_obliquity = astro_mean_obliquity(jd_tt);
}
#else
void astro_nutation(double jd_tt, double *longitude, double *obliquity,
                    double *mean_obliquity);
#endif
void astro_precess(double from_jd_tt, double to_jd_tt, AstroEquatorial *position);
void astro_precess_j2000(double jd_tt, AstroEquatorial *position);
#if defined(ASTRO_LOW_MEMORY)
static inline void astro_apply_apparent_corrections(double jd_tt,
                                                     AstroEquatorial *position) {
  (void)jd_tt;
  (void)position;
}
static inline void astro_apply_ecliptic_aberration(double jd_tt, double *longitude,
                                                    double *latitude, double distance_au,
                                                    bool sun) {
  (void)jd_tt;
  (void)longitude;
  (void)latitude;
  (void)distance_au;
  (void)sun;
}
#else
void astro_apply_apparent_corrections(double jd_tt, AstroEquatorial *position);
void astro_apply_ecliptic_aberration(double jd_tt, double *longitude, double *latitude,
                                     double distance_au, bool sun);
#endif
bool astro_fixed_apparent(double jd_tt, double ra_deg, double dec_deg,
                          double pm_ra_mas, double pm_dec_mas,
                          AstroEquatorial *position);
bool astro_horizontal(double jd_utc, const AstroObserver *observer,
                      const AstroEquatorial *position, bool refraction,
                      double temperature_c, AstroHorizontal *horizontal);
// Refraction in degrees at 10 C and 1010 hPa for the true (airless) elevation h_deg:
// Saemundsson's formula, Meeus equation 16.4.
double astro_refraction_deg(double h_deg);
