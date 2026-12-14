#include "pass_alert.h"

#if defined(ASTRO_SATELLITES)

static const int16_t s_thresholds[PASS_ALERT_COUNT] = {300, 60, 0};

void pass_alert_reset(PassAlert *alert) {
  alert->valid = false;
  alert->fired = 0;
}

static inline double prv_shift(double a, double b) {
  return a > b ? a - b : b - a;
}

/* Whether this check is of the pass the previous one saw. The peak names a pass when both checks
 * have one (it is also known for a pass already under way, which has no AOS), else the AOS. */
static bool prv_same_pass(const PassAlert *alert, const double *aos_unix, const double *peak_unix) {
  if (!alert->valid) return false;
  if (peak_unix && alert->has_peak) return prv_shift(*peak_unix, alert->peak_unix) <= PASS_ALERT_SAME_PASS_S;
  if (aos_unix && alert->has_aos) return prv_shift(*aos_unix, alert->aos_unix) <= PASS_ALERT_SAME_PASS_S;
  return false;
}

/* Whether the countdown to `event_unix` crossed `offset` seconds before it between the two clocks
 * (both remaining times use the same event time, so a small shift of it between searches is no
 * crossing). */
static bool prv_crossed(double event_unix, time_t before, time_t after, int offset) {
  return event_unix - (double)before > offset && event_unix - (double)after <= offset;
}

int pass_alert_check(PassAlert *alert, time_t now, const double *aos_unix, const double *peak_unix) {
  int result = PASS_ALERT_NONE;
  if (!prv_same_pass(alert, aos_unix, peak_unix)) {
    alert->fired = 0;  // another pass
  } else {
    long gap = (long)(now - alert->checked);
    if (gap >= 1 && gap <= PASS_ALERT_MAX_GAP_S) {
      for (unsigned i = 0; aos_unix && i < PASS_ALERT_COUNT; ++i) {
        uint8_t bit = (uint8_t)(1u << i);
        if (!(alert->fired & bit) && prv_crossed(*aos_unix, alert->checked, now, s_thresholds[i])) {
          alert->fired |= bit;
          result = s_thresholds[i];
        }
      }
      uint8_t bit = (uint8_t)(1u << PASS_ALERT_COUNT);
      if (peak_unix && !(alert->fired & bit) && prv_crossed(*peak_unix, alert->checked, now, 0)) {
        alert->fired |= bit;
        result = PASS_ALERT_PEAK;
      }
    }
  }
  alert->valid = true;
  alert->checked = now;
  alert->has_aos = aos_unix != NULL;
  alert->has_peak = peak_unix != NULL;
  if (aos_unix) alert->aos_unix = *aos_unix;
  if (peak_unix) alert->peak_unix = *peak_unix;
  return result;
}

#endif
