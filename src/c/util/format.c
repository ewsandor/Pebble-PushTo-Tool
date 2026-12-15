#include "format.h"

#include "../astro/astro_math.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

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

size_t format_clock(char *buffer, size_t size, const struct tm *local, bool is_24h) {
  if (!local || !strftime(buffer, size, is_24h ? "%H:%M" : "%I:%M %p", local)) {
    return prv_stored(snprintf(buffer, size, "--:--"), size);
  }
  if (!is_24h && buffer[0] == '0') memmove(buffer, buffer + 1, strlen(buffer));
  return strlen(buffer);
}

#define PASS_HOUR_S 3600
#define PASS_COUNTDOWN_MAX_S 7200

size_t format_pass(char *buffer, size_t size, const FormatPassText *text, bool above,
                   long remaining_s, const struct tm *now_tm, const struct tm *event_tm,
                   bool is_24h, unsigned form) {
  const char *label = above ? text->los : text->aos;
  if (remaining_s < 0) remaining_s = 0;
  if (above || remaining_s <= PASS_COUNTDOWN_MAX_S) {
    char count[32];
    if (remaining_s < PASS_HOUR_S) {
      snprintf(count, sizeof(count), "%ldm%02lds", remaining_s / 60, remaining_s % 60);
    } else {
      snprintf(count, sizeof(count), "%ldh%02ldm", remaining_s / PASS_HOUR_S,
               remaining_s % PASS_HOUR_S / 60);
    }
    return prv_stored(form ? snprintf(buffer, size, "%s %s", label, count) :
                             snprintf(buffer, size, "%s %s %s", label, text->in, count), size);
  }
  char clock[16], day[16] = "";
  format_clock(clock, sizeof(clock), event_tm, is_24h);
  bool today = now_tm->tm_year == event_tm->tm_year && now_tm->tm_yday == event_tm->tm_yday;
  if (!today && !strftime(day, sizeof(day), "%a ", event_tm)) day[0] = '\0';
  return prv_stored(snprintf(buffer, size, "%s %s%s", label, day, clock), size);
}

size_t format_pass_none(char *buffer, size_t size, const FormatPassText *text,
                        double window_days, unsigned form) {
  // Whole hours of the window, floored: it never claims more than was searched.
  long hours = (long)(window_days * 24.0 + 1e-4);
  if (form >= 2 || hours < 1) {
    return prv_stored(snprintf(buffer, size, "%s", text->no_pass), size);
  }
  char span[24];
  if (hours >= 48 && hours % 24 == 0) {
    // The spelled-out "days" takes a space, the abbreviations do not ("2 days", "2d", "30h").
    snprintf(span, sizeof(span), form ? "%ld%s" : "%ld %s", hours / 24,
             form ? text->day_short : text->days);
  } else {
    snprintf(span, sizeof(span), "%ld%s", hours, text->hour_short);
  }
  return prv_stored(form ? snprintf(buffer, size, "%s %s %s", text->no_pass, text->in, span) :
                           snprintf(buffer, size, "%s %s %s", text->no_pass, text->within_next, span),
                    size);
}

uint32_t format_pass_change_ms(bool above, long remaining_s, unsigned ms) {
  if (remaining_s < 0) remaining_s = 0;
  if (ms > 999) ms = 999;
  long seconds;
  if (!above && remaining_s > PASS_COUNTDOWN_MAX_S) {
    seconds = remaining_s - PASS_COUNTDOWN_MAX_S;  // clock time until the countdown starts
  } else if (remaining_s < PASS_HOUR_S) {
    seconds = 1;                                   // m:ss: the next second
  } else {
    seconds = remaining_s % 60 + 1;                // h:mm: until the minute count drops
  }
  long delay = seconds * 1000 - (long)ms;
  return delay < 1 ? 1 : (uint32_t)delay;
}

size_t format_pass_max(char *buffer, size_t size, double elevation_deg) {
  long degrees = astro_lround(elevation_deg);
  degrees = degrees < 0 ? 0 : degrees > 90 ? 90 : degrees;
  return prv_stored(snprintf(buffer, size, "%ld\xc2\xb0", degrees), size);
}
