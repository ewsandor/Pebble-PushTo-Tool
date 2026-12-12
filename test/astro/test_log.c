#include <assert.h>
#include <string.h>

static unsigned log_count;
static unsigned argument_count;
static const char *last_file;
static int last_line;
static const char *last_format;

void app_log(int level, const char *file, int line, const char *format, ...) {
  (void)level;
  last_file = file;
  last_line = line;
  last_format = format;
  ++log_count;
}

// As in the SDK's pebble.h.
#define APP_LOG(level, fmt, ...) app_log(level, "test_log.c", __LINE__, fmt, ##__VA_ARGS__)
#define APP_LOG_LEVEL_ERROR 1
#include "../../src/c/logging.h"

int main(void) {
  ASTRO_LOG(2, "test %u", ++argument_count);
#ifdef ASTRO_DEBUG
  assert(log_count == 1);
  assert(argument_count == 1);
  // Debug builds pass no file name or line.
  assert(strcmp(last_file, "") == 0 && last_line == 0);
  assert(strcmp(last_format, "test %u") == 0);
#else
  assert(log_count == 0);
  assert(argument_count == 0);
#endif
  ASTRO_LOG(APP_LOG_LEVEL_ERROR, "error %u", ++argument_count);
#ifdef ASTRO_DEBUG
  assert(log_count == 2);
  assert(argument_count == 2);
  assert(strcmp(last_format, "ASTRO_ERROR error %u") == 0);
#else
  // Release builds keep file:line and drop the text and its arguments.
  assert(log_count == 1);
  assert(argument_count == 0);
  assert(strcmp(last_file, "test_log.c") == 0 && last_line > 0);
  assert(strcmp(last_format, "ASTRO_ERROR") == 0);
#endif
  unsigned before = log_count;
  ASTRO_LOG_CODE(APP_LOG_LEVEL_ERROR, "Could not persist", -2);
  assert(log_count == before + 1);
#ifdef ASTRO_DEBUG
  assert(strcmp(last_format, "ASTRO_ERROR Could not persist: %d") == 0);
#else
  assert(strcmp(last_format, "ASTRO_ERROR %d") == 0);
#endif
  ASTRO_LOG_CODE(2, "Not an error", 3);
#ifdef ASTRO_DEBUG
  assert(log_count == before + 2);
  assert(strcmp(last_format, "Not an error: %d") == 0);
#else
  assert(log_count == before + 1);
#endif
  return 0;
}
