#pragma once

// Fixed-point number formatting. snprintf on the watch has no %f, and the display rounds
// half away from zero (astro_lround). Pebble-free: the host tests compile format.c.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
// struct tm, strftime and localtime come from the Pebble SDK's own header on the watch.
#if defined(__has_include) && __has_include(<pebble.h>)
#include <pebble.h>
#else
#include <time.h>
#endif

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

/* The clock time of `local` as the status bar shows it: "21:34" (24 h) or "9:34 PM" (12 h, no
 * leading zero). "--:--" if it cannot be formatted. */
size_t format_clock(char *buffer, size_t size, const struct tm *local, bool is_24h);

// The words of the next-pass footer (l10n strings in the app, English literals in the tests).
typedef struct {
  const char *aos;          // "AOS"
  const char *los;          // "LOS"
  const char *in;           // "in"
  const char *no_pass;      // "No pass"
  const char *within_next;  // "within the next"
  const char *days;         // "days"
  const char *day_short;    // "d"
  const char *hour_short;   // "h"
} FormatPassText;

/* The footer text of a pass (DESIGN section 9.4), `remaining_s` seconds ahead of now (floored,
 * at least 0): the satellite is above the horizon (`above`: "LOS in 4m12s") or rises ("AOS in
 * 12m34s" within one hour, "AOS in 1h23m" up to two hours, then the clock time of the AOS,
 * "AOS 21:34" on the current local calendar day and "AOS Tue 21:34" on a later one).
 * `now_tm` and `event_tm` are the local times of now and of the event (the caller rounds the AOS
 * to the minute for the clock form). `form` 1 drops " in" from the countdowns ("AOS 1h23m"); the
 * clock forms have no shorter one. */
size_t format_pass(char *buffer, size_t size, const FormatPassText *text, bool above,
                   long remaining_s, const struct tm *now_tm, const struct tm *event_tm,
                   bool is_24h, unsigned form);

/* "No pass within the next 2 days" for a window of `window_days` (whole days from 2, else whole
 * hours: "the next 30h"); form 1: "No pass in 2d" / "No pass in 30h"; form 2 and any window
 * under one hour: "No pass". */
size_t format_pass_none(char *buffer, size_t size, const FormatPassText *text,
                        double window_days, unsigned form);

/* Milliseconds until the text of format_pass changes by itself (not with the wall clock's minute):
 * the next second while it counts m:ss, the minute boundary of the countdown while it counts
 * h:mm, and the moment a clock-time AOS becomes a countdown (two hours ahead). `ms` is the time
 * into the current second (0 to 999). At least 1. */
uint32_t format_pass_change_ms(bool above, long remaining_s, unsigned ms);

/* The maximum elevation of a pass for the footer's right side (DESIGN section 9.4): whole degrees,
 * rounded, with the degree sign: "67°". Clamped to 0 to 90. */
size_t format_pass_max(char *buffer, size_t size, double elevation_deg);
