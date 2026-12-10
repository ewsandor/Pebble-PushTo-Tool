#include "stack_probe.h"

#if defined(ASTRO_DEBUG) || defined(STACK_PROBE)
#include <pebble.h>
#include <string.h>

// PebbleOS places the 2 KB app task stack directly below the app image, whose
// first byte is the process header. The bottom of the stack is an MPU guard.
#define APP_STACK_BYTES 2048
#define GUARD_MARGIN 64
#define FILL 0xA5
#define REPORT_MS 250

extern const char __pbl_app_info[];

static uintptr_t s_top;
static uint8_t *s_low;
static uint8_t *s_high;
static unsigned s_reported;
static AppTimer *s_timer;

static unsigned peak(void) {
  const uint8_t *p = s_low;
  while (p < s_high && *p == FILL) ++p;
  return (unsigned)(s_top - (uintptr_t)p);
}

void stack_probe_check(const char *where) {
  if (!s_low) return;
  unsigned used = peak();
  if (used > s_reported) {
    s_reported = used;
    APP_LOG(APP_LOG_LEVEL_WARNING, "STACK_PEAK %u of %u bytes after %s%s", used, APP_STACK_BYTES,
            where, (const uint8_t *)(s_top - used) <= s_low ? " (reached probe floor)" : "");
  }
}

static void report(void *context) {
  (void)context;
  s_timer = app_timer_register(REPORT_MS, report, NULL);
  stack_probe_check("timer scan");
}

// Call first thing in main(), before init().
void __attribute__((noinline)) stack_probe_init(void) {
  volatile uint8_t marker = 0;
  uintptr_t sp = (uintptr_t)&marker;
  s_top = (uintptr_t)__pbl_app_info;
  if (sp >= s_top || s_top - sp > 512) {
    APP_LOG(APP_LOG_LEVEL_WARNING, "STACK_PROBE disabled: sp %p, image %p", (void *)sp,
            (void *)s_top);
    return;
  }
  s_low = (uint8_t *)(s_top - APP_STACK_BYTES + GUARD_MARGIN);
  s_high = (uint8_t *)(sp - 128);
  memset(s_low, FILL, (size_t)(s_high - s_low));
  APP_LOG(APP_LOG_LEVEL_INFO, "STACK_PROBE main sp uses %u bytes; painted %u bytes",
          (unsigned)(s_top - sp), (unsigned)(s_high - s_low));
  s_timer = app_timer_register(REPORT_MS, report, NULL);
}

void stack_probe_deinit(void) {
  if (s_timer) app_timer_cancel(s_timer);
  s_timer = NULL;
}
#endif
