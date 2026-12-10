#pragma once

#include "astro.h"

#include <stdbool.h>
#include <stdint.h>

/* Display precision from an estimated error (issue #103). The estimator sums independent error
 * terms linearly, so the result is an upper bound for the displayed azimuth and elevation, not a
 * statistical confidence. The step selector turns it into the finest display step the error
 * supports. No Pebble headers: both are host-testable. */

typedef enum {
  ASTRO_PATH_FIXED,
  ASTRO_PATH_SUN,
  ASTRO_PATH_PLANET,
  ASTRO_PATH_MOON,
  ASTRO_PATH_PLUTO,
  ASTRO_PATH_MINOR,
} AstroPath;

typedef struct {
  AstroPath path;
  double element_age_days;     // Minor planets: |t - element epoch|; 0 otherwise.
  double distance_au;          // 0 = effectively infinite.
  double location_accuracy_m;  // Clamped to [0, 100000]; the phone may send 2147483647 for unknown.
  double elevation_deg;        // Apparent elevation.
  bool refraction;             // Refraction correction on.
  double rate_az_deg_s, rate_el_deg_s;  // >= 0
} AstroErrorInput;

typedef struct {
  double az_deg, el_deg;  // Static error, excluding the refresh delay.
} AstroError;

// Watch clock (1 s) plus neglected DUT1 (0.9 s).
#define ASTRO_CLOCK_ERROR_S 1.9
// Minor-planet element drift: error_deg = ASTRO_ELEMENT_DRIFT_DEG_PER_DAY2 * age_days^2.
#define ASTRO_ELEMENT_DRIFT_DEG_PER_DAY2 6.8e-7

#define ASTRO_STEP_COUNT 5  // Index 0..4 = 0.01, 0.05, 0.1, 0.5, 1 degree.

// Algorithm error constant for a path (degrees of sky angle) for this build.
double astro_error_algorithm_deg(AstroPath path);
void astro_error_estimate(const AstroErrorInput *in, AstroError *out);
// Display step in degrees; indices above the last return the coarsest step.
double astro_step_deg(uint8_t index);
// Refresh interval in ms: (step - 2 * static) / rate, clamped to 1..60 s, whole seconds.
uint32_t astro_refresh_ms(double step_deg, double static_err_deg, double rate_deg_s);
// Finest step index >= max_index that the error supports; see accuracy.c.
uint8_t astro_display_step(double static_err_deg, double rate_deg_s, uint8_t max_index,
                           uint8_t prev_index);
// The error rounded up to the 1-2.5-5 series 0.0025 ... 10 degrees, as text ("0.025"); ">10"
// above 10 degrees and for NaN.
const char *astro_error_text(double err_deg);
