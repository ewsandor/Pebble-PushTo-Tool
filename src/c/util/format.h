#pragma once

// Fixed-point number formatting. snprintf on the watch has no %f, and the display rounds
// half away from zero (astro_lround). Pebble-free: the host tests compile format.c.

#include <stddef.h>

// `value` rounded to `decimals` (0-6) places as "[-]I.FFF"; "[-]I" for 0. The sign follows the
// rounded value, so -0.04 with one decimal is "0.0". Returns the length stored (less than
// `size`), so a caller can append a unit or mark at buffer + length.
size_t format_fixed(char *buffer, size_t size, double value, unsigned decimals);
// As format_fixed, with the rounded value wrapped into [0, period) after rounding, so 359.96
// with one decimal and a period of 360 is "0.0". For azimuth (period 360).
size_t format_fixed_wrapped(char *buffer, size_t size, double value, unsigned decimals,
                            unsigned period);
// The placeholder of a number that is not available: "---.-" for one decimal, "---.--" for two
// (up to 6), "---" for none.
size_t format_placeholder(char *buffer, size_t size, unsigned decimals);
