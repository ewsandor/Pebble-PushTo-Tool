#include "format.h"

#include "../astro/astro_math.h"

#include <stdbool.h>
#include <stdio.h>

static size_t prv_stored(int written, size_t size) {
  if (size == 0) return 0;
  return written < 0 ? 0 : (size_t)written < size ? (size_t)written : size - 1;
}

static size_t prv_format(char *buffer, size_t size, double value, unsigned decimals,
                         unsigned period) {
  long scale = 1;
  for (unsigned i = 0; i < decimals; ++i) scale *= 10;
  long rounded = astro_lround(value * scale);
  if (period) {
    rounded %= (long)period * scale;
    if (rounded < 0) rounded += (long)period * scale;
  }
  bool negative = rounded < 0;
  if (negative) rounded = -rounded;
  int written = decimals ?
      snprintf(buffer, size, "%s%ld.%0*ld", negative ? "-" : "", rounded / scale,
               (int)decimals, rounded % scale) :
      snprintf(buffer, size, "%s%ld", negative ? "-" : "", rounded);
  return prv_stored(written, size);
}

size_t format_fixed(char *buffer, size_t size, double value, unsigned decimals) {
  return prv_format(buffer, size, value, decimals, 0);
}

size_t format_fixed_wrapped(char *buffer, size_t size, double value, unsigned decimals,
                            unsigned period) {
  return prv_format(buffer, size, value, decimals, period);
}

size_t format_placeholder(char *buffer, size_t size, unsigned decimals) {
  char text[12] = "---";
  size_t length = 3;
  if (decimals > 6) decimals = 6;
  if (decimals) text[length++] = '.';
  while (decimals--) text[length++] = '-';
  text[length] = '\0';
  return prv_stored(snprintf(buffer, size, "%s", text), size);
}
