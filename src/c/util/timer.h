#pragma once

#include <pebble.h>

// Cancels a pending timer and clears the handle; does nothing when it is NULL.
static inline void cancel_timer(AppTimer **timer) {
  if (*timer) {
    app_timer_cancel(*timer);
    *timer = NULL;
  }
}
