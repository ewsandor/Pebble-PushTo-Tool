// Measurement hook for the SGP4 propagator: see test_sgp4.h.
#include "test_sgp4.h"

#if defined(TEST_SGP4)

#include <pebble.h>

#include <math.h>

#include "astro/astro.h"
#include "astro/sgp4.h"
#include "services/location.h"

#define CALLS 100

// ISS (ZARYA), fixed element set: epoch 2026-12-10T20:56:53.892672 UTC.
#define ISS_EPOCH_JD_UTC 2461385.37284598

static AstroSgp4State s_state;
static bool s_ready;

// Out of line: the hook's locals must not sit under the ephemeris reads called from tick().
__attribute__((noinline)) void test_sgp4_init(void) {
  if (!astro_satellites_supported()) {
    APP_LOG(APP_LOG_LEVEL_INFO, "SGP4 test: satellites not supported on this platform");
    return;
  }
  const AstroSatElements iss = {
    .epoch_jd_utc = ISS_EPOCH_JD_UTC,
    .bstar = 0.00014331763,
    .inclination = 51.6304 * ASTRO_DEG,
    .raan = 145.6523 * ASTRO_DEG,
    .eccentricity = 0.00072144,
    .arg_perigee = 116.1012 * ASTRO_DEG,
    .mean_anomaly = 244.072 * ASTRO_DEG,
    .mean_motion = 15.49825926 * 2.0 * ASTRO_PI / 1440.0,
  };
  s_ready = astro_sgp4_init(&iss, &s_state);
  APP_LOG(APP_LOG_LEVEL_INFO, "SGP4 test: init %s, state %u bytes, heap free %u",
          s_ready ? "ok" : "failed", (unsigned)sizeof(s_state), (unsigned)heap_bytes_free());
}

// Milli-degrees as "-12.345" (APP_LOG has no %f).
static void format_deg(char *out, size_t size, double degrees) {
  int milli = (int)(degrees * 1000.0 + (degrees < 0 ? -0.5 : 0.5));
  snprintf(out, size, "%s%d.%03d", milli < 0 ? "-" : "", abs(milli) / 1000, abs(milli) % 1000);
}

__attribute__((noinline)) void test_sgp4_tick(void) {
  if (!s_ready) return;
  time_t seconds;
  uint16_t ms;
  time_ms(&seconds, &ms);
  double jd = 2440587.5 + ((double)seconds + ms / 1000.0) / 86400.0;
  double minutes = (jd - ISS_EPOCH_JD_UTC) * 1440.0;
  double r[3], v[3];
  volatile double sink = 0;
  time_t start_s, end_s;
  uint16_t start_ms, end_ms;
  time_ms(&start_s, &start_ms);
  int code = 0;
  for (int i = 0; i < CALLS && code == 0; i++) {
    code = astro_sgp4_propagate(&s_state, minutes + i * 1e-6, r, v);  // t varies: no CSE
    sink += r[0];
  }
  time_ms(&end_s, &end_ms);
  int total_ms = (int)((end_s - start_s) * 1000 + end_ms - start_ms);
  if (total_ms < 0) total_ms += 1000;  // the emulator's seconds and ms can be read across a tick
  if (code) {
    APP_LOG(APP_LOG_LEVEL_INFO, "SGP4 test: propagate error %d at %d min", code, (int)minutes);
    return;
  }
  AstroObserver observer;
  AstroEquatorial equatorial;
  AstroHorizontal horizontal;
  if (!location_observer(&observer)) {
    APP_LOG(APP_LOG_LEVEL_INFO, "SGP4 test: %d calls in %d ms (%d us/call), no observer", CALLS,
            total_ms, total_ms * 1000 / CALLS);
    return;
  }
  if (!astro_satellite_equatorial(jd, r, &equatorial) ||
      !astro_horizontal(jd, &observer, &equatorial, false, 15.0, &horizontal)) {
    APP_LOG(APP_LOG_LEVEL_INFO, "SGP4 test: could not compute alt/az");
    return;
  }
  char alt[12], az[12];
  format_deg(alt, sizeof alt, horizontal.elevation_deg);
  format_deg(az, sizeof az, horizontal.azimuth_deg);
  APP_LOG(APP_LOG_LEVEL_INFO,
          "SGP4 test: %d calls in %d ms (%d us/call), t=%d min, r=%d km, alt %s az %s",
          CALLS, total_ms, total_ms * 1000 / CALLS, (int)minutes,
          (int)sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]), alt, az);
}

#endif  // TEST_SGP4
