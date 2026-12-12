/* Truncated, compact VSOP87D and Pluto series (the shipped resource) against a reference
 * built with --full-vsop (every VSOP87D term as doubles, every Pluto row). The accuracy share
 * of truncation plus encoding is 0.002 degrees of topocentric position per body
 * (docs/DESIGN.md sections 7.5 and 7.9). The decoder is included so that the static vsop()
 * can be compared directly in heliocentric coordinates. */
#include "../../src/c/astro/ephemeris.c"
#include "../../src/c/astro/events.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define PRV_SHARE_DEG 0.002
#define PRV_HALF_SHARE_DEG 0.001

typedef struct {
  uint8_t *data;
  size_t size;
  AstroEphemeris ephemeris;
} PrvResource;

typedef struct {
  double maximum;
  double sum_squared;
  unsigned count;
} PrvStats;

typedef struct {
  const AstroEphemeris *ephemeris;
  AstroBodyKind kind;
  unsigned index;
} PrvBody;

// Minimum geocentric distance (AU) per VSOP87D planet, as in tools/build_ephemeris.py; Earth's
// series is judged at Venus's distance.
static const double prv_min_distance_au[8] = {0.55, 0.26, 0.26, 0.37, 3.9, 8.0, 17.3, 28.8};
static const char *const prv_names[8] = {"Mercury", "Venus", "Earth", "Mars", "Jupiter",
                                         "Saturn", "Uranus", "Neptune"};
static const AstroObserver prv_observers[] = {
  {51.4779, 0, 0},
  {-30.169, -70.806, 2200},
};

static bool prv_read(void *context, uint32_t offset, void *destination, size_t length) {
  const PrvResource *resource = context;
  if (offset > resource->size || length > resource->size - offset) {
    return false;
  }
  memcpy(destination, resource->data + offset, length);
  return true;
}

static void prv_open(PrvResource *resource, const char *path) {
  FILE *file = fopen(path, "rb");
  assert(file);
  assert(fseek(file, 0, SEEK_END) == 0);
  long size = ftell(file);
  assert(size > 0);
  rewind(file);
  resource->data = malloc((size_t)size);
  assert(resource->data);
  assert(fread(resource->data, 1, (size_t)size, file) == (size_t)size);
  fclose(file);
  resource->size = (size_t)size;
  assert(astro_ephemeris_init(&resource->ephemeris, prv_read, resource));
}

static void prv_record(PrvStats *stats, double error) {
  error = fabs(error);
  stats->maximum = fmax(stats->maximum, error);
  stats->sum_squared += error * error;
  ++stats->count;
}

static void prv_print(const char *label, const char *unit, const PrvStats *stats) {
  printf("%s: max %.6f %s, RMS %.6f %s\n", label, stats->maximum, unit,
         sqrt(stats->sum_squared / stats->count), unit);
}

static double prv_apparent_separation(AstroEquatorial a, AstroEquatorial b) {
  double dra = remainder(a.ra - b.ra, 2 * ASTRO_PI) * cos((a.dec + b.dec) / 2);
  return hypot(dra, a.dec - b.dec) / ASTRO_DEG;
}

static double prv_horizontal_separation(AstroHorizontal a, AstroHorizontal b) {
  double altitude_a = a.elevation_deg * ASTRO_DEG;
  double altitude_b = b.elevation_deg * ASTRO_DEG;
  double azimuth_delta = remainder(a.azimuth_deg - b.azimuth_deg, 360) * ASTRO_DEG;
  double cosine = sin(altitude_a) * sin(altitude_b) +
    cos(altitude_a) * cos(altitude_b) * cos(azimuth_delta);
  return acos(fmax(-1, fmin(1, cosine))) / ASTRO_DEG;
}

static bool prv_position(void *context, double jd_utc, AstroEquatorial *position) {
  const PrvBody *body = context;
  AstroBodyPosition result;
  if (!astro_ephemeris_position(body->ephemeris, body->kind, body->index,
                                astro_julian_tt(jd_utc), &result)) {
    return false;
  }
  *position = result.equatorial;
  return true;
}

/* Fast reference for the daily 1900-2100 samples: the full series' terms (all wide in the
 * reference resource) are loaded once and each term's phase is advanced by one day with an
 * angle-addition rotation, re-seeded with cos/sin every PRV_RESEED days so rounding cannot
 * accumulate (relative error below 1e-11). Evaluating 31,577 terms through the decoder for
 * 73,050 days would take minutes. */
#define PRV_RESEED 1000

typedef struct {
  double amplitude, phase, frequency;
  double cosine, sine, step_cosine, step_sine;
} PrvTerm;

typedef struct {
  PrvTerm *terms[3][6];
  unsigned counts[3][6];
} PrvSeries;

static void prv_load_series(const PrvResource *resource, unsigned planet, PrvSeries *series) {
  for (unsigned axis = 0; axis < 3; ++axis) {
    for (unsigned power = 0; power < 6; ++power) {
      const uint8_t *entry = resource->data + resource->ephemeris.directory_offset +
        ((planet * 3u + axis) * 6u + power) * DIRECTORY_ENTRY_SIZE;
      unsigned count = bytes_u16(entry + 4);
      assert(bytes_u16(entry + 6) == count);  // --full-vsop stores every term as doubles.
      series->counts[axis][power] = count;
      series->terms[axis][power] = calloc(count ? count : 1, sizeof(PrvTerm));
      assert(series->terms[axis][power]);
      for (unsigned i = 0; i < count; ++i) {
        const uint8_t *term = resource->data + bytes_u32(entry) + i * WIDE_TERM_SIZE;
        series->terms[axis][power][i] = (PrvTerm){f64(term), f64(term + 8), f64(term + 16),
                                                  0, 0, 0, 0};
      }
    }
  }
}

static void prv_seed_series(PrvSeries *series, double tau, double step) {
  for (unsigned axis = 0; axis < 3; ++axis) {
    for (unsigned power = 0; power < 6; ++power) {
      for (unsigned i = 0; i < series->counts[axis][power]; ++i) {
        PrvTerm *term = &series->terms[axis][power][i];
        term->cosine = cos(term->phase + term->frequency * tau);
        term->sine = sin(term->phase + term->frequency * tau);
        term->step_cosine = cos(term->frequency * step);
        term->step_sine = sin(term->frequency * step);
      }
    }
  }
}

// Evaluates the series at the seeded tau and advances every term by one step.
static Spherical prv_step_series(PrvSeries *series, double tau) {
  double coordinates[3] = {0, 0, 0};
  for (unsigned axis = 0; axis < 3; ++axis) {
    double tau_power = 1;
    for (unsigned power = 0; power < 6; ++power) {
      double sum = 0;
      for (unsigned i = 0; i < series->counts[axis][power]; ++i) {
        PrvTerm *term = &series->terms[axis][power][i];
        sum += term->amplitude * term->cosine;
        double cosine = term->cosine * term->step_cosine - term->sine * term->step_sine;
        term->sine = term->sine * term->step_cosine + term->cosine * term->step_sine;
        term->cosine = cosine;
      }
      coordinates[axis] += sum * tau_power;
      tau_power *= tau;
    }
  }
  return (Spherical){astro_wrap(coordinates[0]), coordinates[1], coordinates[2]};
}

static void prv_free_series(PrvSeries *series) {
  for (unsigned axis = 0; axis < 3; ++axis) {
    for (unsigned power = 0; power < 6; ++power) {
      free(series->terms[axis][power]);
    }
  }
}

// Heliocentric position error over the minimum geocentric distance, degrees.
static double prv_heliocentric_error(Spherical a, Spherical b, double distance_au) {
  double along = a.radius * cos(a.latitude) * remainder(a.longitude - b.longitude, 2 * ASTRO_PI);
  double across = a.radius * (a.latitude - b.latitude);
  double radial = a.radius - b.radius;
  return sqrt(along * along + across * across + radial * radial) / distance_au / ASTRO_DEG;
}

int main(int argc, char **argv) {
  assert(argc == 3);
  static PrvResource truncated, full;
  prv_open(&truncated, argv[1]);
  prv_open(&full, argv[2]);
  assert(full.ephemeris.pluto_count == 43);
  assert(truncated.ephemeris.pluto_count <= full.ephemeris.pluto_count);
  bool failed = false;

  // Daily heliocentric samples over the 1900-2100 precision interval; the Sun is Earth's
  // series inverted, so its ecliptic longitude and latitude errors are Earth's.
  PrvStats heliocentric[8] = {{0}};
  PrvStats sun_longitude = {0}, sun_latitude = {0};
  static PrvSeries reference[8];
  for (unsigned planet = 0; planet < 8; ++planet) {
    prv_load_series(&full, planet, &reference[planet]);
  }
  // The rotation reference must match the decoder on the full resource.
  for (unsigned planet = 0; planet < 8; ++planet) {
    double jd = 2459000.5 + 37 * planet;
    Spherical decoded, rotated;
    assert(vsop(&full.ephemeris, planet, jd, &decoded));
    prv_seed_series(&reference[planet], (jd - 2451545.0) / 365250.0, 1 / 365250.0);
    rotated = prv_step_series(&reference[planet], (jd - 2451545.0) / 365250.0);
    assert(prv_heliocentric_error(decoded, rotated, 1) < 1e-9);
  }
  unsigned day = 0;
  for (double jd = 2415020.5; jd <= 2488069.5; jd += 1, ++day) {
    double tau = (jd - 2451545.0) / 365250.0;
    for (unsigned planet = 0; planet < 8; ++planet) {
      Spherical short_position, full_position;
      if (day % PRV_RESEED == 0) {
        prv_seed_series(&reference[planet], tau, 1 / 365250.0);
      }
      full_position = prv_step_series(&reference[planet], tau);
      assert(vsop(&truncated.ephemeris, planet, jd, &short_position));
      prv_record(&heliocentric[planet],
                 prv_heliocentric_error(full_position, short_position,
                                        prv_min_distance_au[planet]));
      if (planet == 2) {
        prv_record(&sun_longitude,
                   remainder(short_position.longitude - full_position.longitude,
                             2 * ASTRO_PI) / ASTRO_DEG);
        prv_record(&sun_latitude, (short_position.latitude - full_position.latitude) /
                   ASTRO_DEG);
      }
    }
  }
  for (unsigned planet = 0; planet < 8; ++planet) {
    prv_free_series(&reference[planet]);
  }
  for (unsigned planet = 0; planet < 8; ++planet) {
    char label[96];
    snprintf(label, sizeof(label), "%s heliocentric error at %.2f AU", prv_names[planet],
             prv_min_distance_au[planet]);
    prv_print(label, "degrees", &heliocentric[planet]);
    if (heliocentric[planet].maximum > PRV_HALF_SHARE_DEG) {
      fprintf(stderr, "%s exceeds its half of the share\n", prv_names[planet]);
      failed = true;
    }
  }
  prv_print("Sun ecliptic longitude", "degrees", &sun_longitude);
  prv_print("Sun ecliptic latitude", "degrees", &sun_latitude);

  // Daily apparent and topocentric samples over 2026-2036 at Greenwich and in Chile, and next
  // rise/set every 30 days.
  static const PrvBody bodies[] = {
    {NULL, ASTRO_SUN, 0}, {NULL, ASTRO_PLANET, 0}, {NULL, ASTRO_PLANET, 1},
    {NULL, ASTRO_PLANET, 3}, {NULL, ASTRO_PLANET, 4}, {NULL, ASTRO_PLANET, 5},
    {NULL, ASTRO_PLANET, 6}, {NULL, ASTRO_PLANET, 7}, {NULL, ASTRO_PLUTO, 0},
  };
  static const char *const body_names[] = {"Sun", "Mercury", "Venus", "Mars", "Jupiter",
                                           "Saturn", "Uranus", "Neptune", "Pluto"};
  PrvStats all_apparent = {0}, all_topocentric = {0}, all_rise_set = {0};
  for (size_t b = 0; b < sizeof(bodies) / sizeof(bodies[0]); ++b) {
    PrvStats apparent = {0}, topocentric = {0}, rise_set = {0};
    PrvBody short_body = bodies[b], full_body = bodies[b];
    short_body.ephemeris = &truncated.ephemeris;
    full_body.ephemeris = &full.ephemeris;
    for (double jd = 2461041.5; jd <= 2465028.5; jd += 1) {
      AstroBodyPosition short_position, full_position;
      double jd_tt = astro_julian_tt(jd);
      assert(astro_ephemeris_position(&truncated.ephemeris, bodies[b].kind, bodies[b].index,
                                      jd_tt, &short_position));
      assert(astro_ephemeris_position(&full.ephemeris, bodies[b].kind, bodies[b].index,
                                      jd_tt, &full_position));
      prv_record(&apparent, prv_apparent_separation(short_position.equatorial,
                                                    full_position.equatorial));
      for (size_t i = 0; i < sizeof(prv_observers) / sizeof(prv_observers[0]); ++i) {
        AstroHorizontal short_horizontal, full_horizontal;
        assert(astro_horizontal(jd, &prv_observers[i], &short_position.equatorial, false, 10,
                                &short_horizontal));
        assert(astro_horizontal(jd, &prv_observers[i], &full_position.equatorial, false, 10,
                                &full_horizontal));
        prv_record(&topocentric, prv_horizontal_separation(short_horizontal,
                                                           full_horizontal));
      }
      if (fmod(jd - 2461041.5, 30) == 0) {
        for (size_t i = 0; i < sizeof(prv_observers) / sizeof(prv_observers[0]); ++i) {
          AstroEvent short_event, full_event;
          bool sun = bodies[b].kind == ASTRO_SUN;
          assert(astro_next_event(jd, &prv_observers[i], prv_position, &short_body, true, sun,
                                  false, &short_event));
          assert(astro_next_event(jd, &prv_observers[i], prv_position, &full_body, true, sun,
                                  false, &full_event));
          assert(short_event.kind == full_event.kind);
          if (short_event.kind == ASTRO_EVENT_RISE || short_event.kind == ASTRO_EVENT_SET) {
            prv_record(&rise_set, (short_event.jd_utc - full_event.jd_utc) * 86400);
          }
        }
      }
    }
    printf("%s: apparent max %.6f RMS %.6f, topocentric max %.6f RMS %.6f degrees; "
           "rise/set max %.2f RMS %.2f s\n", body_names[b], apparent.maximum,
           sqrt(apparent.sum_squared / apparent.count), topocentric.maximum,
           sqrt(topocentric.sum_squared / topocentric.count), rise_set.maximum,
           sqrt(rise_set.sum_squared / rise_set.count));
    if (topocentric.maximum > PRV_SHARE_DEG || apparent.maximum > PRV_SHARE_DEG ||
        rise_set.maximum > 30) {
      fprintf(stderr, "%s exceeds the truncation share\n", body_names[b]);
      failed = true;
    }
    all_apparent.maximum = fmax(all_apparent.maximum, apparent.maximum);
    all_topocentric.maximum = fmax(all_topocentric.maximum, topocentric.maximum);
    all_rise_set.maximum = fmax(all_rise_set.maximum, rise_set.maximum);
  }
  printf("All bodies: apparent max %.6f, topocentric max %.6f degrees, rise/set max %.2f s\n",
         all_apparent.maximum, all_topocentric.maximum, all_rise_set.maximum);
  free(truncated.data);
  free(full.data);
  if (failed) {
    return 1;
  }
  puts("VSOP87D and Pluto truncation comparisons passed");
  return 0;
}
