#pragma once

#include <stdbool.h>

#include "astro.h"

// SGP4 / SDP4 orbit propagator.
//
// Vallado, Crawford, Hujsak, Kelso, "Revisiting Spacetrack Report #3",
// AIAA 2006-6753 (the reference implementation, WGS-72 constants, improved
// mode). Orbits with a period under 225 minutes use the near-Earth model; longer
// periods (SDP4, deep space) add the lunar-solar perturbations and, near 12 h
// and 24 h, the geopotential resonance terms.
//
// The elements are plain numbers. The watch never parses TLE or OMM text; the
// phone converts CelesTrak OMM JSON and sends numeric fields (a later change).
// Compiled only when ASTRO_SATELLITES is defined (see astro_satellites_supported).

// Mean elements at the epoch, as in an OMM / TLE (Kozai mean motion, TEME of date).
typedef struct {
  double epoch_jd_utc;   // Julian date (UTC) of the elements; the caller subtracts it
  double bstar;          // drag term, 1 / earth radii
  double inclination;    // rad
  double raan;           // right ascension of the ascending node, rad
  double eccentricity;   // 0 <= e < 1
  double arg_perigee;    // rad
  double mean_anomaly;   // rad
  double mean_motion;    // rad / min (Kozai mean motion, as published)
} AstroSatElements;

// Deep-space constants (Vallado's dscom, dsinit): lunar-solar periodics, secular rates and
// the 12 h / 24 h resonance coefficients. Opaque to callers.
typedef struct {
  // Periodic terms (dpper), solar [0] and lunar [1]: e2 e3 i2 i3 l2 l3 l4 gh2 gh3 gh4 h2 h3.
  double per[2][12];
  double zmos, zmol;                        // solar and lunar mean anomalies at the epoch
  double dedt, didt, dmdt, dnodt, domdt;    // lunar-solar secular rates
  double gsto, xfact, xlamo;                // sidereal angle at the epoch, resonance terms
  double res[10];  // irez 2: d2201 d2211 d3210 d3222 d4410 d4422 d5220 d5232 d5421 d5433
                   // irez 1: del1 del2 del3 in res[0..2]
  int irez;        // 0 none, 1 one-day (24 h) resonance, 2 half-day (12 h) resonance
} AstroSgp4Deep;

// Precomputed constants for astro_sgp4_propagate. Opaque to callers.
typedef struct {
  double ecco, no_unkozai, ao;
  double mo, argpo, nodeo;
  double mdot, argpdot, nodedot, nodecf;
  double inclo, cosio, sinio, xlcof, aycof;
  double cc1, bcc4, bcc5, t2cof, omgcof, xmcof, eta, delmo, sinmao;
  double d2, d3, d4, t3cof, t4cof, t5cof;
  bool simple;  // perigee below 220 km, or deep space: higher-order drag terms are dropped
  bool deep;    // period of 225 minutes or more: `ds` is valid
  AstroSgp4Deep ds;
} AstroSgp4State;

/* A geosynchronous-class orbit: 0.9 to 1.1 revolutions per day and an eccentricity under 0.1
 * (DESIGN section 7.12). It covers geostationary and inclined geosynchronous orbits; it is a
 * test of the elements, not of SGP4's validity. */
bool astro_sat_is_geosynchronous(const AstroSatElements *elements);

// Returns false for invalid elements.
bool astro_sgp4_init(const AstroSatElements *elements, AstroSgp4State *state);

// Position (km) and velocity (km/s) in the TEME frame of date at the given
// minutes since the element epoch. Returns 0 on success or Vallado's error code:
// 1 mean eccentricity out of range, 2 mean motion < 0, 3 perturbed eccentricity
// out of range, 4 semi-latus rectum < 0, 6 satellite decayed, and 7 (ours) a deep-space
// time span beyond 1e5 minutes (about 69 days), where the resonance integrator would
// take too long. The deep-space resonance integral restarts from the epoch on every call
// (about one step of 720 minutes per 12 h of |minutes_since_epoch|); the state is not
// modified.
int astro_sgp4_propagate(const AstroSgp4State *state, double minutes_since_epoch,
                         double r_km[3], double v_km_s[3]);

// TEME position (km) to geocentric RA/Dec of date and distance (AU), ready for
// astro_horizontal. RA(true) = RA(TEME) + equation of the equinoxes
// (dpsi * cos(eps), zero under ASTRO_LOW_MEMORY, as in astro_local_sidereal).
// No aberration and no precession. Returns false for a bad vector.
bool astro_satellite_equatorial(double jd_utc, const double r_teme_km[3],
                                AstroEquatorial *out);
