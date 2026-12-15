#define _POSIX_C_SOURCE 200809L
// The next-pass footer text (util/format.c: format_pass, format_pass_none, format_pass_change_ms,
// format_clock; DESIGN section 9.4): every countdown and clock form, 12 and 24 hour clocks, the
// local calendar day boundary just before and after midnight, the shorter forms, the "No pass"
// fallbacks and the refresh delays.
#include "../../src/c/util/format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FormatPassText text = {"AOS", "LOS", "in", "No pass", "within the next", "days", "d", "h"};
static int failures;

static void expect(const char *what, const char *want, const char *got) {
  if (strcmp(want, got)) {
    printf("FAIL %s: want \"%s\", got \"%s\"\n", what, want, got);
    failures++;
  }
}

// 2026-12-14 (a Monday) at the given local time; tm_wday and tm_yday are set by mktime.
static struct tm local(int day, int hour, int minute, int second) {
  struct tm t = {.tm_year = 2026 - 1900, .tm_mon = 11, .tm_mday = day, .tm_hour = hour,
                 .tm_min = minute, .tm_sec = second, .tm_isdst = -1};
  mktime(&t);
  return t;
}

static void pass(const char *want, bool above, long remaining, struct tm now, struct tm event,
                 bool is_24h, unsigned form) {
  char buffer[40];
  format_pass(buffer, sizeof(buffer), &text, above, remaining, &now, &event, is_24h, form);
  char what[64];
  snprintf(what, sizeof(what), "%s %ld s form %u %s", above ? "LOS" : "AOS", remaining, form,
           is_24h ? "24h" : "12h");
  expect(what, want, buffer);
}

static void none(const char *want, double days, unsigned form) {
  char buffer[40];
  format_pass_none(buffer, sizeof(buffer), &text, days, form);
  char what[48];
  snprintf(what, sizeof(what), "none %.4f d form %u", days, form);
  expect(what, want, buffer);
}

static void change(const char *what, bool above, long remaining, unsigned ms, uint32_t want) {
  uint32_t got = format_pass_change_ms(above, remaining, ms);
  if (got != want) {
    printf("FAIL change %s: want %u, got %u\n", what, want, got);
    failures++;
  }
}

int main(void) {
  setenv("TZ", "UTC", 1);
  tzset();
  struct tm now = local(14, 20, 0, 0), same_day = local(14, 21, 34, 0), later = local(15, 21, 34, 0);
  // Countdowns: LOS and AOS under an hour (m:ss), AOS from one to two hours (h:mm).
  pass("LOS in 4m12s", true, 252, now, same_day, true, 0);
  pass("LOS in 0m00s", true, 0, now, same_day, true, 0);
  pass("LOS in 0m45s", true, 45, now, same_day, true, 0);
  pass("LOS in 59m59s", true, 3599, now, same_day, true, 0);
  pass("LOS in 1h00m", true, 3600, now, same_day, true, 0);
  pass("LOS in 1h05m", true, 3905, now, same_day, true, 0);
  pass("AOS in 12m34s", false, 754, now, same_day, true, 0);
  pass("AOS in 59m59s", false, 3599, now, same_day, true, 0);
  pass("AOS in 1h00m", false, 3600, now, same_day, true, 0);
  pass("AOS in 1h23m", false, 4980, now, same_day, true, 0);
  pass("AOS in 1h23m", false, 5039, now, same_day, true, 0);  // truncated, not rounded
  pass("AOS in 2h00m", false, 7200, now, same_day, true, 0);
  pass("AOS in 0m00s", false, -5, now, same_day, true, 0);     // the AOS just passed
  // Shorter forms drop " in".
  pass("AOS 1h23m", false, 4980, now, same_day, true, 1);
  pass("LOS 4m12s", true, 252, now, same_day, true, 1);
  pass("AOS 12m34s", false, 754, now, same_day, true, 1);
  // Clock forms, on this local day and on a later one, 24 and 12 hour.
  pass("AOS 21:34", false, 7201, now, same_day, true, 0);
  pass("AOS Tue 21:34", false, 90000, now, later, true, 0);
  pass("AOS 9:34 PM", false, 7201, now, same_day, false, 0);
  pass("AOS Tue 9:34 PM", false, 90000, now, later, false, 0);
  pass("AOS 21:34", false, 7201, now, same_day, true, 1);  // no shorter clock form
  struct tm morning = local(14, 9, 5, 0), noon = local(14, 12, 0, 0), midnight = local(14, 0, 7, 0);
  pass("AOS 9:05 AM", false, 20000, now, morning, false, 0);
  pass("AOS 12:00 PM", false, 20000, now, noon, false, 0);
  pass("AOS 12:07 AM", false, 20000, now, midnight, false, 0);
  pass("AOS 00:07", false, 20000, now, midnight, true, 0);
  // The calendar day, not 24 hours: 23:59 and the next morning are different days, an event 23 h
  // ahead on the same day is not.
  struct tm before_midnight = local(14, 23, 59, 30), after_midnight = local(15, 0, 0, 30);
  pass("AOS 23:59", false, 30000, local(14, 1, 0, 0), before_midnight, true, 0);
  pass("AOS Tue 00:00", false, 30000, local(14, 23, 0, 0), after_midnight, true, 0);
  pass("AOS Tue 12:00 AM", false, 30000, local(14, 23, 0, 0), after_midnight, false, 0);
  struct tm next_month = local(31, 22, 0, 0), new_year = local(32, 10, 0, 0);  // 2027-01-01
  pass("AOS Fri 10:00", false, 40000, next_month, new_year, true, 0);
  struct tm last_year_same_yday = local(14, 10, 0, 0);
  last_year_same_yday.tm_year -= 1;  // same day of the year, another year: not today
  mktime(&last_year_same_yday);
  pass("AOS Sun 10:00", false, 40000, now, last_year_same_yday, true, 0);

  // No pass: the window, the fallbacks and the hours.
  none("No pass within the next 2 days", 2.0, 0);
  none("No pass in 2d", 2.0, 1);
  none("No pass", 2.0, 2);
  none("No pass within the next 30h", 1.25, 0);
  none("No pass in 30h", 1.25, 1);
  none("No pass within the next 24h", 1.0, 0);          // whole days only from 2
  none("No pass within the next 47h", 47.99 / 24.0, 0);  // floored
  none("No pass within the next 2 days", 1.9999999, 0);   // float noise on a full window
  none("No pass within the next 1h", 1.0 / 24.0, 0);
  none("No pass", 0.5 / 24.0, 0);                    // under an hour: no span
  none("No pass", 0.0, 0);
  none("No pass", 0.0, 1);

  // Refresh delays: the second boundary, the minute boundary of h:mm and the switch to a countdown.
  change("m:ss", false, 754, 0, 1000);
  change("m:ss", true, 252, 250, 750);
  change("m:ss end", false, 0, 999, 1);
  change("h:mm at the minute", false, 3600, 0, 1000);   // 3600 -> 3599 shows 59m59s
  change("h:mm", false, 4980, 0, 1000);                  // 83 min exactly: 4979 shows 1h22m
  change("h:mm mid", false, 5039, 500, 59500);           // 5039 % 60 = 59: 60 s until 4979, minus 500 ms
  change("clock", false, 7201, 0, 1000);                 // becomes AOS in 2h00m
  change("clock far", false, 20000, 100, 12799900);
  change("LOS hours", true, 3905, 0, 6000);              // 3905 % 60 = 5 -> 6 s
  change("negative", false, -3, 0, 1000);

  char clock[16];
  struct tm t = local(14, 0, 5, 0);
  format_clock(clock, sizeof(clock), &t, false);
  expect("clock 12h midnight", "12:05 AM", clock);
  format_clock(clock, sizeof(clock), NULL, true);
  expect("clock null", "--:--", clock);

  // The maximum elevation: whole degrees, rounded, with the degree sign, clamped to 0..90.
  struct { double deg; const char *want; } maxima[] = {
    {67.0, "67\xc2\xb0"}, {66.5, "67\xc2\xb0"}, {66.49, "66\xc2\xb0"}, {0.4, "0\xc2\xb0"},
    {0.5, "1\xc2\xb0"}, {89.6, "90\xc2\xb0"}, {90.3, "90\xc2\xb0"}, {-1.0, "0\xc2\xb0"},
    {9.99, "10\xc2\xb0"},
  };
  for (unsigned i = 0; i < sizeof(maxima) / sizeof(maxima[0]); ++i) {
    char buffer[16];
    format_pass_max(buffer, sizeof(buffer), maxima[i].deg);
    char what[32];
    snprintf(what, sizeof(what), "max %.2f", maxima[i].deg);
    expect(what, maxima[i].want, buffer);
  }
  char small[3];
  format_pass_max(small, sizeof(small), 67.0);  // truncated, always terminated
  expect("max truncated", "67", small);

  printf("pass format: %d failures\n", failures);
  return failures ? 1 : 0;
}
