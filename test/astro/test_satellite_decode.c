/* Conversion of a 40-byte ElementRecord (DESIGN §8.3) to AstroSatElements: the ISS OMM of
 * CelesTrak 2026-12-11 is encoded by hand, decoded with catalog_satellite_decode, and SGP4
 * positions from both element sets are compared (topocentric, 0..3 days). */
#include "../../src/c/catalog/catalog.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// catalog.c links against the cache and the resource API; neither is used here.
bool persist_exists(uint32_t key) { (void)key; return false; }
int32_t persist_read_int(uint32_t key) { (void)key; return 0; }
status_t persist_write_int(uint32_t key, int32_t value) { (void)key; (void)value; return -1; }
status_t persist_delete(uint32_t key) { (void)key; return 0; }
int persist_read_data(uint32_t key, void *buffer, const size_t size) {
  (void)key; (void)buffer; (void)size;
  return -1;
}
int persist_write_data(uint32_t key, const void *data, const size_t size) {
  (void)key; (void)data; (void)size;
  return -1;
}
ResHandle resource_get_handle(uint32_t id) { (void)id; return NULL; }
size_t resource_size(ResHandle handle) { (void)handle; return 0; }
size_t resource_load_byte_range(ResHandle handle, uint32_t start, uint8_t *buffer, size_t count) {
  (void)handle; (void)start; (void)buffer; (void)count;
  return 0;
}

static int s_failures;

static void check(bool condition, const char *message) {
  if (!condition) {
    printf("FAIL: %s\n", message);
    ++s_failures;
  }
}

static void put32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t turns(double degrees) {
  return (uint32_t)(int64_t)llround(degrees / 360.0 * 4294967296.0);  // mod 2^32
}

// ISS (ZARYA), CelesTrak OMM 2026-12-11.
#define EPOCH_UNIX 1796991925u  // 2026-12-11T12:25:25
#define EPOCH_MICROSECONDS 70592
#define MEAN_MOTION 15.49835282
#define ECCENTRICITY 0.0007181
#define INCLINATION 51.6304
#define RAAN 142.4578
#define ARG_PERIGEE 118.3226
#define MEAN_ANOMALY 241.8488
#define BSTAR 0.00013783

static void encode(uint8_t record[40]) {
  float bstar = (float)BSTAR;
  memset(record, 0, 40);
  put32(record, 25544);
  put32(record + 4, EPOCH_UNIX);
  record[8] = (uint8_t)(71 & 0xFF); record[9] = 0;  // 70592 us rounds to 71 ms
  record[10] = 1;
  put32(record + 12, turns(INCLINATION));
  put32(record + 16, turns(RAAN));
  put32(record + 20, turns(ARG_PERIGEE));
  put32(record + 24, turns(MEAN_ANOMALY));
  put32(record + 28, (uint32_t)llround(ECCENTRICITY * 1e9));
  put32(record + 32, (uint32_t)llround(MEAN_MOTION * 1e8));
  memcpy(record + 36, &bstar, sizeof(bstar));
}

static double separation_deg(const AstroHorizontal *a, const AstroHorizontal *b) {
  double dz = a->azimuth_deg - b->azimuth_deg;
  dz -= 360.0 * floor((dz + 180.0) / 360.0);
  double de = a->elevation_deg - b->elevation_deg;
  double c = cos(a->elevation_deg * ASTRO_DEG);
  return sqrt(de * de + dz * dz * c * c);
}

int main(void) {
  uint8_t record[40];
  AstroSatElements decoded, reference;
  encode(record);

  if (!astro_satellites_supported()) {
    check(!catalog_satellite_decode(record, &decoded), "no decoding where satellites are off");
    puts("Satellite decode tests passed (satellites off)");
    return s_failures ? EXIT_FAILURE : EXIT_SUCCESS;
  }
  check(catalog_satellite_decode(record, &decoded), "the ISS record decodes");

  reference = (AstroSatElements){
    .epoch_jd_utc = 2440587.5 + (EPOCH_UNIX + EPOCH_MICROSECONDS / 1e6) / 86400.0,
    .bstar = BSTAR,
    .inclination = INCLINATION * ASTRO_DEG,
    .raan = RAAN * ASTRO_DEG,
    .eccentricity = ECCENTRICITY,
    .arg_perigee = ARG_PERIGEE * ASTRO_DEG,
    .mean_anomaly = MEAN_ANOMALY * ASTRO_DEG,
    .mean_motion = MEAN_MOTION * 2.0 * ASTRO_PI / 1440.0,
  };
  printf("epoch error %.3g s, inclination %.3g deg, e %.3g, mean motion %.3g rev/day, bstar %.3g\n",
         (decoded.epoch_jd_utc - reference.epoch_jd_utc) * 86400.0,
         (decoded.inclination - reference.inclination) / ASTRO_DEG,
         decoded.eccentricity - reference.eccentricity,
         (decoded.mean_motion - reference.mean_motion) * 1440.0 / (2.0 * ASTRO_PI),
         decoded.bstar - reference.bstar);
  check(fabs(decoded.epoch_jd_utc - reference.epoch_jd_utc) * 86400.0 < 0.001, "epoch to 1 ms");

  AstroSgp4State a, b;
  check(astro_sgp4_init(&reference, &a) && astro_sgp4_init(&decoded, &b), "both element sets init");
  const AstroObserver observer = {52.0, 5.0, 0.0};
  double worst = 0;
  for (double minutes = 0; minutes <= 3 * 1440.0; minutes += 1.0) {
    double ra[3], va[3], rb[3], vb[3];
    AstroEquatorial ea, eb;
    AstroHorizontal ha, hb;
    double jd = reference.epoch_jd_utc + minutes / 1440.0;
    if (astro_sgp4_propagate(&a, minutes, ra, va) || astro_sgp4_propagate(&b, minutes, rb, vb) ||
        !astro_satellite_equatorial(jd, ra, &ea) || !astro_satellite_equatorial(jd, rb, &eb) ||
        !astro_horizontal(jd, &observer, &ea, false, 10.0, &ha) ||
        !astro_horizontal(jd, &observer, &eb, false, 10.0, &hb)) {
      check(false, "propagation and horizon conversion");
      break;
    }
    double separation = separation_deg(&ha, &hb);
    if (separation > worst) worst = separation;
  }
  printf("max topocentric difference over 3 days: %.6f deg\n", worst);
  check(worst < 0.001, "positions agree with the double elements to 0.001 deg");

  // Rejections of the conversion.
  uint8_t bad[40];
  memcpy(bad, record, 40); bad[10] = 0;
  check(!catalog_satellite_decode(bad, &decoded), "VALID clear is refused");
  memcpy(bad, record, 40); put32(bad + 28, 1000000000u);
  check(!catalog_satellite_decode(bad, &decoded), "e = 1 is refused");
  memcpy(bad, record, 40); put32(bad + 32, 0);
  check(!catalog_satellite_decode(bad, &decoded), "zero mean motion is refused");
  memcpy(bad, record, 40); put32(bad + 36, 0x7FC00000u);
  check(!catalog_satellite_decode(bad, &decoded), "a NaN drag term is refused");

  if (s_failures) return EXIT_FAILURE;
  puts("Satellite decode tests passed");
  return EXIT_SUCCESS;
}
