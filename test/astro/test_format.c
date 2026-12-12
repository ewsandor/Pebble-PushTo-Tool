/* util/format.c against the formatting code it replaced (copied here as the reference):
 * byte-identical output over a sweep that includes the .x5 rounding boundaries and negatives. */
#include "../../src/c/util/format.h"
#include "../../src/c/astro/astro_math.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEG "\xc2\xb0"

static int s_failures;
static long s_checked;

static void old_angle(char *buffer, size_t size, double angle, bool azimuth, bool precise) {
  int scale = precise ? 100 : 10;
  long rounded = astro_lround(angle * scale);
  if (azimuth) {
    rounded %= 360 * scale;
    if (rounded < 0) rounded += 360 * scale;
  }
  bool negative = rounded < 0;
  if (negative) rounded = -rounded;
  snprintf(buffer, size, "%s%ld.%0*ld" DEG, negative ? "-" : "",
           rounded / scale, precise ? 2 : 1, rounded % scale);
}

static void new_angle(char *buffer, size_t size, double angle, bool azimuth, bool precise) {
  unsigned decimals = precise ? 2 : 1;
  size_t length = azimuth ? format_fixed_wrapped(buffer, size, angle, decimals, 360) :
                            format_fixed(buffer, size, angle, decimals);
  snprintf(buffer + length, size - length, DEG);
}

static void old_magnitude(char *buffer, size_t size, double magnitude) {
  long rounded = astro_lround(magnitude * 10);
  bool negative = rounded < 0;
  if (negative) rounded = -rounded;
  snprintf(buffer, size, "%s%ld.%ld", negative ? "-" : "", rounded / 10, rounded % 10);
}

static void old_banner(char *buffer, size_t size, double az, double el) {
  long azimuth = astro_lround(az) % 360;
  if (azimuth < 0) azimuth += 360;
  long elevation = astro_lround(el);
  snprintf(buffer, size, "%s %ld" DEG "  %s %ld" DEG, "Az", azimuth, "El", elevation);
}

static void new_banner(char *buffer, size_t size, double az, double el) {
  char azimuth[8], elevation[8];
  format_fixed_wrapped(azimuth, sizeof(azimuth), az, 0, 360);
  format_fixed(elevation, sizeof(elevation), el, 0);
  snprintf(buffer, size, "%s %s" DEG "  %s %s" DEG, "Az", azimuth, "El", elevation);
}

static void old_temperature(char *buffer, size_t size, int dc, bool fahrenheit) {
  long degrees = fahrenheit ? astro_lround(dc * 9.0 / 50.0 + 32.0) : astro_lround(dc / 10.0);
  snprintf(buffer, size, "%ld" DEG "%c", degrees, fahrenheit ? 'F' : 'C');
}

static void new_temperature(char *buffer, size_t size, int dc, bool fahrenheit) {
  double degrees = fahrenheit ? dc * 9.0 / 50.0 + 32.0 : dc / 10.0;
  size_t length = format_fixed(buffer, size, degrees, 0);
  snprintf(buffer + length, size - length, DEG "%c", fahrenheit ? 'F' : 'C');
}

// The old src/c/test_sgp4.c format_deg.
static void old_milli(char *out, size_t size, double degrees) {
  int milli = (int)(degrees * 1000.0 + (degrees < 0 ? -0.5 : 0.5));
  snprintf(out, size, "%s%d.%03d", milli < 0 ? "-" : "", abs(milli) / 1000, abs(milli) % 1000);
}

static void expect(const char *what, double value, const char *old, const char *now) {
  ++s_checked;
  if (strcmp(old, now) != 0) {
    if (s_failures++ < 20) printf("FAIL %s(%.17g): old '%s', new '%s'\n", what, value, old, now);
  }
}

static void check_value(double v) {
  char a[40], b[40];
  for (int precise = 0; precise < 2; ++precise) {
    for (int azimuth = 0; azimuth < 2; ++azimuth) {
      old_angle(a, sizeof(a), v, azimuth, precise);
      new_angle(b, sizeof(b), v, azimuth, precise);
      expect(azimuth ? "azimuth" : "elevation", v, a, b);
    }
  }
  old_magnitude(a, sizeof(a), v);
  format_fixed(b, sizeof(b), v, 1);
  expect("magnitude", v, a, b);
  old_banner(a, sizeof(a), v, v / 3.0);
  new_banner(b, sizeof(b), v, v / 3.0);
  expect("banner", v, a, b);
  old_milli(a, sizeof(a), v);
  format_fixed(b, sizeof(b), v, 3);
  expect("milli", v, a, b);
}

int main(void) {
  char buffer[32];
  // .x5 boundaries at 0, 1 and 2 decimals, both signs, and a little either side.
  for (long k = -800000; k <= 800000; ++k) {
    check_value(k / 200.0);
    check_value(k / 2000.0 + 0.0004999);
    check_value(k / 20.0);
  }
  srand(12345);
  for (int i = 0; i < 2000000; ++i) {
    check_value((rand() / (double)RAND_MAX - 0.5) * 2000.0);
  }
  double specials[] = {0.0, -0.0, -0.04, -0.05, 0.05, -0.049999, 359.95, 359.96, 359.949, -0.001,
                       -359.95, 360.0, 719.99, -720.0, 99.995, 0.5, -0.5, 1.5, -1.5, 89.95};
  for (unsigned i = 0; i < sizeof(specials) / sizeof(specials[0]); ++i) check_value(specials[i]);
  for (int dc = -600; dc <= 600; ++dc) {
    for (int f = 0; f < 2; ++f) {
      char a[40], b[40];
      old_temperature(a, sizeof(a), dc, f);
      new_temperature(b, sizeof(b), dc, f);
      expect("temperature", dc, a, b);
    }
  }
  // Placeholders, and the length that lets a caller append a mark.
  format_placeholder(buffer, sizeof(buffer), 1);
  expect("placeholder1", 1, "---.-", buffer);
  format_placeholder(buffer, sizeof(buffer), 2);
  expect("placeholder2", 2, "---.--", buffer);
  size_t length = format_fixed(buffer, sizeof(buffer), 12.5, 1);
  snprintf(buffer + length, sizeof(buffer) - length, "*");
  expect("mark", 12.5, "12.5*", buffer);
  length = format_fixed(buffer, sizeof(buffer), -0.5, 1);
  expect("half step", -0.5, "-0.5", buffer);
  // A small buffer truncates like snprintf and still returns a length inside it.
  length = format_fixed(buffer, 4, 123.456, 2);
  expect("truncated", 123.456, "123", buffer);
  if (length != 3) { ++s_failures; printf("FAIL truncated length %zu\n", length); }
  printf("format: %ld comparisons, %d failures\n", s_checked, s_failures);
  return s_failures ? 1 : 0;
}
