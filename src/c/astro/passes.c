// Satellite next-pass search (DESIGN section 7.12). See passes.h for the sources and the model.
#include "passes.h"

#if defined(ASTRO_SATELLITES)

#define EQUATORIAL_RADIUS_KM ASTRO_EARTH_RADIUS_KM  // Meeus chapter 11, as astro.c
#define POLAR_RATIO 0.99664719                      // b / a, as astro.c
#define MU_KM3_S2 398600.8                          // WGS-72, as sgp4.c
#define SCAN_STEP_S 60.0           // near the horizon: a pass peaking at 0.5 degrees lasts about this
#define FAR_STEP_S_PER_DEG 4.0     // far below the horizon: 4 s per degree of depth
#define SIN_FAR_DEPTH 0.2588190451  // sin(15 degrees): the step is 60 s from here up
#define MAX_STEP_S 600.0
// A sample that is a local maximum above this sine of elevation (-2 degrees) is refined: the
// true peak between samples may be above the horizon.
#define PEAK_CANDIDATE_SIN (-0.0348994967)
#define PEAK_ITERATIONS 5          // golden-section steps after the first two points
#define GOLDEN 0.6180339887498949
#define TOP_RESOLUTION_S 0.1       // the golden section for the pass maximum ends at this bracket
#define TOP_AT_START_S 2.0         // an ABOVE maximum this close to the start is behind us
#define RESOLUTION_S 1.0           // crossings are bisected to a bracket of at most this
#define MAX_PASS_S 21600.0         // a pass lasts well under this; beyond it the search gives up

/* The sine of the geometric elevation at `t_s` seconds after the start; false if SGP4 fails. */
static bool prv_sin_elevation(AstroPassSearch *search, double t_s, double *sine) {
  double r[3], v[3];
  if (astro_sgp4_propagate(search->sgp4, search->epoch_minutes + t_s / 60.0, r, v)) return false;
  search->evaluations++;
  double sin_g, cos_g;
  astro_sincos(astro_gmst(search->start_jd_utc + t_s / 86400.0), &sin_g, &cos_g);
  // TEME to Earth-fixed: a rotation about the Z axis by GMST (Vallado, AIAA 2006-6753).
  double d0 = cos_g * r[0] + sin_g * r[1] - search->observer_km[0];
  double d1 = -sin_g * r[0] + cos_g * r[1] - search->observer_km[1];
  double d2 = r[2] - search->observer_km[2];
  double range = astro_sqrt(d0 * d0 + d1 * d1 + d2 * d2);
  if (!(range > 0)) return false;
  *sine = (d0 * search->up[0] + d1 * search->up[1] + d2 * search->up[2]) / range;
  return true;
}

double astro_pass_latitude_limit(double inclination, double apogee_km, double latitude) {
  double i = inclination > ASTRO_PI / 2 ? ASTRO_PI - inclination : inclination;
  double sin_phi, cos_phi;
  astro_sincos(latitude, &sin_phi, &cos_phi);
  double polar = POLAR_RATIO * sin_phi;
  double support = EQUATORIAL_RADIUS_KM * astro_sqrt(cos_phi * cos_phi + polar * polar);
  if (!(apogee_km > support)) return -1.0;  // below the surface: nothing is ever above it
  return i + astro_acos(support / apogee_km) + ASTRO_PASS_LATITUDE_MARGIN;
}

static void prv_done(AstroPassSearch *search, AstroPassKind kind) {
  search->result.kind = kind;
  search->phase = ASTRO_PASS_PHASE_DONE;
}

void astro_pass_begin(AstroPassSearch *search, const AstroSgp4State *sgp4,
                      const AstroSatElements *elements, double age_limit_days,
                      const AstroObserver *observer, double start_jd_utc) {
  *search = (AstroPassSearch){.sgp4 = sgp4, .start_jd_utc = start_jd_utc};
  double end_s = (elements->epoch_jd_utc + age_limit_days - start_jd_utc) * 86400.0;
  double window_s = ASTRO_PASS_WINDOW_DAYS * 86400.0;
  search->window_s = end_s < window_s ? (end_s > 0 ? end_s : 0) : window_s;
  search->result.window_days = search->window_s / 86400.0;
  search->epoch_minutes = (start_jd_utc - elements->epoch_jd_utc) * 1440.0;

  double phi = observer->latitude_deg * ASTRO_DEG, lambda = observer->longitude_deg * ASTRO_DEG;
  double sin_phi, cos_phi, sin_l, cos_l, sin_u, cos_u;
  astro_sincos(phi, &sin_phi, &cos_phi);
  astro_sincos(lambda, &sin_l, &cos_l);
  // Meeus chapter 11: rho sin(phi') and rho cos(phi') for the height above the ellipsoid.
  double u = astro_atan2(POLAR_RATIO * sin_phi, cos_phi);
  astro_sincos(u, &sin_u, &cos_u);
  double height = observer->elevation_m / (EQUATORIAL_RADIUS_KM * 1000.0);
  double rho_sin = POLAR_RATIO * sin_u + height * sin_phi;
  double rho_cos = cos_u + height * cos_phi;
  search->observer_km[0] = EQUATORIAL_RADIUS_KM * rho_cos * cos_l;
  search->observer_km[1] = EQUATORIAL_RADIUS_KM * rho_cos * sin_l;
  search->observer_km[2] = EQUATORIAL_RADIUS_KM * rho_sin;
  search->up[0] = cos_phi * cos_l;
  search->up[1] = cos_phi * sin_l;
  search->up[2] = sin_phi;

  // Never rises: the apogee radius from the mean motion (Kozai, within 0.1% in a, far inside the
  // margin) with a = (mu / n^2)^(1/3), written with exp and log (astro_math.h has no cube root).
  double n_rad_s = elements->mean_motion / 60.0;
  double a_km = astro_exp(astro_log(MU_KM3_S2 / (n_rad_s * n_rad_s)) / 3.0);
  double limit = astro_pass_latitude_limit(elements->inclination,
                                           a_km * (1.0 + elements->eccentricity), phi);
  search->result.kind = ASTRO_PASS_NONE;
  search->phase = astro_sat_is_geosynchronous(elements) ? ASTRO_PASS_PHASE_GEO :
                                                          ASTRO_PASS_PHASE_START;
  search->geo_above = true;
  search->geo_below = true;
  if (astro_fabs(phi) > limit) prv_done(search, ASTRO_PASS_NEVER_RISES);
}

// The step after a sample below the horizon: 60 s, and longer far below it.
static double prv_scan_step(double sine) {
  if (sine >= -SIN_FAR_DEPTH) return SCAN_STEP_S;
  double step = FAR_STEP_S_PER_DEG * astro_asin(astro_fmin(1.0, -sine)) / ASTRO_DEG;
  return astro_fmax(SCAN_STEP_S, astro_fmin(MAX_STEP_S, step));
}

// Starts bisecting [lo, hi] for the AOS (below at lo, above at hi) or the LOS (the reverse).
static void prv_start_bisect(AstroPassSearch *search, double lo, double hi, bool los) {
  search->t_lo = lo;
  search->t_hi = hi;
  search->phase = los ? ASTRO_PASS_PHASE_LOS_BISECT : ASTRO_PASS_PHASE_AOS_BISECT;
}

// Starts the golden section on [lo, hi].
static void prv_start_golden(AstroPassSearch *search, double lo, double hi) {
  search->t_lo = lo;
  search->t_hi = hi;
  search->t_c = hi - GOLDEN * (hi - lo);
  search->t_d = lo + GOLDEN * (hi - lo);
  search->iterations = 0;
}

// One evaluation, or a failed search (SGP4 refused the time).
static bool prv_sample(AstroPassSearch *search, double t_s, double *sine) {
  if (prv_sin_elevation(search, t_s, sine)) return true;
  prv_done(search, ASTRO_PASS_FAILED);
  return false;
}

/* One sample of the geosynchronous phase. After the last: every sample above +0.5 degrees is
 * GEOSYNCHRONOUS, every sample below -0.5 degrees is NEVER_RISES, anything else (the orbit crosses
 * the horizon, or grazes it) goes on to the normal search. */
static void prv_geo(AstroPassSearch *search) {
  double sine;
  double t = search->geo_samples * (ASTRO_PASS_GEO_PERIOD_S / ASTRO_PASS_GEO_SAMPLES);
  if (!prv_sample(search, t, &sine)) return;
  if (!(sine > ASTRO_PASS_GEO_MARGIN_SIN)) search->geo_above = false;
  if (!(sine < -ASTRO_PASS_GEO_MARGIN_SIN)) search->geo_below = false;
  if (++search->geo_samples < ASTRO_PASS_GEO_SAMPLES) return;
  if (search->geo_above) prv_done(search, ASTRO_PASS_GEOSYNCHRONOUS);
  else if (search->geo_below) prv_done(search, ASTRO_PASS_NEVER_RISES);
  else search->phase = ASTRO_PASS_PHASE_START;
}

static void prv_start(AstroPassSearch *search) {
  double sine;
  if (!prv_sample(search, 0.0, &sine)) return;
  search->t_prev = 0;
  search->s_prev = sine;
  if (sine > 0) {
    search->result.kind = ASTRO_PASS_ABOVE;
    search->phase = ASTRO_PASS_PHASE_LOS_SCAN;
  } else {
    search->phase = ASTRO_PASS_PHASE_SCAN;
  }
}

// A sample at `t` above the horizon after one below: the AOS lies between them.
static void prv_rising(AstroPassSearch *search, double t, double sine) {
  search->result.kind = ASTRO_PASS_NEXT;
  prv_start_bisect(search, search->t_prev, t, false);
  search->t_prev = t;  // the LOS scan continues from this sample, above the horizon
  search->s_prev = sine;
  search->have_pp = false;
}

// One more sample of the scan, which runs below the horizon.
static void prv_scan(AstroPassSearch *search) {
  if (search->t_prev >= search->window_s) {
    prv_done(search, ASTRO_PASS_NONE);
    return;
  }
  double t = search->t_prev + prv_scan_step(search->s_prev), sine;
  if (t > search->window_s) t = search->window_s;
  if (!prv_sample(search, t, &sine)) return;
  if (sine > 0) {
    prv_rising(search, t, sine);
    return;
  }
  // A local maximum near the horizon: the peak between the samples on either side of it may be
  // above the horizon although none of them is.
  bool candidate = search->have_pp && search->s_prev >= search->s_pp && search->s_prev >= sine &&
                   search->s_prev > PEAK_CANDIDATE_SIN;
  if (candidate) {
    prv_start_golden(search, search->t_pp, t);
    search->phase = ASTRO_PASS_PHASE_PEAK;
  }
  search->t_pp = search->t_prev;
  search->s_pp = search->s_prev;
  search->have_pp = true;
  search->t_prev = t;
  search->s_prev = sine;
}

/* One evaluation of a golden-section search for the maximum on [t_lo, t_hi] (the first two calls
 * place the points, later ones narrow the interval first). The point tried goes to `time` and its
 * sine to `sine`; false if SGP4 failed. Elevation is unimodal over a pass, and over the stretch below the horizon the peak
 * search scans. */
static bool prv_golden(AstroPassSearch *search, double *time, double *sine) {
  double *t_new = &search->t_c, *s_new = &search->s_c;
  if (search->iterations == 1) {
    t_new = &search->t_d;
    s_new = &search->s_d;
  } else if (search->iterations > 1) {
    if (search->s_c > search->s_d) {
      search->t_hi = search->t_d;
      search->t_d = search->t_c;
      search->s_d = search->s_c;
      search->t_c = search->t_hi - GOLDEN * (search->t_hi - search->t_lo);
    } else {
      search->t_lo = search->t_c;
      search->t_c = search->t_d;
      search->s_c = search->s_d;
      search->t_d = search->t_lo + GOLDEN * (search->t_hi - search->t_lo);
      t_new = &search->t_d;
      s_new = &search->s_d;
    }
  }
  if (!prv_sample(search, *t_new, s_new)) return false;
  search->iterations++;
  *time = *t_new;
  *sine = *s_new;
  return true;
}

/* The peak search of a scan: the ends and every point tried so far are below the horizon. A point
 * above it ends the search: that pass stepped between samples. */
static void prv_peak(AstroPassSearch *search) {
  if (search->iterations > PEAK_ITERATIONS + 1) {
    search->phase = ASTRO_PASS_PHASE_SCAN;  // the peak stays below the horizon
    return;
  }
  double t_new, sine;
  if (!prv_golden(search, &t_new, &sine)) return;
  if (sine > 0) {
    search->result.kind = ASTRO_PASS_NEXT;
    search->have_los_bracket = true;
    search->t_los_lo = t_new;
    search->t_los_hi = search->t_hi;
    prv_start_bisect(search, search->t_lo, t_new, false);
  }
}

// One bisection sample; the finished bracket's middle goes to `time`, and true is returned.
static bool prv_bisect(AstroPassSearch *search, bool los, double *time) {
  if (search->t_hi - search->t_lo <= RESOLUTION_S) {
    *time = 0.5 * (search->t_lo + search->t_hi);
    return true;
  }
  double mid = 0.5 * (search->t_lo + search->t_hi), sine;
  if (!prv_sample(search, mid, &sine)) return false;
  if ((sine > 0) == los) search->t_lo = mid;
  else search->t_hi = mid;
  return false;
}

// One sample of the search for the LOS, from a sample above the horizon.
static void prv_los_scan(AstroPassSearch *search) {
  double t = search->t_prev + SCAN_STEP_S, sine;
  if (t > search->window_s + MAX_PASS_S) {
    prv_done(search, ASTRO_PASS_FAILED);
    return;
  }
  if (!prv_sample(search, t, &sine)) return;
  if (sine > 0) {
    search->t_prev = t;
    search->s_prev = sine;
  } else {
    prv_start_bisect(search, search->t_prev, t, true);
  }
}

/* The maximum of the pass, from the golden section on [AOS or start, LOS], to TOP_RESOLUTION_S.
 * The result is the higher of the last two points. An ABOVE pass whose maximum is at the start is
 * already descending: its peak is behind (no peak, no maximum). */
static void prv_top(AstroPassSearch *search) {
  if (search->iterations >= 2 && search->t_hi - search->t_lo <= TOP_RESOLUTION_S) {
    bool c_higher = search->s_c > search->s_d;
    double t = c_higher ? search->t_c : search->t_d;
    double sine = c_higher ? search->s_c : search->s_d;
    search->result.peak_jd_utc = search->start_jd_utc + t / 86400.0;
    search->result.max_elevation = astro_asin(astro_fmin(1.0, sine));
    search->result.peak_passed = search->result.kind == ASTRO_PASS_ABOVE && t <= TOP_AT_START_S;
    search->phase = ASTRO_PASS_PHASE_DONE;
    return;
  }
  double time, sine;
  prv_golden(search, &time, &sine);
}

static void prv_advance(AstroPassSearch *search) {
  double time;
  switch ((AstroPassPhase)search->phase) {
    case ASTRO_PASS_PHASE_GEO: prv_geo(search); break;
    case ASTRO_PASS_PHASE_START: prv_start(search); break;
    case ASTRO_PASS_PHASE_SCAN: prv_scan(search); break;
    case ASTRO_PASS_PHASE_PEAK: prv_peak(search); break;
    case ASTRO_PASS_PHASE_AOS_BISECT:
      if (prv_bisect(search, false, &time)) {
        search->result.aos_jd_utc = search->start_jd_utc + time / 86400.0;
        if (search->have_los_bracket) {
          prv_start_bisect(search, search->t_los_lo, search->t_los_hi, true);
        } else {
          search->phase = ASTRO_PASS_PHASE_LOS_SCAN;
        }
      }
      break;
    case ASTRO_PASS_PHASE_LOS_SCAN: prv_los_scan(search); break;
    case ASTRO_PASS_PHASE_LOS_BISECT:
      if (prv_bisect(search, true, &time)) {
        search->result.los_jd_utc = search->start_jd_utc + time / 86400.0;
        double from = search->result.kind == ASTRO_PASS_ABOVE ? 0.0 :
                      (search->result.aos_jd_utc - search->start_jd_utc) * 86400.0;
        prv_start_golden(search, from, time);
        search->phase = ASTRO_PASS_PHASE_TOP;
      }
      break;
    case ASTRO_PASS_PHASE_TOP: prv_top(search); break;
    case ASTRO_PASS_PHASE_DONE: break;
  }
}

bool astro_pass_step(AstroPassSearch *search, unsigned max_evaluations) {
  uint32_t limit = search->evaluations + (max_evaluations ? max_evaluations : 1);
  while (search->phase != ASTRO_PASS_PHASE_DONE && search->evaluations < limit) {
    prv_advance(search);
  }
  return search->phase == ASTRO_PASS_PHASE_DONE;
}

const AstroPass *astro_pass_result(const AstroPassSearch *search) {
  return &search->result;
}

uint32_t astro_pass_evaluations(const AstroPassSearch *search) {
  return search->evaluations;
}

#endif
