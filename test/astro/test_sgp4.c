// SGP4 near-Earth propagator: Vallado's verification vectors (data/SGP4-VER.TLE and
// data/tcppver.out), error codes, the deep-space span limit, TEME to topocentric
// alt/az against a direct ECEF/ENU computation, and a --sweep mode for
// test_sgp4_sweep.py (random elements against the python sgp4 package).
//
// Usage: test_sgp4 [data-dir]        verification suite
//        test_sgp4 --sweep           read "e i raan argp M n bstar t" lines (rad, rad/min)
//                                    on stdin, print "code x y z vx vy vz"
#include "../../src/c/astro/astro.h"
#include "../../src/c/astro/sgp4.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Tolerances (the observed maxima are printed and are well inside these).
#define POSITION_TOLERANCE_KM 5e-8  // 0.05 mm (the brief allows up to 1 mm)
#define VELOCITY_TOLERANCE_KM_S 5e-9
#define SKY_TOLERANCE_DEG 0.01
#define DEEP_SPAN_MIN 1.0e5  // DS_MAX_SPAN_MIN in sgp4.c

static int failures;

static void check(int ok, const char *what) {
  if (!ok) {
    printf("FAIL: %s\n", what);
    failures++;
  }
}

#define MAX_CASES 40
#define MAX_ROWS 1200

typedef struct {
  double t, r[3], v[3];
} Row;

typedef struct {
  int satnum;
  char line1[256], line2[256];
  double start, stop, step;
  AstroSatElements elements;
  double rev_per_day;
  int rows;
  Row data[MAX_ROWS];
} Case;

static Case cases[MAX_CASES + 1];

static double field(const char *line, int from, int to) {
  char buffer[32];
  int n = to - from;
  memcpy(buffer, line + from, (size_t)n);
  buffer[n] = 0;
  return atof(buffer);
}

// Julian date of a calendar date at 0h (Meeus, chapter 7).
static double julian_date(int year, int month, int day) {
  if (month <= 2) {
    year--;
    month += 12;
  }
  int a = year / 100;
  int b = 2 - a + a / 4;
  return floor(365.25 * (year + 4716)) + floor(30.6001 * (month + 1)) + day + b - 1524.5;
}

// Test-only TLE parser (fixed columns, Vallado's twoline2rv): the watch never parses TLEs.
static void parse_tle(Case *c) {
  const char *l1 = c->line1, *l2 = c->line2;
  c->satnum = atoi((char[]){l1[2], l1[3], l1[4], l1[5], l1[6], 0});
  int year = (int)field(l1, 18, 20);
  year += year < 57 ? 2000 : 1900;
  c->elements.epoch_jd_utc = julian_date(year, 1, 1) + field(l1, 20, 32) - 1.0;
  // BSTAR: " 28098-4" is 0.28098e-4.
  double mantissa = field(l1, 54, 59) / 100000.0;
  int exponent = atoi(l1 + 59);
  c->elements.bstar = (l1[53] == '-' ? -mantissa : mantissa) * pow(10.0, exponent);
  const double deg = ASTRO_PI / 180.0;
  c->elements.inclination = field(l2, 8, 16) * deg;
  c->elements.raan = field(l2, 17, 25) * deg;
  c->elements.eccentricity = field(l2, 26, 33) / 1e7;
  c->elements.arg_perigee = field(l2, 34, 42) * deg;
  c->elements.mean_anomaly = field(l2, 43, 51) * deg;
  c->rev_per_day = field(l2, 52, 63);
  c->elements.mean_motion = c->rev_per_day * 2.0 * ASTRO_PI / 1440.0;
  sscanf(l2 + 69, "%lf %lf %lf", &c->start, &c->stop, &c->step);
}

static int load_cases(const char *dir) {
  char path[512];
  snprintf(path, sizeof path, "%s/SGP4-VER.TLE", dir);
  FILE *file = fopen(path, "r");
  if (!file) {
    printf("FAIL: cannot open %s\n", path);
    return 0;
  }
  char line[256];
  int count = 0, have_first = 0;
  while (fgets(line, sizeof line, file)) {
    if (line[0] == '#') continue;
    line[strcspn(line, "\r\n")] = 0;
    if (line[0] == '1' && count < MAX_CASES) {
      snprintf(cases[count].line1, sizeof cases[count].line1, "%s", line);
      have_first = 1;
    } else if (line[0] == '2' && have_first) {
      snprintf(cases[count].line2, sizeof cases[count].line2, "%s", line);
      parse_tle(&cases[count]);
      count++;
      have_first = 0;
    }
  }
  fclose(file);

  snprintf(path, sizeof path, "%s/tcppver.out", dir);
  file = fopen(path, "r");
  if (!file) {
    printf("FAIL: cannot open %s\n", path);
    return 0;
  }
  int index = -1;
  while (fgets(line, sizeof line, file)) {
    int satnum;
    char tag[8];
    if (sscanf(line, "%d %7s", &satnum, tag) == 2 && strcmp(tag, "xx") == 0) {
      index++;
      if (index >= count || cases[index].satnum != satnum) {
        printf("FAIL: tcppver.out section %d (%d) does not match the TLE file\n", index, satnum);
        fclose(file);
        return 0;
      }
      continue;
    }
    Row row;
    if (index >= 0 && cases[index].rows < MAX_ROWS &&
        sscanf(line, "%lf %lf %lf %lf %lf %lf %lf", &row.t, &row.r[0], &row.r[1], &row.r[2],
               &row.v[0], &row.v[1], &row.v[2]) == 7) {
      cases[index].data[cases[index].rows++] = row;
    }
  }
  fclose(file);
  check(index + 1 == count, "every TLE case has an output section");
  return count;
}

static void vector_test(const char *dir) {
  int count = load_cases(dir);
  check(count >= 30, "loaded the verification cases");
  double worst_r = 0, worst_v = 0;
  int near_cases = 0, deep_cases = 0, error_cases = 0, points = 0, beyond_span = 0;
  for (int i = 0; i < count; i++) {
    Case *c = &cases[i];
    AstroSgp4State state;
    bool deep = c->rev_per_day < 6.4;  // period >= 225 min
    bool ok = astro_sgp4_init(&c->elements, &state);
    char what[96];
    snprintf(what, sizeof what, "case %d (%s): init accepts", c->satnum,
             deep ? "deep space" : "near-Earth");
    check(ok, what);
    if (!ok) continue;
    if (deep) {
      deep_cases++;
    } else {
      near_cases++;
    }
    double case_r = 0, case_v = 0;
    double last = c->start;
    for (int k = 0; k < c->rows; k++) {
      double r[3], v[3];
      int code = astro_sgp4_propagate(&state, c->data[k].t, r, v);
      if (deep && fabs(c->data[k].t) > DEEP_SPAN_MIN) {
        // Beyond the deep-space span of sgp4.c (the watch never needs more than weeks).
        snprintf(what, sizeof what, "case %d t=%.2f: error 7 beyond the span", c->satnum, c->data[k].t);
        check(code == 7, what);
        beyond_span++;
        last = c->data[k].t;
        continue;
      }
      if (code && c->rows == 1) {
        // Vallado's driver prints the epoch row before it checks the error (33334: error 3).
        printf("  case %d: error code %d at the epoch (Vallado prints the epoch row anyway)\n",
               c->satnum, code);
        error_cases++;
        break;
      }
      snprintf(what, sizeof what, "case %d t=%.2f propagates (code %d)", c->satnum, c->data[k].t, code);
      check(code == 0, what);
      if (code) continue;
      double dr = 0, dv = 0;
      for (int a = 0; a < 3; a++) {
        dr = fmax(dr, fabs(r[a] - c->data[k].r[a]));
        dv = fmax(dv, fabs(v[a] - c->data[k].v[a]));
      }
      case_r = fmax(case_r, dr);
      case_v = fmax(case_v, dv);
      last = c->data[k].t;
      points++;
    }
    snprintf(what, sizeof what, "case %d: max position error %.3g km, velocity %.3g km/s", c->satnum,
             case_r, case_v);
    if (case_r > POSITION_TOLERANCE_KM / 10 || case_v > VELOCITY_TOLERANCE_KM_S / 10) {
      printf("  %s\n", what);
    }
    check(case_r <= POSITION_TOLERANCE_KM && case_v <= VELOCITY_TOLERANCE_KM_S, what);
    worst_r = fmax(worst_r, case_r);
    worst_v = fmax(worst_v, case_v);
    // tcppver.out stops where Vallado's code failed: the next step must fail here too.
    if (last + c->step <= c->stop + 1e-9 && fabs(last + c->step) <= DEEP_SPAN_MIN && c->rows > 1) {
      double r[3], v[3];
      int code = astro_sgp4_propagate(&state, last + c->step, r, v);
      printf("  case %d: error code %d at t=%.2f min (output stops after %.2f)\n", c->satnum, code,
             last + c->step, last);
      snprintf(what, sizeof what, "case %d: error expected after t=%.2f", c->satnum, last);
      check(code != 0, what);
      error_cases++;
    }
  }
  printf("Vallado vectors: %d near-Earth and %d deep-space cases (%d points), "
         "%d error cases\n", near_cases, deep_cases, points, error_cases);
  printf("%d deep-space points beyond %.0f min refused (error 7)\n", beyond_span, DEEP_SPAN_MIN);
  printf("max position error %.3g km, max velocity error %.3g km/s\n", worst_r, worst_v);
  check(near_cases == 9 && deep_cases == 24 && error_cases >= 3, "case counts");
}

static void misc_test(void) {
  check(astro_satellites_supported(), "astro_satellites_supported with ASTRO_SATELLITES");
  AstroSatElements iss = {2461385.37287, 0.00014331763, 51.6304 * ASTRO_DEG, 145.6523 * ASTRO_DEG,
                          0.00072144, 116.1012 * ASTRO_DEG, 244.072 * ASTRO_DEG,
                          15.49825926 * 2.0 * ASTRO_PI / 1440.0};
  AstroSgp4State state;
  check(astro_sgp4_init(&iss, &state), "ISS init");
  printf("sizeof(AstroSgp4State) = %zu bytes\n", sizeof(AstroSgp4State));
  double r[3], v[3];
  check(astro_sgp4_propagate(&state, 90.0, r, v) == 0, "ISS propagates");
  double radius = sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
  double speed = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  check(radius > 6700 && radius < 6850 && speed > 7.5 && speed < 7.8, "ISS radius and speed");

  AstroSatElements bad = iss;
  AstroSgp4State scratch;
  bad.eccentricity = 1.0;
  check(!astro_sgp4_init(&bad, &scratch), "eccentricity 1 rejected");
  bad = iss;
  bad.eccentricity = -0.1;
  check(!astro_sgp4_init(&bad, &scratch), "negative eccentricity rejected");
  bad = iss;
  bad.mean_motion = 0;
  check(!astro_sgp4_init(&bad, &scratch), "zero mean motion rejected");
  bad = iss;
  bad.mean_anomaly = NAN;
  check(!astro_sgp4_init(&bad, &scratch), "NaN rejected");
  bad = iss;
  bad = iss;
  bad.mean_motion = 2.0 * ASTRO_PI / 200.0;
  check(astro_sgp4_init(&bad, &scratch), "200 minute period accepted");
  bad.mean_motion = 2.0 * ASTRO_PI / 250.0;
  check(astro_sgp4_init(&bad, &scratch), "250 minute period accepted (deep space)");
  check(!astro_sgp4_init(NULL, &scratch) && !astro_sgp4_init(&iss, NULL), "NULL rejected");
}

// Direct topocentric alt/az: rotate TEME to ECEF with GMST, observer from the same
// ellipsoid as astro_horizontal (a = 6378.14 km, b/a = 0.99664719), then ENU.
static void direct_sky(double jd, const double r_teme[3], const AstroObserver *o, double *alt,
                       double *az) {
  double s, c;
  astro_sincos(astro_gmst(jd), &s, &c);
  double x = c * r_teme[0] + s * r_teme[1];
  double y = -s * r_teme[0] + c * r_teme[1];
  double z = r_teme[2];
  double phi = o->latitude_deg * ASTRO_DEG, lam = o->longitude_deg * ASTRO_DEG;
  double e2 = 1.0 - 0.99664719 * 0.99664719;
  double sp = sin(phi), cp = cos(phi), sl = sin(lam), cl = cos(lam);
  double n = 6378.14 / sqrt(1.0 - e2 * sp * sp), h = o->elevation_m / 1000.0;
  double ox = (n + h) * cp * cl, oy = (n + h) * cp * sl, oz = (n * (1.0 - e2) + h) * sp;
  double dx = x - ox, dy = y - oy, dz = z - oz;
  double east = -sl * dx + cl * dy;
  double north = -sp * cl * dx - sp * sl * dy + cp * dz;
  double up = cp * cl * dx + cp * sl * dy + sp * dz;
  *alt = asin(up / sqrt(dx * dx + dy * dy + dz * dz)) / ASTRO_DEG;
  *az = atan2(east, north) / ASTRO_DEG;
  if (*az < 0) *az += 360.0;
}

static unsigned lcg_state = 12345;
static double uniform(double lo, double hi) {
  lcg_state = lcg_state * 1664525u + 1013904223u;
  return lo + (hi - lo) * ((lcg_state >> 8) / 16777216.0);
}

static void sky_test(void) {
  double worst_alt = 0, worst_az = 0;
  int compared = 0;
  for (int i = 0; i < 20000; i++) {
    double jd = 2461385.0 + uniform(0, 3650);
    double range = uniform(6400, 42000);
    double lon = uniform(0, 2.0 * ASTRO_PI), lat = asin(uniform(-1, 1));
    double r[3] = {range * cos(lat) * cos(lon), range * cos(lat) * sin(lon), range * sin(lat)};
    AstroObserver o = {uniform(-85, 85), uniform(-180, 180), uniform(-100, 3000)};
    AstroEquatorial eq;
    AstroHorizontal h;
    if (!astro_satellite_equatorial(jd, r, &eq)) { check(0, "equatorial"); continue; }
    if (!astro_horizontal(jd, &o, &eq, false, 10.0, &h)) continue;  // inside the earth
    double alt, az;
    direct_sky(jd, r, &o, &alt, &az);
    worst_alt = fmax(worst_alt, fabs(h.elevation_deg - alt));
    if (h.azimuth_defined && alt < 89.0 && alt > -89.0) {
      double d = fabs(h.azimuth_deg - az);
      if (d > 180) d = 360 - d;
      worst_az = fmax(worst_az, d * cos(alt * ASTRO_DEG));  // true angle on the sky
    }
    compared++;
  }
  printf("TEME to alt/az vs direct ECEF/ENU, %d random cases (LEO to GEO range): "
         "max altitude error %.3g deg, azimuth %.3g deg\n", compared, worst_alt, worst_az);
  check(compared > 10000, "enough sky comparisons");
  check(worst_alt <= SKY_TOLERANCE_DEG && worst_az <= SKY_TOLERANCE_DEG, "alt/az within 0.01 deg");

  AstroEquatorial eq;
  double bad[3] = {NAN, 0, 0}, zero[3] = {0, 0, 0}, inside[3] = {6000, 0, 0};
  check(!astro_satellite_equatorial(2461385.0, bad, &eq), "NaN vector rejected");
  check(!astro_satellite_equatorial(2461385.0, zero, &eq), "zero vector rejected");
  AstroObserver o = {0, 0, 0};
  AstroHorizontal h;
  astro_satellite_equatorial(2461385.0, inside, &eq);
  check(!astro_horizontal(2461385.0, &o, &eq, false, 10.0, &h), "inside the earth rejected");
}

static int sweep(void) {
  AstroSatElements e = {0};
  e.epoch_jd_utc = 2433281.5 + 27000.0;  // test_sgp4_sweep.py: 27000 days after 1949 Dec 31
  double t;
  while (scanf("%lf %lf %lf %lf %lf %lf %lf %lf", &e.eccentricity, &e.inclination, &e.raan,
               &e.arg_perigee, &e.mean_anomaly, &e.mean_motion, &e.bstar, &t) == 8) {
    AstroSgp4State state;
    double r[3] = {0}, v[3] = {0};
    int code = -1;
    if (astro_sgp4_init(&e, &state)) code = astro_sgp4_propagate(&state, t, r, v);
    printf("%d %.12f %.12f %.12f %.15f %.15f %.15f\n", code, r[0], r[1], r[2], v[0], v[1], v[2]);
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 1 && strcmp(argv[1], "--sweep") == 0) return sweep();
  vector_test(argc > 1 ? argv[1] : "data");
  misc_test();
  sky_test();
  if (failures) {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  printf("test_sgp4 passed\n");
  return 0;
}
