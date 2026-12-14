#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

// Satellite pass alerts (DESIGN section 7.12): the decision of when the AOS countdown has really
// crossed 5 minutes, 1 minute or the AOS, or the pass's peak. Pure, so that the host tests cover it.

// Two checks of the same pass further apart than this (seconds) are not consecutive: the app was
// not looking (a search, a held banner) or the clock was set. No alert for a crossing between them.
#define PASS_ALERT_MAX_GAP_S 3
// The AOS of the same pass, as two searches find it (seconds).
#define PASS_ALERT_SAME_PASS_S 30
// Seconds before the AOS, longest first; the last one is the AOS itself.
#define PASS_ALERT_COUNT 3
// pass_alert_check results besides those thresholds.
#define PASS_ALERT_NONE (-1)
#define PASS_ALERT_PEAK (-2)

typedef struct {
  bool valid;        // a previous check is held
  uint8_t fired;     // bit per threshold already alerted for this pass; the next bit is the peak
  bool has_aos, has_peak;  // the previous check had these times
  time_t checked;    // the clock at the previous check
  double aos_unix;   // the AOS the previous check used
  double peak_unix;  // and the peak
} PassAlert;

// Forget the pass: the next check only records. Call when the pass, the satellite, the location
// or the screen changes.
void pass_alert_reset(PassAlert *alert);

/* Records a check of the pass whose AOS is `*aos_unix` and whose maximum elevation is at
 * `*peak_unix` (UTC seconds; either may be NULL: a pass under way has no AOS, and one already
 * descending has no peak ahead) at the clock `now`. Returns the threshold (300, 60 or 0 seconds
 * before the AOS) that the countdown crossed since the previous check, PASS_ALERT_PEAK when the
 * clock crossed the peak, or PASS_ALERT_NONE. Each fires once per pass, and only when the previous
 * check was of the same pass (the peak names it if both checks have one, else the AOS), 1 to
 * PASS_ALERT_MAX_GAP_S seconds earlier. If one check crosses several, the last is returned. */
int pass_alert_check(PassAlert *alert, time_t now, const double *aos_unix, const double *peak_unix);
