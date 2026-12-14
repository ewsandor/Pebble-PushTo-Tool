#include "pass_alert.h"

#if defined(ASTRO_SATELLITES)

static const int16_t s_thresholds[PASS_ALERT_COUNT] = {300, 60, 0};

void pass_alert_reset(PassAlert *alert) {
  alert->valid = false;
  alert->fired = 0;
}

int pass_alert_check(PassAlert *alert, time_t now, double aos_unix) {
  int result = -1;
  double shift = aos_unix - alert->aos_unix;
  if (!alert->valid || shift > PASS_ALERT_SAME_PASS_S || shift < -PASS_ALERT_SAME_PASS_S) {
    alert->fired = 0;  // another pass
  } else {
    long gap = (long)(now - alert->checked);
    if (gap >= 1 && gap <= PASS_ALERT_MAX_GAP_S) {
      // Both remaining times use this AOS, so a small shift of it between searches is no crossing.
      double before = aos_unix - (double)alert->checked;
      double after = aos_unix - (double)now;
      for (unsigned i = 0; i < PASS_ALERT_COUNT; ++i) {
        uint8_t bit = (uint8_t)(1u << i);
        if (!(alert->fired & bit) && before > s_thresholds[i] && after <= s_thresholds[i]) {
          alert->fired |= bit;
          result = s_thresholds[i];
        }
      }
    }
  }
  alert->valid = true;
  alert->checked = now;
  alert->aos_unix = aos_unix;
  return result;
}

#endif
