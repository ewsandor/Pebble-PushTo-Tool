#pragma once

/* App logging (DESIGN §5.5).
 *
 * ASTRO_LOG(level, format, ...) logs a message. ASTRO_LOG_CODE(level, "Text", code) logs a
 * message whose only payload is one integer code (an AppMessageResult, DictionaryResult, persist
 * status...).
 *
 * Debug builds (ASTRO_DEBUG) print every message in full. Errors get the prefix "ASTRO_ERROR ",
 * and ASTRO_LOG_CODE prints "Text: code". The file name and line are not passed (the CLI prints
 * ":0>"), which saves the file-name strings and the line arguments, so every ASTRO_LOG and
 * ASTRO_LOG_CODE message text must be unique in src/c (test/tools/test_log_messages.py).
 * A module that wants file:line back defines ASTRO_LOG_FILE_LINE before it first includes
 * this header.
 *
 * Release builds print only errors, without their text: "ASTRO_ERROR" for ASTRO_LOG and
 * "ASTRO_ERROR <code>" for ASTRO_LOG_CODE, with the SDK's file:line, which identifies the call.
 * The full call stays in dead code, so the format and arguments are still type-checked but cost
 * nothing. The emulator acceptance runner detects errors by the "ASTRO_ERROR" marker in both
 * builds. */

#ifdef ASTRO_DEBUG
#ifdef ASTRO_LOG_FILE_LINE
#define ASTRO_LOG_EMIT(LEVEL, ...) APP_LOG(LEVEL, __VA_ARGS__)
#else
#define ASTRO_LOG_EMIT(LEVEL, ...) app_log(LEVEL, "", 0, __VA_ARGS__)
#endif
#define ASTRO_LOG(LEVEL, ...) do { \
  if ((LEVEL) == APP_LOG_LEVEL_ERROR) ASTRO_LOG_EMIT(LEVEL, "ASTRO_ERROR " __VA_ARGS__); \
  else ASTRO_LOG_EMIT(LEVEL, __VA_ARGS__); \
} while (0)
#define ASTRO_LOG_CODE(LEVEL, TEXT, CODE) ASTRO_LOG(LEVEL, TEXT ": %d", (int)(CODE))
#define ASTRO_LOG_TIMER_FIELDS time_t started_seconds; uint16_t started_ms;
#define ASTRO_LOG_TIMER_START() \
  time_t start_seconds; uint16_t start_ms; time_ms(&start_seconds, &start_ms)
#define ASTRO_LOG_TIMER_START_FIELDS(...) time_ms(__VA_ARGS__)
#define ASTRO_LOG_TIMER_END(seconds, milliseconds) \
  time_t seconds; uint16_t milliseconds; time_ms(&seconds, &milliseconds)
#define ASTRO_LOG_TIMER_ELAPSED(end_seconds, start_seconds, end_ms, start_ms) \
  (((end_seconds) - (start_seconds)) * 1000 + (end_ms) - (start_ms))
#else
#define ASTRO_LOG(LEVEL, ...) do { \
  if ((LEVEL) == APP_LOG_LEVEL_ERROR) APP_LOG(APP_LOG_LEVEL_ERROR, "ASTRO_ERROR"); \
  if (0) APP_LOG(LEVEL, __VA_ARGS__); \
} while (0)
#define ASTRO_LOG_CODE(LEVEL, TEXT, CODE) do { \
  if ((LEVEL) == APP_LOG_LEVEL_ERROR) APP_LOG(APP_LOG_LEVEL_ERROR, "ASTRO_ERROR %d", (int)(CODE)); \
  if (0) APP_LOG(LEVEL, TEXT ": %d", (int)(CODE)); \
} while (0)
#define ASTRO_LOG_TIMER_FIELDS
#define ASTRO_LOG_TIMER_START() ((void)0)
#define ASTRO_LOG_TIMER_START_FIELDS(...) ((void)0)
#define ASTRO_LOG_TIMER_END(seconds, milliseconds) ((void)0)
#define ASTRO_LOG_TIMER_ELAPSED(...) 0
#endif
