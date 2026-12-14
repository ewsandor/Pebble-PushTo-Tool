// Pass alert crossings (util/pass_alert.c; DESIGN section 7.12): each threshold fires once, only
// between consecutive close checks of the same pass, never after a clock jump or a new pass.
#include "../../src/c/util/pass_alert.h"

#include <stdio.h>

static int failures;

static void expect(const char *what, int want, int got) {
  if (want != got) {
    printf("FAIL %s: want %d, got %d\n", what, want, got);
    failures++;
  }
}

#define AOS 100000.0
#define PEAK (AOS + 300.0)  // five minutes into the pass

// The check of a pass with an AOS and no peak (the thresholds of before the peak was added).
static int check_aos(PassAlert *alert, time_t now, double aos) {
  return pass_alert_check(alert, now, &aos, NULL);
}

static int check_both(PassAlert *alert, time_t now, double aos, double peak) {
  return pass_alert_check(alert, now, &aos, &peak);
}

// A pass under way: no AOS, a peak ahead.
static int check_peak(PassAlert *alert, time_t now, double peak) {
  return pass_alert_check(alert, now, NULL, &peak);
}

// A countdown watched once a second from `from` to `to` seconds before the AOS: the thresholds
// that fired, as a sequence in the order they came.
static void watch(PassAlert *alert, long from, long to, int *fired, int *count) {
  for (long remaining = from; remaining >= to; --remaining) {
    int result = check_aos(alert, (time_t)(AOS - remaining), AOS);
    if (result >= 0) fired[(*count)++] = result;
  }
}

int main(void) {
  PassAlert alert;
  int fired[8], count;

  // A full countdown: 300, 60 and 0 once each, at the second they are crossed.
  pass_alert_reset(&alert);
  count = 0;
  watch(&alert, 400, -30, fired, &count);
  expect("full countdown count", 3, count);
  expect("first", 300, fired[0]);
  expect("second", 60, fired[1]);
  expect("third", 0, fired[2]);

  // The check at exactly the threshold fires, the one before does not.
  pass_alert_reset(&alert);
  expect("record", -1, check_aos(&alert, (time_t)(AOS - 302), AOS));
  expect("301", -1, check_aos(&alert, (time_t)(AOS - 301), AOS));
  expect("300", 300, check_aos(&alert, (time_t)(AOS - 300), AOS));
  expect("299", -1, check_aos(&alert, (time_t)(AOS - 299), AOS));

  // The first check never fires, whatever it sees (opening, selecting, a new search).
  for (long remaining = 400; remaining >= -5; remaining -= 5) {
    pass_alert_reset(&alert);
    expect("first check", -1, check_aos(&alert, (time_t)(AOS - remaining), AOS));
  }

  // Inside the window from the start: nothing fires for the thresholds already passed.
  pass_alert_reset(&alert);
  count = 0;
  watch(&alert, 200, 100, fired, &count);
  expect("inside the window", 0, count);
  watch(&alert, 99, -10, fired, &count);
  expect("only the later ones", 2, count);
  expect("later 60", 60, fired[0]);
  expect("later 0", 0, fired[1]);

  // A gap up to the limit fires, a longer one does not (the app was not looking).
  pass_alert_reset(&alert);
  check_aos(&alert, (time_t)(AOS - 303), AOS);
  expect("gap 3", 300, check_aos(&alert, (time_t)(AOS - 300), AOS));
  pass_alert_reset(&alert);
  check_aos(&alert, (time_t)(AOS - 304), AOS);
  expect("gap 4", -1, check_aos(&alert, (time_t)(AOS - 300), AOS));

  // A forward clock jump over a threshold, backward jump, and a jump back and forth.
  pass_alert_reset(&alert);
  check_aos(&alert, (time_t)(AOS - 400), AOS);
  expect("forward jump", -1, check_aos(&alert, (time_t)(AOS - 200), AOS));
  expect("back to the old second", -1, check_aos(&alert, (time_t)(AOS - 400), AOS));
  expect("no repeat of 300", -1, check_aos(&alert, (time_t)(AOS - 399), AOS));
  pass_alert_reset(&alert);
  check_aos(&alert, (time_t)(AOS - 100), AOS);
  expect("backward jump", -1, check_aos(&alert, (time_t)(AOS - 301), AOS));
  expect("same time twice", -1, check_aos(&alert, (time_t)(AOS - 301), AOS));
  expect("natural crossing after a backward jump", 300,
         check_aos(&alert, (time_t)(AOS - 300), AOS));

  // Each threshold once per pass: a clock set back and forward again does not repeat it.
  pass_alert_reset(&alert);
  count = 0;
  watch(&alert, 310, 290, fired, &count);
  expect("once", 1, count);
  check_aos(&alert, (time_t)(AOS - 400), AOS);
  count = 0;
  watch(&alert, 310, 290, fired, &count);
  expect("not again for the same AOS", 0, count);

  // A new AOS resets: the same thresholds fire for the next pass.
  double next = AOS + 5500.0;
  count = 0;
  for (long remaining = 310; remaining >= 290; --remaining) {
    int result = check_aos(&alert, (time_t)(next - remaining), next);
    if (result >= 0) fired[count++] = result;
  }
  expect("next pass", 1, count);
  expect("next pass threshold", 300, fired[0]);

  // A search that moves the AOS by a few seconds is the same pass: no repeat and no false crossing.
  pass_alert_reset(&alert);
  watch(&alert, 400, 290, fired, &(int){0});
  expect("shifted AOS", -1, check_aos(&alert, (time_t)(AOS - 289), AOS + 5.0));
  expect("shifted AOS again", -1, check_aos(&alert, (time_t)(AOS - 288), AOS + 5.0));

  // Fractional AOS: 300 s before AOS 100000.4 is the clock second 99700.4, so second 99701.
  pass_alert_reset(&alert);
  check_aos(&alert, 99699, AOS + 0.4);
  expect("fraction 99700", -1, check_aos(&alert, 99700, AOS + 0.4));
  expect("fraction 99701", 300, check_aos(&alert, 99701, AOS + 0.4));

  // The peak: with the AOS, a full pass from 400 s before the AOS to 20 s after the peak. Each
  // alert fires once, at its own second, and the peak does not disturb the AOS ones.
  pass_alert_reset(&alert);
  count = 0;
  for (long t = (long)AOS - 400; t <= (long)PEAK + 20; ++t) {
    int result = check_both(&alert, (time_t)t, AOS, PEAK);
    if (result != PASS_ALERT_NONE) fired[count++] = result;
  }
  expect("full pass count", 4, count);
  expect("full pass 300", 300, fired[0]);
  expect("full pass 60", 60, fired[1]);
  expect("full pass 0", 0, fired[2]);
  expect("full pass peak", PASS_ALERT_PEAK, fired[3]);

  // The check at the peak second fires, the one before does not; the next one does not repeat.
  pass_alert_reset(&alert);
  check_both(&alert, (time_t)PEAK - 3, AOS, PEAK);
  expect("peak minus 2", -1, check_both(&alert, (time_t)PEAK - 2, AOS, PEAK));
  expect("peak minus 1", -1, check_both(&alert, (time_t)PEAK - 1, AOS, PEAK));
  expect("peak", PASS_ALERT_PEAK, check_both(&alert, (time_t)PEAK, AOS, PEAK));
  expect("peak plus 1", -1, check_both(&alert, (time_t)PEAK + 1, AOS, PEAK));
  // A fractional peak: 300.4 s after the AOS is crossed at the clock second 300.4 -> 301.
  pass_alert_reset(&alert);
  check_both(&alert, (time_t)AOS + 299, AOS, PEAK + 0.4);
  expect("fraction 300", -1, check_both(&alert, (time_t)AOS + 300, AOS, PEAK + 0.4));
  expect("fraction 301", PASS_ALERT_PEAK, check_both(&alert, (time_t)AOS + 301, AOS, PEAK + 0.4));

  // Not on a jump: forward over the peak, or opened after it (the first check never fires).
  pass_alert_reset(&alert);
  check_both(&alert, (time_t)PEAK - 100, AOS, PEAK);
  expect("jump over the peak", -1, check_both(&alert, (time_t)PEAK + 100, AOS, PEAK));
  expect("after the jump", -1, check_both(&alert, (time_t)PEAK + 101, AOS, PEAK));
  pass_alert_reset(&alert);
  expect("opened at the peak", -1, check_both(&alert, (time_t)PEAK, AOS, PEAK));
  expect("opened after the peak", -1, check_both(&alert, (time_t)PEAK + 1, AOS, PEAK));
  // A gap longer than the limit is a jump too.
  pass_alert_reset(&alert);
  check_both(&alert, (time_t)PEAK - 1 - PASS_ALERT_MAX_GAP_S - 1, AOS, PEAK);
  expect("long gap over the peak", -1, check_both(&alert, (time_t)PEAK, AOS, PEAK));
  // The peak lies on the way of a backward jump and forward again: once only.
  pass_alert_reset(&alert);
  check_both(&alert, (time_t)PEAK - 1, AOS, PEAK);
  expect("peak once", PASS_ALERT_PEAK, check_both(&alert, (time_t)PEAK, AOS, PEAK));
  check_both(&alert, (time_t)PEAK - 500, AOS, PEAK);
  check_both(&alert, (time_t)PEAK - 2, AOS, PEAK);
  check_both(&alert, (time_t)PEAK - 1, AOS, PEAK);
  expect("peak not again", -1, check_both(&alert, (time_t)PEAK, AOS, PEAK));

  // Opened after the AOS and before the peak (no AOS in the search: the pass is under way): the
  // peak alert comes, and the AOS thresholds never do.
  pass_alert_reset(&alert);
  count = 0;
  for (long t = (long)AOS + 100; t <= (long)PEAK + 20; ++t) {
    int result = check_peak(&alert, (time_t)t, PEAK);
    if (result != PASS_ALERT_NONE) fired[count++] = result;
  }
  expect("under way count", 1, count);
  expect("under way peak", PASS_ALERT_PEAK, fired[0]);
  // The same pass found first before the AOS and again by a repeated search once it is under way:
  // the AOS is gone from the check, the peak still names the pass, and nothing fires twice.
  pass_alert_reset(&alert);
  count = 0;
  for (long t = (long)AOS - 5; t <= (long)AOS + 5; ++t) {
    int result = check_both(&alert, (time_t)t, AOS, PEAK);
    if (result != PASS_ALERT_NONE) fired[count++] = result;
  }
  expect("before the switch", 1, count);  // the AOS itself
  expect("AOS alert", 0, fired[0]);
  count = 0;
  for (long t = (long)AOS + 6; t <= (long)PEAK + 5; ++t) {
    int result = check_peak(&alert, (time_t)t, PEAK + 0.7);  // another search, a little later
    if (result != PASS_ALERT_NONE) fired[count++] = result;
  }
  expect("after the switch", 1, count);
  expect("peak after the switch", PASS_ALERT_PEAK, fired[0]);
  // A peak that is behind (none given) never alerts, and a repeated search then starts afresh.
  pass_alert_reset(&alert);
  count = 0;
  for (long t = (long)PEAK - 5; t <= (long)PEAK + 5; ++t) {
    if (pass_alert_check(&alert, (time_t)t, NULL, NULL) != PASS_ALERT_NONE) count++;
  }
  expect("no peak, no alert", 0, count);
  // A peak shifted by a few seconds between searches is the same pass; a new pass is another.
  pass_alert_reset(&alert);
  check_both(&alert, (time_t)PEAK - 3, AOS, PEAK);
  expect("shifted peak", -1, check_both(&alert, (time_t)PEAK - 2, AOS + 1.0, PEAK + 5.0));
  for (long t = (long)PEAK - 1; t < (long)PEAK + 5; ++t) {
    expect("shifted peak, no early crossing", -1, check_both(&alert, (time_t)t, AOS + 1.0, PEAK + 5.0));
  }
  expect("shifted peak crossing", PASS_ALERT_PEAK,
         check_both(&alert, (time_t)PEAK + 5, AOS + 1.0, PEAK + 5.0));
  double next_aos = AOS + 5500.0;
  count = 0;
  for (long t = (long)next_aos; t <= (long)next_aos + 320; ++t) {
    int result = check_both(&alert, (time_t)t, next_aos, next_aos + 300.0);
    if (result != PASS_ALERT_NONE) fired[count++] = result;
  }
  expect("next pass peak", 1, count);
  expect("next pass peak kind", PASS_ALERT_PEAK, fired[0]);

  printf("pass alert: %d failures\n", failures);
  return failures ? 1 : 0;
}
