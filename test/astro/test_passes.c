// The satellite pass search (src/c/astro/passes.c, DESIGN section 7.12) against Skyfield's
// EarthSatellite.find_events (tools/generate_satellite_reference.py, skyfield_passes_*.csv): the
// ISS and Hubble over 48 hours from their element epochs at Kitt Peak, Greenwich and Sydney.
//
// Checks: every reference pass whose peak is at least 0.5 degrees is found and its AOS and LOS
// agree within 2 s; no pass is found that the reference does not have (any peak); NEVER_RISES
// exactly where the reference says so (Hubble at Greenwich); the age-limit cut of the window; the
// result does not depend on the slice size; and a satellite above the horizon at the start gets
// its LOS. Both builds (full and ASTRO_LOW_MEMORY).
//
// Usage: test_passes [data-dir]
#include "../../src/c/astro/accuracy.h"
#include "../../src/c/astro/passes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SATELLITES 4
#define MAX_EVENTS 80
#define TOLERANCE_S 2.0
#define MIN_PEAK_DEG 0.5
// The top is flat: the time of the maximum is only as good as the elevation's curvature allows
// (the worst of the reference is 0.11 s; Skyfield's own culmination search is good to about 1 s).
#define PEAK_TOLERANCE_S 2.0
// Skyfield rotates TEME to the Earth with nutation and polar motion, the watch with GMST only
// (passes.h): up to 0.002 degrees of that, and the Earth model's own differences (WGS84 in
// Skyfield, a Meeus ellipsoid here) of the same order. The worst of the reference is 0.0008 degrees;
// 0.01 is the display's limit.
#define MAX_TOLERANCE_DEG 0.01

typedef struct {
  int norad;
  double epoch_jd, start_s, end_s;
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
  {"sydney", {-33.8688, 151.2093, 20.0}},
};

typedef struct {
  int norad, site;
  bool aos;
  bool never;
  double t_s;
  double peak;    // degrees; NAN when the reference has no culmination in the window
  double peak_t;  // its time (seconds), NAN likewise
} RefEvent;

typedef struct {
  bool aos;
  double t_s;
  double peak_t_s, max_deg;  // of a LOS: the pass's peak found with it
  bool peak_passed;
  double start_s;  // the search's start
  AstroPassKind kind;
} Found;

static RefEvent reference[400];
static int reference_count;
static Satellite satellites[MAX_SATELLITES];
static int satellite_count;
static double base_jd = NAN;
static double worst_peak_s, worst_max_deg;
static int peaks_compared, peaks_passed_seen;
static int failures;
static uint32_t total_evaluations, searches;

static double value(const char *line, const char *name) {
  char pattern[32];
  snprintf(pattern, sizeof pattern, " %s=", name);
  const char *at = strstr(line, pattern);
  return at ? atof(at + strlen(pattern)) : NAN;
}

static void check(int ok, const char *what) {
  if (!ok) {
    printf("FAIL: %s\n", what);
    failures++;
  }
}

static int site_index(const char *key) {
  for (unsigned i = 0; i < sizeof sites / sizeof sites[0]; ++i) {
    if (!strcmp(sites[i].key, key)) return (int)i;
  }
  return -1;
}

static bool load(const char *path) {
  FILE *file = fopen(path, "r");
  if (!file) {
    printf("FAIL: cannot open %s\n", path);
    return false;
  }
  char line[600];
  while (fgets(line, sizeof line, file)) {
    if (line[0] == '#') {
      if (!strncmp(line, "# base_jd_utc ", 14)) base_jd = atof(line + 14);
      if (!strncmp(line, "# elements ", 11) && satellite_count < MAX_SATELLITES) {
        Satellite *s = &satellites[satellite_count++];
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
        check(astro_sgp4_init(&s->elements, &s->state), "SGP4 accepts the elements");
      }
      if (!strncmp(line, "# window ", 9)) {
        for (int i = 0; i < satellite_count; ++i) {
          if (satellites[i].norad == atoi(line + 9)) {
            satellites[i].start_s = value(line, "start_s");
            satellites[i].end_s = value(line, "end_s");
          }
        }
      }
      continue;
    }
    int norad;
    char key[32], event[16];
    double t_s;
    int used = 0;
    if (sscanf(line, "%d,%31[^,],%15[^,],%lf,%n", &norad, key, event, &t_s, &used) < 4 || !used) {
      continue;  // the column header
    }
    // The tail is 'peak_deg,peak_t_s', both blank when the culmination is outside the window.
    const char *tail = line + used;
    const char *comma = strchr(tail, ',');
    int site = site_index(key);
    if (site < 0 || reference_count >= (int)(sizeof reference / sizeof reference[0])) {
      printf("FAIL: unknown site or too many rows: %s", line);
      failures++;
      continue;
    }
    reference[reference_count++] = (RefEvent){
      .norad = norad, .site = site, .aos = !strcmp(event, "aos"), .never = !strcmp(event, "never"),
      .t_s = t_s, .peak = comma && comma > tail ? atof(tail) : NAN,
      .peak_t = comma && comma[1] > ' ' ? atof(comma + 1) : NAN};
  }
  fclose(file);
  return true;
}

// Runs one search to its end in slices of `slice` evaluations; false if it does not end.
static bool run(AstroPassSearch *search, unsigned slice) {
  for (int i = 0; i < 100000; ++i) {
    if (astro_pass_step(search, slice)) {
      total_evaluations += astro_pass_evaluations(search);
      searches++;
      return true;
    }
  }
  return false;
}

static double age_limit(const Satellite *s) {
  return astro_satellite_age_limit_days(
      astro_satellite_perigee_km(s->elements.mean_motion, s->elements.eccentricity));
}

/* All events of the satellite at the site from `start_jd`, as the app sees them: a search from the
 * start, then a new one after each LOS, until nothing is left. `limit_days` cuts every window at
 * epoch + limit_days. Found events after `end_jd` are dropped (the reference ends there). */
static int collect(const Satellite *s, const AstroObserver *observer, double start_jd,
                   double limit_days, double end_jd, unsigned slice, Found *found,
                   AstroPassKind *first_kind, double *first_window) {
  int count = 0;
  double now = start_jd;
  for (int pass = 0; pass < 40; ++pass) {
    AstroPassSearch search;
    astro_pass_begin(&search, &s->state, &s->elements, limit_days, observer, now);
    if (!run(&search, slice)) {
      printf("FAIL: search did not finish\n");
      failures++;
      return count;
    }
    const AstroPass *result = astro_pass_result(&search);
    if (pass == 0) {
      *first_kind = result->kind;
      *first_window = result->window_days;
    }
    if (result->kind == ASTRO_PASS_NONE || result->kind == ASTRO_PASS_NEVER_RISES ||
        result->kind == ASTRO_PASS_FAILED) {
      if (result->kind == ASTRO_PASS_FAILED) {
        printf("FAIL: search failed\n");
        failures++;
      }
      break;
    }
    if (result->kind == ASTRO_PASS_NEXT && result->aos_jd_utc <= end_jd) {
      found[count++] = (Found){.aos = true, .t_s = (result->aos_jd_utc - base_jd) * 86400.0};
    }
    if (result->los_jd_utc <= end_jd) {
      found[count++] = (Found){
        .t_s = (result->los_jd_utc - base_jd) * 86400.0,
        .peak_t_s = (result->peak_jd_utc - base_jd) * 86400.0,
        .max_deg = result->max_elevation / ASTRO_DEG,
        .peak_passed = result->peak_passed,
        .start_s = (now - base_jd) * 86400.0,
        .kind = result->kind};
    }
    now = result->los_jd_utc + 1.0 / 86400.0;
    if (now >= end_jd || count >= MAX_EVENTS - 2) break;
  }
  return count;
}

/* The peak of a found pass against the reference's culmination (a LOS row carries them). A pass
 * under way at the search start whose peak the search calls passed must have its culmination
 * within the first seconds; any other must match the reference's time and maximum. */
static void check_peak(const Found *f, const RefEvent *r, const char *what) {
  if (f->aos || r->peak != r->peak) return;
  if (f->peak_passed) {
    peaks_passed_seen++;
    if (!(f->kind == ASTRO_PASS_ABOVE && r->peak_t - f->start_s < PEAK_TOLERANCE_S)) {
      printf("FAIL: %s: peak called passed at start %.1f, reference peak %.1f\n", what,
             f->start_s, r->peak_t);
      failures++;
    }
    return;
  }
  double dt = fabs(f->peak_t_s - r->peak_t), dm = fabs(f->max_deg - r->peak);
  peaks_compared++;
  worst_peak_s = fmax(worst_peak_s, dt);
  worst_max_deg = fmax(worst_max_deg, dm);
  if (dt > PEAK_TOLERANCE_S || dm > MAX_TOLERANCE_DEG) {
    printf("FAIL: %s: peak %.2f s / %.3f deg, reference %.2f s / %.3f deg\n", what, f->peak_t_s,
           f->max_deg, r->peak_t, r->peak);
    failures++;
  }
}

static const RefEvent *find_ref(int norad, int site, bool aos, double t_s) {
  for (int i = 0; i < reference_count; ++i) {
    const RefEvent *r = &reference[i];
    if (r->norad == norad && r->site == site && !r->never && r->aos == aos &&
        fabs(r->t_s - t_s) <= TOLERANCE_S) {
      return r;
    }
  }
  return NULL;
}

int main(int argc, char **argv) {
  char path[512];
  snprintf(path, sizeof path, "%s/skyfield_passes_2026-12-12.csv", argc > 1 ? argv[1] : "data/satellites");
  if (!load(path)) return EXIT_FAILURE;
  check(satellite_count == 2, "two satellites in the reference");
  int compared = 0, optional = 0, never_rows = 0;
  double worst_s = 0;
  for (int si = 0; si < satellite_count; ++si) {
    const Satellite *sat = &satellites[si];
    double start_jd = base_jd + sat->start_s / 86400.0, end_jd = base_jd + sat->end_s / 86400.0;
    double limit_days = (sat->end_s - (sat->epoch_jd - base_jd) * 86400.0) / 86400.0;
    for (unsigned xi = 0; xi < sizeof sites / sizeof sites[0]; ++xi) {
      bool expect_never = false;
      for (int i = 0; i < reference_count; ++i) {
        if (reference[i].norad == sat->norad && reference[i].site == (int)xi) {
          if (reference[i].never) expect_never = true;
        }
      }
      never_rows += expect_never;
      for (unsigned slice = 1; slice <= 1000; slice *= 7) {
        Found found[MAX_EVENTS];
        AstroPassKind kind = ASTRO_PASS_FAILED;
        double window_days = 0;
        int count = collect(sat, &sites[xi].observer, start_jd, limit_days, end_jd, slice,
                            found, &kind, &window_days);
        char what[128];
        snprintf(what, sizeof what, "%d at %s (slice %u)", sat->norad, sites[xi].key, slice);
        if (expect_never) {
          check(kind == ASTRO_PASS_NEVER_RISES && count == 0, "NEVER_RISES where expected");
          continue;
        }
        check(kind != ASTRO_PASS_NEVER_RISES, "not NEVER_RISES where the reference has passes");
        if (slice == 1) check(fabs(window_days - 2.0) < 1e-6, "window is 48 h");
        for (int i = 0; i < count; ++i) {  // nothing the reference does not have
          const RefEvent *r = find_ref(sat->norad, (int)xi, found[i].aos, found[i].t_s);
          if (!r) {
            printf("FAIL: %s: extra %s at t=%.1f\n", what, found[i].aos ? "AOS" : "LOS", found[i].t_s);
            failures++;
          } else {
            worst_s = fmax(worst_s, fabs(r->t_s - found[i].t_s));
            check_peak(&found[i], r, what);
          }
        }
        for (int i = 0; i < reference_count; ++i) {  // every pass of at least 0.5 degrees
          const RefEvent *r = &reference[i];
          if (r->norad != sat->norad || r->site != (int)xi || r->never) continue;
          bool found_it = false;
          for (int j = 0; j < count; ++j) {
            found_it |= found[j].aos == r->aos && fabs(found[j].t_s - r->t_s) <= TOLERANCE_S;
          }
          if (r->peak == r->peak && r->peak < MIN_PEAK_DEG) {
            if (slice == 1) optional += !found_it;
            continue;  // may be missed (DESIGN section 7.12)
          }
          if (slice == 1) ++compared;
          if (!found_it) {
            printf("FAIL: %s: missed %s at t=%.1f (peak %.2f)\n", what, r->aos ? "AOS" : "LOS",
                   r->t_s, r->peak);
            failures++;
          }
        }
      }
    }
  }
  check(peaks_compared >= 40 && peaks_passed_seen <= 4, "enough peaks compared");
  check(never_rows == 1, "exactly one NEVER_RISES row (Hubble at Greenwich)");

  // The age-limit cut: the ISS at Kitt Peak with a limit of 1 day after the epoch finds only the
  // passes inside that day, and reports the window it searched.
  {
    const Satellite *sat = &satellites[0];
    double start_jd = sat->epoch_jd;
    AstroPassSearch search;
    astro_pass_begin(&search, &sat->state, &sat->elements, 1.0, &sites[0].observer, start_jd);
    check(run(&search, 50), "cut search ends");
    const AstroPass *result = astro_pass_result(&search);
    check(result->kind == ASTRO_PASS_NEXT && fabs(result->window_days - 1.0) < 1e-9,
          "cut window is 1 day");
    // From 10 minutes before the cut with no pass left: NONE, with the short window.
    astro_pass_begin(&search, &sat->state, &sat->elements, 1.0, &sites[0].observer,
                     sat->epoch_jd + 1.0 - 10.0 / 1440.0);
    check(run(&search, 50), "short search ends");
    result = astro_pass_result(&search);
    check(result->kind == ASTRO_PASS_NONE && fabs(result->window_days - 10.0 / 1440.0) < 1e-9,
          "ten minute window, no pass");
    // Past the cut: no window at all.
    astro_pass_begin(&search, &sat->state, &sat->elements, 1.0, &sites[0].observer,
                     sat->epoch_jd + 1.5);
    check(run(&search, 50), "empty window ends");
    result = astro_pass_result(&search);
    check(result->kind == ASTRO_PASS_NONE && result->window_days == 0, "past the cut: empty window");
    // The real limit of the ISS cuts a search that starts 3 days after the epoch to 0.2 days.
    double limit = age_limit(sat);
    astro_pass_begin(&search, &sat->state, &sat->elements, limit, &sites[0].observer,
                     sat->epoch_jd + limit - 0.2);
    run(&search, 50);
    check(fabs(astro_pass_result(&search)->window_days - 0.2) < 1e-9, "age limit cuts the window");
    // Elements newer than now (negative age): the cut is at epoch + limit, not before.
    astro_pass_begin(&search, &sat->state, &sat->elements, 3.0, &sites[0].observer,
                     sat->epoch_jd - 1.0);
    run(&search, 50);
    check(fabs(astro_pass_result(&search)->window_days - 2.0) < 1e-9, "negative age: full window");
  }

  // Above the horizon at the start: the LOS of the pass under way, and no AOS.
  {
    const Satellite *sat = &satellites[0];
    const RefEvent *aos = NULL, *los = NULL;
    for (int i = 0; i < reference_count; ++i) {
      if (reference[i].norad == sat->norad && reference[i].site == 0 && reference[i].aos && !aos &&
          reference[i].peak > 10) {
        aos = &reference[i];
        for (int j = i + 1; j < reference_count; ++j) if (!reference[j].aos) { los = &reference[j]; break; }
      }
    }
    if (aos && los) {
      AstroPassSearch search;
      double middle = base_jd + 0.5 * (aos->t_s + los->t_s) / 86400.0;
      astro_pass_begin(&search, &sat->state, &sat->elements, 3.0, &sites[0].observer, middle);
      check(run(&search, 10), "above search ends");
      const AstroPass *result = astro_pass_result(&search);
      check(result->kind == ASTRO_PASS_ABOVE, "above the horizon at the start");
      check(fabs((result->los_jd_utc - base_jd) * 86400.0 - los->t_s) <= TOLERANCE_S,
            "LOS of the pass under way");
      // The peak is ahead from the middle of the rising half: found, as the reference has it.
      double rising = base_jd + 0.5 * (aos->t_s + aos->peak_t) / 86400.0;
      astro_pass_begin(&search, &sat->state, &sat->elements, 3.0, &sites[0].observer, rising);
      check(run(&search, 10), "rising search ends");
      result = astro_pass_result(&search);
      check(result->kind == ASTRO_PASS_ABOVE && !result->peak_passed, "peak ahead while rising");
      check(fabs((result->peak_jd_utc - base_jd) * 86400.0 - aos->peak_t) <= PEAK_TOLERANCE_S &&
            fabs(result->max_elevation / ASTRO_DEG - aos->peak) <= MAX_TOLERANCE_DEG,
            "peak of a pass under way, rising");
      // After the peak: descending, the peak is behind and no maximum is reported.
      for (double after = 3.0; after <= 60.0; after *= 4.0) {
        astro_pass_begin(&search, &sat->state, &sat->elements, 3.0, &sites[0].observer,
                         base_jd + (aos->peak_t + after) / 86400.0);
        check(run(&search, 10), "descending search ends");
        result = astro_pass_result(&search);
        check(result->kind == ASTRO_PASS_ABOVE && result->peak_passed, "peak behind while descending");
      }
      // Just before the peak (1 s of margin is inside the flat top): still ahead.
      astro_pass_begin(&search, &sat->state, &sat->elements, 3.0, &sites[0].observer,
                       base_jd + (aos->peak_t - 30.0) / 86400.0);
      run(&search, 10);
      result = astro_pass_result(&search);
      check(!result->peak_passed && fabs((result->peak_jd_utc - base_jd) * 86400.0 - aos->peak_t) <=
            PEAK_TOLERANCE_S, "peak 30 s ahead");
    } else {
      check(0, "a reference pass to start in");
    }
  }

  // The latitude limit: retrograde and polar orbits, and the ISS and Hubble apogees.
  check(astro_pass_latitude_limit(98.7 * ASTRO_DEG, 7200.0, 0.0) > 81.0 * ASTRO_DEG +
        acos(6378.14 / 7200.0), "retrograde orbit uses the supplement");
  check(astro_pass_latitude_limit(28.47 * ASTRO_DEG, 6900.0, 51.4778 * ASTRO_DEG) <
        51.4778 * ASTRO_DEG, "Hubble cannot reach Greenwich");
  check(astro_pass_latitude_limit(51.63 * ASTRO_DEG, 6800.0, 51.4778 * ASTRO_DEG) >
        51.4778 * ASTRO_DEG, "the ISS reaches Greenwich");

  // Geosynchronous orbits (DESIGN section 7.12): GOES 18 (NORAD 51850), CelesTrak OMM of
  // 2026-12-19 (test/astro/data/satellites), at 137 degrees west.
  {
    AstroSatElements goes = {
      .epoch_jd_utc = 2461393.19585166, .bstar = 0,
      .inclination = 0.081 * ASTRO_DEG, .raan = 95.4304 * ASTRO_DEG,
      .eccentricity = 4.66e-5, .arg_perigee = 200.188 * ASTRO_DEG,
      .mean_anomaly = 265.2195 * ASTRO_DEG, .mean_motion = 1.00272185 * 2.0 * ASTRO_PI / 1440.0,
    };
    AstroSgp4State state;
    check(astro_sgp4_init(&goes, &state) && state.deep, "GOES 18 is a deep-space orbit");
    check(astro_sat_is_geosynchronous(&goes), "GOES 18 is geosynchronous");
    AstroSatElements gps = goes;
    gps.mean_motion = 2.00563 * 2.0 * ASTRO_PI / 1440.0;
    check(!astro_sat_is_geosynchronous(&gps), "a 12 h orbit is not geosynchronous");
    gps.mean_motion = 1.0 * 2.0 * ASTRO_PI / 1440.0;
    gps.eccentricity = 0.1;
    check(!astro_sat_is_geosynchronous(&gps), "e 0.1 is not geosynchronous");
    gps.eccentricity = 0.7;
    gps.mean_motion = 2.0 * 2.0 * ASTRO_PI / 1440.0;
    check(!astro_sat_is_geosynchronous(&gps), "a Molniya orbit is not geosynchronous");
    double limit = astro_satellite_deep_age_limit_days(
        astro_satellite_perigee_km(goes.mean_motion, goes.eccentricity));
    check(fabs(limit - ASTRO_SAT_DEEP_AGE_CAP_DAYS) < 1e-12, "the age limit is the 14 day cap");
    double start = goes.epoch_jd_utc + 1.0;
    const AstroObserver kitt_peak = sites[0].observer, greenwich = sites[1].observer;
    for (unsigned slice = 1; slice <= 1000; slice *= 7) {
      AstroPassSearch search;
      astro_pass_begin(&search, &state, &goes, limit, &kitt_peak, start);
      check(run(&search, slice), "GEO search at Kitt Peak ends");
      check(astro_pass_result(&search)->kind == ASTRO_PASS_GEOSYNCHRONOUS &&
            astro_pass_evaluations(&search) == ASTRO_PASS_GEO_SAMPLES,
            "GOES 18 from Kitt Peak: geosynchronous, 24 evaluations");
      // Below the horizon all day, from a latitude inside the latitude limit.
      astro_pass_begin(&search, &state, &goes, limit, &greenwich, start);
      check(run(&search, slice), "GEO search at Greenwich ends");
      check(astro_pass_result(&search)->kind == ASTRO_PASS_NEVER_RISES &&
            astro_pass_evaluations(&search) == ASTRO_PASS_GEO_SAMPLES,
            "GOES 18 from Greenwich: never rises, by the sampling");
    }
    // Beyond the latitude limit (81.3 degrees plus the inclination): no sampling at all.
    AstroObserver pole = {89.0, 0.0, 0.0};
    AstroPassSearch search;
    astro_pass_begin(&search, &state, &goes, limit, &pole, start);
    check(astro_pass_result(&search)->kind == ASTRO_PASS_NONE ||
          run(&search, 1), "pole search runs");
    check(astro_pass_result(&search)->kind == ASTRO_PASS_NEVER_RISES &&
          astro_pass_evaluations(&search) == 0, "GOES 18 from 89 degrees north: the latitude limit");

    // An inclined geosynchronous orbit (10 degrees) seen near the horizon crosses it: a normal
    // search with a real AOS and LOS. The sites are found by scanning latitudes and longitudes:
    // the band where the samples straddle the horizon is a few degrees wide.
    AstroSatElements inclined = goes;
    inclined.inclination = 10.0 * ASTRO_DEG;
    AstroSgp4State inclined_state;
    check(astro_sgp4_init(&inclined, &inclined_state), "inclined GEO elements");
    int crossing = 0;
    for (int cell = 0; cell < 4 * 360; ++cell) {
      double lon = -180.0 + (cell % 360), lat = 0.0;
      switch (cell / 360) {
        case 1: lat = 20.0; break;
        case 2: lat = -20.0; break;
        case 3: lat = 40.0; break;
        default: break;
      }
      AstroObserver site = {lat, lon, 0.0};
      astro_pass_begin(&search, &inclined_state, &inclined, limit, &site, start);
      check(run(&search, 100), "inclined GEO search ends");
      const AstroPass *result = astro_pass_result(&search);
      if (result->kind != ASTRO_PASS_NEXT && result->kind != ASTRO_PASS_ABOVE) {
        // Grazing the horizon within 0.5 degrees can end as NONE; nothing may fail.
        // A satellite that grazes the horizon from above all day without dipping below it is not
        // GEOSYNCHRONOUS (a sample is inside the margin) and has no LOS: the scan gives up
        // after the window and MAX_PASS_S (about 3265 evaluations), which is FAILED (no footer).
        check(result->kind != ASTRO_PASS_FAILED || astro_pass_evaluations(&search) > 3000,
              "an inclined GEO search does not fail early");
        continue;
      }
      crossing++;
      check(astro_pass_evaluations(&search) > ASTRO_PASS_GEO_SAMPLES, "the normal search follows");
      double after_los = result->los_jd_utc - start;
      check(after_los > 0 && after_los < 1.0, "LOS within a day");
      AstroPass first = *result;
      // Slices of one evaluation give the same pass.
      astro_pass_begin(&search, &inclined_state, &inclined, limit, &site, start);
      check(run(&search, 1), "slice 1 search ends");
      check(astro_pass_result(&search)->kind == first.kind &&
            fabs(astro_pass_result(&search)->los_jd_utc - first.los_jd_utc) < 1e-12 &&
            fabs(astro_pass_result(&search)->aos_jd_utc - first.aos_jd_utc) < 1e-12,
            "the GEO phase is resumable: slice 1 gives the same pass");
      // The crossing is real: 30 s after the AOS it is above, just before the LOS too, and
      // 30 s after the LOS it is below.
      if (first.kind == ASTRO_PASS_NEXT) {
        double mid = 0.5 * (first.aos_jd_utc + first.los_jd_utc);
        astro_pass_begin(&search, &inclined_state, &inclined, limit, &site, mid);
        check(run(&search, 100) && astro_pass_result(&search)->kind == ASTRO_PASS_ABOVE &&
              fabs(astro_pass_result(&search)->los_jd_utc - first.los_jd_utc) < 2.0 / 86400.0,
              "above the horizon between the AOS and the LOS");
        astro_pass_begin(&search, &inclined_state, &inclined, limit, &site,
                         first.los_jd_utc + 30.0 / 86400.0);
        check(run(&search, 100) && astro_pass_result(&search)->kind != ASTRO_PASS_ABOVE,
              "below the horizon after the LOS");
      }
    }
    check(crossing >= 6, "an inclined geosynchronous orbit crosses the horizon from some sites");
  }

  printf("passes: %d reference events of at least %.1f deg found (%d weaker ones missed), "
         "worst time difference %.2f s, %u searches with %.0f evaluations on average\n",
         compared, MIN_PEAK_DEG, optional, worst_s, searches,
         searches ? (double)total_evaluations / searches : 0.0);
  printf("passes: %d peaks compared, worst %.2f s and %.4f deg; %d passed-peak starts\n",
         peaks_compared, worst_peak_s, worst_max_deg, peaks_passed_seen);
  if (failures) return EXIT_FAILURE;
  puts("test_passes passed");
  return EXIT_SUCCESS;
}
