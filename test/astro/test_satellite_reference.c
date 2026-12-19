// The watch's satellite pipeline against Skyfield (issue #107): astro_sgp4_init and
// astro_sgp4_propagate, astro_satellite_equatorial, then astro_horizontal (no refraction), for the
// ISS and Hubble element sets of test/astro/data/satellites at Kitt Peak and Greenwich, over the
// passes in skyfield_reference_2026-12-12.csv, and the geosynchronous GOES 18 and QO-100 (SDP4,
// issue #125) over 48 hours in skyfield_reference_geo_2026-12-19.csv
// (tools/generate_satellite_reference.py). Both builds.
//
// Tolerance: the satellite algorithm constant of docs/DESIGN.md section 7.9
// (astro_error_algorithm_deg(ASTRO_PATH_SATELLITE), 0.003 degrees of sky angle, which covers the
// neglected aberration of the satellite's motion and polar motion), plus a margin of
// 0.001 degrees for implementation differences in SGP4 and the TEME to Earth-fixed conversion.
// (Both are Vallado's code; they differ by well under that: the observed maximum is about 0.0002
// degrees. The reference uses UT1 = UTC, as the watch does; DUT1 has its own error term.) Elevation is
// compared as it is; azimuth is scaled by 1 / max(cos(El), cos(89 deg)) like the estimator does.
//
// Usage: test_satellite_reference [data-dir]
#include "../../src/c/astro/accuracy.h"
#include "../../src/c/astro/astro.h"
#include "../../src/c/astro/sgp4.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MARGIN_DEG 0.001
#define MAX_SATELLITES 4

typedef struct {
  int norad;
  double epoch_jd;
  AstroSatElements elements;
  AstroSgp4State state;
} Satellite;

typedef struct {
  const char *key;
  AstroObserver observer;
} Site;

static const Site sites[] = {
  {"kittpeak", {31.9583, -111.5967, 2096.0}},
  {"greenwich", {51.4778, -0.0015, 46.0}},
};

static int failures;

static double value(const char *line, const char *name) {
  char pattern[32];
  snprintf(pattern, sizeof pattern, " %s=", name);
  const char *at = strstr(line, pattern);
  return at ? atof(at + strlen(pattern)) : NAN;
}

// One reference file: two satellites and at least min_rows samples.
static void check_file(const char *dir, const char *name, int min_rows) {
  char path[512];
  snprintf(path, sizeof path, "%s/%s", dir, name);
  FILE *file = fopen(path, "r");
  if (!file) {
    printf("FAIL: cannot open %s\n", path);
    failures++;
    return;
  }
  Satellite satellites[MAX_SATELLITES];
  int count = 0, rows = 0;
  double base_jd = NAN;
  double worst_el = 0, worst_az_scaled = 0, worst_sky = 0;
  int worst_case = 0;
  double tolerance = astro_error_algorithm_deg(ASTRO_PATH_SATELLITE) + MARGIN_DEG;
  char line[600];
  while (fgets(line, sizeof line, file)) {
    if (line[0] == '#') {
      if (strstr(line, "# base_jd_utc ")) base_jd = atof(line + 14);
      if (!strncmp(line, "# elements ", 11) && count < MAX_SATELLITES) {
        Satellite *s = &satellites[count++];
        s->norad = atoi(line + 11);
        s->epoch_jd = base_jd + value(line, "epoch_s") / 86400.0;
        s->elements = (AstroSatElements){
          .epoch_jd_utc = s->epoch_jd,
          .bstar = value(line, "bstar"),
          .inclination = value(line, "inclination") * ASTRO_DEG,
          .raan = value(line, "raan") * ASTRO_DEG,
          .eccentricity = value(line, "eccentricity"),
          .arg_perigee = value(line, "arg_perigee") * ASTRO_DEG,
          .mean_anomaly = value(line, "mean_anomaly") * ASTRO_DEG,
          .mean_motion = value(line, "mean_motion") * 2.0 * ASTRO_PI / 1440.0,
        };
        if (!astro_sgp4_init(&s->elements, &s->state)) {
          printf("FAIL: SGP4 refuses the elements of %d\n", s->norad);
          failures++;
        }
      }
      continue;
    }
    int norad;
    char site_key[32];
    double t_s, alt, az, range_km;
    if (sscanf(line, "%d,%31[^,],%lf,%lf,%lf,%lf", &norad, site_key, &t_s, &alt, &az,
               &range_km) != 6) {
      continue;  // the column header
    }
    const Satellite *sat = NULL;
    const Site *site = NULL;
    for (int i = 0; i < count; ++i) if (satellites[i].norad == norad) sat = &satellites[i];
    for (unsigned i = 0; i < sizeof sites / sizeof sites[0]; ++i) {
      if (!strcmp(sites[i].key, site_key)) site = &sites[i];
    }
    if (!sat || !site || base_jd != base_jd) {
      printf("FAIL: row for an unknown satellite or site: %s", line);
      failures++;
      continue;
    }
    double jd = base_jd + t_s / 86400.0;
    double r[3], v[3];
    AstroEquatorial equatorial;
    AstroHorizontal horizontal;
    if (astro_sgp4_propagate(&sat->state, (jd - sat->epoch_jd) * 1440.0, r, v) ||
        !astro_satellite_equatorial(jd, r, &equatorial) ||
        !astro_horizontal(jd, &site->observer, &equatorial, false, 10.0, &horizontal)) {
      printf("FAIL: the pipeline failed for %s", line);
      failures++;
      continue;
    }
    ++rows;
    double d_el = horizontal.elevation_deg - alt;
    double d_az = horizontal.azimuth_deg - az;
    d_az -= 360.0 * floor((d_az + 180.0) / 360.0);
    double cos_el = fmax(cos(alt * ASTRO_DEG), cos(89.0 * ASTRO_DEG));
    // Elevation as it is; azimuth as a displayed azimuth error: divided by the floored cos(El)
    // the same way the estimator scales sky-angle terms, so the sky angle is d_az * cos(El).
    double az_scaled = fabs(d_az) * cos_el;
    double sky = sqrt(d_el * d_el + az_scaled * az_scaled);
    if (fabs(d_el) > worst_el) worst_el = fabs(d_el);
    if (az_scaled > worst_az_scaled) worst_az_scaled = az_scaled;
    if (sky > worst_sky) { worst_sky = sky; worst_case = norad; }
    if (fabs(d_el) > tolerance || fabs(d_az) > tolerance / cos_el) {
      printf("FAIL: %d %s t=%.0f: dEl %.5f dAz %.5f (cos El %.3f) exceeds %.4f\n", norad, site_key,
             t_s, d_el, d_az, cos_el, tolerance);
      failures++;
    }
  }
  fclose(file);
  if (count != 2 || rows < min_rows) {
    printf("FAIL: expected two satellites and at least 200 rows, got %d and %d\n", count, rows);
    failures++;
  }
  printf("%s: %d samples, max elevation difference %.6f deg, max azimuth "
         "difference x cos(El) %.6f deg, worst sky angle %.6f deg (satellite %d); tolerance %.4f deg\n",
         name, rows, worst_el, worst_az_scaled, worst_sky, worst_case, tolerance);
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "data/satellites";
  check_file(dir, "skyfield_reference_2026-12-12.csv", 200);      // ISS, Hubble (SGP4)
  check_file(dir, "skyfield_reference_geo_2026-12-19.csv", 150);  // GOES 18, QO-100 (SDP4)
  if (failures) return EXIT_FAILURE;
  puts("test_satellite_reference passed");
  return EXIT_SUCCESS;
}
