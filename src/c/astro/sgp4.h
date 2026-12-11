#pragma once

#include <stdbool.h>

#include "astro.h"

// SGP4 near-Earth orbit propagator.
//
// Vallado, Crawford, Hujsak, Kelso, "Revisiting Spacetrack Report #3",
// AIAA 2006-6753 (the reference implementation, WGS-72 constants). Only the
// near-Earth model is implemented: orbits with a period of 225 minutes or
// more (SDP4, deep space) are rejected by astro_sgp4_init.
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

// Precomputed near-Earth constants for astro_sgp4_propagate. Opaque to callers.
typedef struct {
  double ecco, no_unkozai, ao;
  double mo, argpo, nodeo;
  double mdot, argpdot, nodedot, nodecf;
  double inclo, cosio, sinio, xlcof, aycof;
  double cc1, bcc4, bcc5, t2cof, omgcof, xmcof, eta, delmo, sinmao;
  double d2, d3, d4, t3cof, t4cof, t5cof;
  bool simple;  // perigee below 220 km: higher-order drag terms are dropped
} AstroSgp4State;

// Returns false for deep-space orbits (period >= 225 min) and invalid elements.
bool astro_sgp4_init(const AstroSatElements *elements, AstroSgp4State *state);

// Position (km) and velocity (km/s) in the TEME frame of date at the given
// minutes since the element epoch. Returns 0 on success or Vallado's error code:
// 1 mean eccentricity out of range, 2 mean motion < 0, 3 perturbed eccentricity
// out of range, 4 semi-latus rectum < 0, 6 satellite decayed.
int astro_sgp4_propagate(const AstroSgp4State *state, double minutes_since_epoch,
                         double r_km[3], double v_km_s[3]);

// TEME position (km) to geocentric RA/Dec of date and distance (AU), ready for
// astro_horizontal. RA(true) = RA(TEME) + equation of the equinoxes
// (dpsi * cos(eps), zero under ASTRO_LOW_MEMORY, as in astro_local_sidereal).
// No aberration and no precession. Returns false for a bad vector.
bool astro_satellite_equatorial(double jd_utc, const double r_teme_km[3],
                                AstroEquatorial *out);
