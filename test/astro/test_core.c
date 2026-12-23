#include "../../src/c/astro/astro.h"
#include "../../src/c/astro/events.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void near(double actual, double expected, double tolerance) {
  if (fabs(actual - expected) > tolerance) {
    fprintf(stderr, "expected %.9f, got %.9f (tolerance %.9f)\n",
            expected, actual, tolerance);
    assert(0);
  }
}

static bool fixed_position(void *context, double jd_utc, AstroEquatorial *position) {
  (void)jd_utc;
  *position = *(AstroEquatorial *)context;
  return true;
}

static void test_stellar_pointing(bool export) {
  // Astropy/ERFA apparent AltAz from FK5 J2000 coordinates, proper motion,
  // UT1=UTC and zero pressure. Geodetic coordinates are east-positive.
  static const struct {
    double ra, dec, pm_ra, pm_dec, jd, lat, lon, height, az, alt;
  } references[] = {
    {101.2871, -16.7161, -553, -1205, 2461041.5, 51.4779, 0, 0, 179.053126, 21.765588},
    {101.2871, -16.7161, -553, -1205, 2464845.75, -30.169, -70.806, 2200, 195.675622, -41.614907},
    {101.2871, -16.7161, -553, -1205, 2461041.5, 69.65, 18.9553, 30, 197.266134, 2.659185},
    {219.8996, -60.8353, -3642, 699, 2461041.5, 51.4779, 0, 0, 130.168453, -56.475806},
    {219.8996, -60.8353, -3642, 699, 2464845.75, -30.169, -70.806, 2200, 211.546444, 45.624857},
    {219.8996, -60.8353, -3642, 699, 2464845.75, 69.65, 18.9553, 30, 276.721313, -71.205711},
    {279.2346, 38.7836, 202, 286, 2461041.5, 51.4779, 0, 0, 0.946190, 0.290882},
    {279.2346, 38.7836, 202, 286, 2464845.75, -30.169, -70.806, 2200, 8.337126, 20.379181},
    {279.2346, 38.7836, 202, 286, 2464845.75, 69.65, 18.9553, 30, 276.516096, 39.502922},
    {213.9154, 19.1825, -1093, -1998, 2461041.5, 51.4779, 0, 0, 60.079262, 1.149933},
    {213.9154, 19.1825, -1093, -1998, 2464845.75, -30.169, -70.806, 2200, 305.462132, 17.656690},
    {213.9154, 19.1825, -1093, -1998, 2461041.5, 69.65, 18.9553, 30, 78.923506, 16.236711},
  };
  double max_az = 0, max_alt = 0;
  for (size_t i = 0; i < sizeof(references) / sizeof(references[0]); ++i) {
    if (export) {
      printf("%.8f,%.8f,%.0f,%.0f,%.8f,%.8f,%.8f,%.0f,%.8f,%.8f\n",
        references[i].ra, references[i].dec, references[i].pm_ra, references[i].pm_dec,
        references[i].jd, references[i].lat, references[i].lon, references[i].height,
        references[i].az, references[i].alt);
      continue;
    }
    AstroEquatorial position;
    AstroHorizontal horizontal;
    AstroObserver observer = {references[i].lat, references[i].lon, references[i].height};
    assert(astro_fixed_apparent(astro_julian_tt(references[i].jd), references[i].ra,
                               references[i].dec, references[i].pm_ra,
                               references[i].pm_dec, &position));
    assert(astro_horizontal(references[i].jd, &observer, &position, false, 10, &horizontal));
    assert(horizontal.azimuth_defined);
    double az_error = fabs(remainder(horizontal.azimuth_deg - references[i].az, 360));
    double alt_error = fabs(horizontal.altitude_deg - references[i].alt);
    if (az_error > 0.01 || alt_error > 0.01) {
      fprintf(stderr, "ERFA star case %zu: az error %.6f, alt error %.6f degrees\n",
              i, az_error, alt_error);
      assert(0);
    }
    max_az = fmax(max_az, az_error);
    max_alt = fmax(max_alt, alt_error);
  }
  if (!export) printf("ERFA stellar pointing: %zu cases; max az %.5f, alt %.5f degrees\n",
         sizeof(references) / sizeof(references[0]), max_az, max_alt);
}

static uint64_t lcg_state = 0x9E3779B97F4A7C15ull;

static double lcg_uniform(double low, double high) {
  lcg_state = lcg_state * 6364136223846793005ull + 1442695040888963407ull;
  return low + (high - low) * ((double)(lcg_state >> 11) / 9007199254740992.0);
}

static double check_sincos_value(double x, double *max_tan) {
  double s, c;
  astro_sincos(x, &s, &c);
  assert(s == astro_sin(x) && c == astro_cos(x));
  double error = fmax(fabs(s - sin(x)), fabs(c - cos(x)));
  if (fabs(cos(x)) > 1e-3) {
    double expected = tan(x);
    double relative = fabs(astro_tan(x) - expected) / fmax(1.0, fabs(expected));
    *max_tan = fmax(*max_tan, relative);
  }
  return error;
}

static void test_sincos(void) {
  double max_small = 0, max_large = 0, max_tan = 0, max_edge = 0;
  for (int i = 0; i < 1000000; ++i) {
    max_small = fmax(max_small, check_sincos_value(lcg_uniform(-2 * ASTRO_PI, 2 * ASTRO_PI), &max_tan));
  }
  for (int i = 0; i < 1000000; ++i) {
    max_large = fmax(max_large, check_sincos_value(lcg_uniform(-1e5, 1e5), &max_tan));
  }
  // Quadrant boundaries and their neighbours.
  for (int k = -64; k <= 64; ++k) {
    double x = k * (ASTRO_PI / 2);
    max_edge = fmax(max_edge, check_sincos_value(x, &max_tan));
    max_edge = fmax(max_edge, check_sincos_value(nextafter(x, INFINITY), &max_tan));
    max_edge = fmax(max_edge, check_sincos_value(nextafter(x, -INFINITY), &max_tan));
  }
  // Beyond the exact-reduction range the argument is wrapped first.
  near(astro_sin(1e9), sin(1e9), 1e-6);
  near(astro_cos(-1e9), cos(-1e9), 1e-6);
  assert(max_small <= 1e-13 && max_large <= 1e-10 && max_edge <= 1e-13);
  assert(max_tan <= 1e-10);
  double s = 1, c = 0;
  astro_sincos(0.0, &s, &c);
  assert(s == 0 && !signbit(s) && c == 1);
  astro_sincos(-0.0, &s, &c);
  assert(s == 0 && signbit(s) && c == 1);
  assert(signbit(astro_sin(-0.0)) && astro_cos(-0.0) == 1);
  const double bad[] = {INFINITY, -INFINITY, NAN};
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
    astro_sincos(bad[i], &s, &c);
    assert(isnan(s) && isnan(c));
    assert(isnan(astro_sin(bad[i])) && isnan(astro_cos(bad[i])) && isnan(astro_tan(bad[i])));
  }
  astro_sincos(1.0, &s, NULL);
  near(s, sin(1.0), 1e-15);
  astro_sincos(1.0, NULL, &c);
  near(c, cos(1.0), 1e-15);
  astro_sincos(1.0, NULL, NULL);
  astro_sincos(INFINITY, NULL, NULL);
  printf("astro_sincos: max abs error %.2e (|x|<=2pi), %.2e (|x|<=1e5), %.2e (quadrant edges); max tan error %.2e\n",
         max_small, max_large, max_edge, max_tan);
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "--references") == 0) {
    test_stellar_pointing(true);
    return 0;
  }
  assert(argc == 1);
  test_sincos();
  test_stellar_pointing(false);
  near(astro_julian_day(0), 2440587.5, 1e-10);
  const double utc_dates[] = {2457754.5, 2461041.5, 2461545.5};
  for (size_t i = 0; i < sizeof(utc_dates) / sizeof(utc_dates[0]); ++i) {
    near(astro_julian_tt(utc_dates[i]), utc_dates[i] + 69.184 / 86400.0, 1e-9);
  }
  // Meeus chapter 12, 1987 April 10 at 0h UT.
  near(astro_gmst(2446895.5) / ASTRO_DEG, 197.693195, 0.00001);

  const double jd = 2451545.0;
  AstroObserver equator = {0, 0, 0};
  AstroEquatorial position = {astro_local_sidereal(jd, 0) + ASTRO_PI / 2, 0, 0};
  AstroHorizontal horizontal;
  assert(astro_horizontal(jd, &equator, &position, false, 10, &horizontal));
  near(horizontal.azimuth_deg, 90, 1e-8);
  near(horizontal.altitude_deg, 0, 1e-8);
  assert(astro_horizontal(jd, &equator, &position, true, 10, &horizontal));
  near(horizontal.altitude_deg, 0.4847, 0.002);

  position.distance_au = 384400.0 / 149597870.7;
  assert(astro_horizontal(jd, &equator, &position, false, 10, &horizontal));
  near(horizontal.altitude_deg, -0.9507, 0.003);

  position.ra = astro_local_sidereal(jd, 0);
  position.distance_au = 0;
  assert(astro_horizontal(jd, &equator, &position, false, 10, &horizontal));
  near(horizontal.altitude_deg, 90, 1e-7);
  assert(!horizontal.azimuth_defined);
  equator.latitude_deg = 91;
  assert(!astro_horizontal(jd, &equator, &position, false, 10, &horizontal));

  AstroEquatorial star;
  star = (AstroEquatorial){2.3, 0.7, 0};
  astro_precess(2451545.0, 2461041.5, &star);
  astro_precess(2461041.5, 2451545.0, &star);
  near(star.ra, 2.3, 1e-10);
  near(star.dec, 0.7, 1e-10);
  assert(astro_fixed_apparent(2451545.0, 0, 90, 1000, -200, &star));
  assert(isfinite(star.ra) && isfinite(star.dec));
  assert(!astro_fixed_apparent(2451545.0, 360, 0, 0, 0, &star));

  equator.latitude_deg = 0;
  position = (AstroEquatorial){astro_local_sidereal(jd, 0), 0, 0};
  AstroEvent event;
  assert(astro_next_event(jd, &equator, fixed_position, &position, false, false, false, &event));
  assert(event.kind == ASTRO_EVENT_SET);
  near((event.jd_utc - jd) * 24, 6.021, 0.03);
  assert(astro_horizontal(event.jd_utc, &equator, &position, false, 10, &horizontal));
  near(horizontal.altitude_deg, -0.5667, 0.002);
  equator.latitude_deg = 80;
  position.dec = 80 * ASTRO_DEG;
  assert(astro_next_event(jd, &equator, fixed_position, &position, false, false, false, &event));
  assert(event.kind == ASTRO_EVENT_CIRCUMPOLAR);
  position.dec = -80 * ASTRO_DEG;
  assert(astro_next_event(jd, &equator, fixed_position, &position, false, false, false, &event));
  assert(event.kind == ASTRO_EVENT_NEVER_RISES);
  puts("astro core tests passed");
  return 0;
}
