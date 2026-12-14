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

// A countdown watched once a second from `from` to `to` seconds before the AOS: the thresholds
// that fired, as a sequence in the order they came.
static void watch(PassAlert *alert, long from, long to, int *fired, int *count) {
  for (long remaining = from; remaining >= to; --remaining) {
    int result = pass_alert_check(alert, (time_t)(AOS - remaining), AOS);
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
  expect("record", -1, pass_alert_check(&alert, (time_t)(AOS - 302), AOS));
  expect("301", -1, pass_alert_check(&alert, (time_t)(AOS - 301), AOS));
  expect("300", 300, pass_alert_check(&alert, (time_t)(AOS - 300), AOS));
  expect("299", -1, pass_alert_check(&alert, (time_t)(AOS - 299), AOS));

  // The first check never fires, whatever it sees (opening, selecting, a new search).
  for (long remaining = 400; remaining >= -5; remaining -= 5) {
    pass_alert_reset(&alert);
    expect("first check", -1, pass_alert_check(&alert, (time_t)(AOS - remaining), AOS));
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
  pass_alert_check(&alert, (time_t)(AOS - 303), AOS);
  expect("gap 3", 300, pass_alert_check(&alert, (time_t)(AOS - 300), AOS));
  pass_alert_reset(&alert);
  pass_alert_check(&alert, (time_t)(AOS - 304), AOS);
  expect("gap 4", -1, pass_alert_check(&alert, (time_t)(AOS - 300), AOS));

  // A forward clock jump over a threshold, backward jump, and a jump back and forth.
  pass_alert_reset(&alert);
  pass_alert_check(&alert, (time_t)(AOS - 400), AOS);
  expect("forward jump", -1, pass_alert_check(&alert, (time_t)(AOS - 200), AOS));
  expect("back to the old second", -1, pass_alert_check(&alert, (time_t)(AOS - 400), AOS));
  expect("no repeat of 300", -1, pass_alert_check(&alert, (time_t)(AOS - 399), AOS));
  pass_alert_reset(&alert);
  pass_alert_check(&alert, (time_t)(AOS - 100), AOS);
  expect("backward jump", -1, pass_alert_check(&alert, (time_t)(AOS - 301), AOS));
  expect("same time twice", -1, pass_alert_check(&alert, (time_t)(AOS - 301), AOS));
  expect("natural crossing after a backward jump", 300,
         pass_alert_check(&alert, (time_t)(AOS - 300), AOS));

  // Each threshold once per pass: a clock set back and forward again does not repeat it.
  pass_alert_reset(&alert);
  count = 0;
  watch(&alert, 310, 290, fired, &count);
  expect("once", 1, count);
  pass_alert_check(&alert, (time_t)(AOS - 400), AOS);
  count = 0;
  watch(&alert, 310, 290, fired, &count);
  expect("not again for the same AOS", 0, count);

  // A new AOS resets: the same thresholds fire for the next pass.
  double next = AOS + 5500.0;
  count = 0;
  for (long remaining = 310; remaining >= 290; --remaining) {
    int result = pass_alert_check(&alert, (time_t)(next - remaining), next);
    if (result >= 0) fired[count++] = result;
  }
  expect("next pass", 1, count);
  expect("next pass threshold", 300, fired[0]);

  // A search that moves the AOS by a few seconds is the same pass: no repeat and no false crossing.
  pass_alert_reset(&alert);
  watch(&alert, 400, 290, fired, &(int){0});
  expect("shifted AOS", -1, pass_alert_check(&alert, (time_t)(AOS - 289), AOS + 5.0));
  expect("shifted AOS again", -1, pass_alert_check(&alert, (time_t)(AOS - 288), AOS + 5.0));

  // Fractional AOS: 300 s before AOS 100000.4 is the clock second 99700.4, so second 99701.
  pass_alert_reset(&alert);
  pass_alert_check(&alert, 99699, AOS + 0.4);
  expect("fraction 99700", -1, pass_alert_check(&alert, 99700, AOS + 0.4));
  expect("fraction 99701", 300, pass_alert_check(&alert, 99701, AOS + 0.4));

  printf("pass alert: %d failures\n", failures);
  return failures ? 1 : 0;
}
