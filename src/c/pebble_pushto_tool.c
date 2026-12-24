#include <pebble.h>

#include "astro/accuracy.h"
#include "astro/astro.h"
#include "astro/ephemeris.h"
#include "astro/events.h"
#include "astro/passes.h"
#include "catalog/catalog.h"
#include "catalog/catalog_sync.h"
#include "catalog/favorites.h"
#include "logging.h"
#include "services/l10n.h"
#include "services/location.h"
#include "services/persist_keys.h"
#include "services/selection.h"
#include "services/settings.h"
#include "services/visibility.h"
#include "test_sgp4.h"
#include "ui/main_window.h"
#include "util/format.h"
#include "util/pass_alert.h"
#include "util/timer.h"

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEG "\xc2\xb0"
#define PLUS_MINUS "\xc2\xb1"
#define SOLAR_CACHE_SIZE 14
#define BANNER_MS 1500
#define NOTICE_MS 1000
// A phone catalog that is not cached is fetched only after it stayed selected this long.
#define LOAD_HOLD_MS 1000
// Hold Down on a satellite: the element refresh request follows the location request after this.
#define HOLD_REFRESH_DELAY_MS 500
#define OBJECT_REPEAT_DELAY_MS 400
#define OBJECT_REPEAT_MS 200
#define WORKING_THRESHOLD_MS 100
#define WORKING_RENDER_MS 20
#define REFRESH_MIN_MS 1000
#define REFRESH_MAX_MS 60000
#define MANUAL_LOCATION_ACCURACY_M 30
// Rise/set sampling starts after the longest screen transition (CRT open, 250 ms) would end.
#define EVENT_START_MS 300
#define EVENT_START_NO_ANIMATION_MS 20
#define UI_IDLE_RETRY_MS 40
// Satellite pass search (DESIGN section 7.12): evaluations per timer slice, chosen so that a slice
// takes about 20 ms on the emery emulator (about 130 us per evaluation), and the pause between slices.
#define PASS_EVALUATIONS_PER_SLICE 150
// Deep-space orbits cost more per evaluation (0.11 to 0.16 ms for GPS, up to 0.75 ms for a
// geosynchronous orbit with 13-day-old elements, whose resonance integral restarts at the epoch,
// against 0.09 ms for a low orbit): slices of this many keep a slice at 30 ms or less.
#define PASS_EVALUATIONS_PER_SLICE_DEEP 40
#define PASS_SLICE_GAP_MS 1
// A pass search is repeated this often (as the rise/set search is), in seconds.
#define PASS_REPEAT_S 600
// Slack added to a countdown timer so that it fires just after the second or minute boundary.
#define COUNTDOWN_SLACK_MS 15
// Idle neighbour prefetch: wait while the app is busy, and yield between computations.
#define PREFETCH_RETRY_MS UI_IDLE_RETRY_MS
#define PREFETCH_NEXT_MS 1
#define PREFETCH_NO_ANIMATION_MS 100
/* Native apps have a 2 KB stack, and an overflow inside a syscall (such as the ephemeris
 * resource reads) reboots the watch (issue #66). Keep large or one-off frames out of the
 * paths that reach those reads. */
#define NOINLINE __attribute__((noinline))

typedef struct {
  bool valid;
  time_t calculated;
  AstroBodyPosition position;
} PositionCache;

typedef struct {
  AstroEventPositions positions;
  AstroObserver observer;
  time_t requested;
  ASTRO_LOG_TIMER_FIELDS
  uint8_t sample;
  bool deferred_logged;
  bool moving;
  bool sun;
  bool moon;
} EventJob;

typedef struct {
  bool ignored_altitude;
  bool skipped_altitude;
} FilterNotices;

typedef struct {
  CatalogObject object;
  AstroBodyPosition position;
  time_t calculated;
  uint16_t index;
  bool position_known;
  FilterNotices notices;
} ObjectSearch;

typedef enum {
  SEARCH_MATCH,
  SEARCH_NO_MATCH,
  SEARCH_PENDING,
  SEARCH_FAILED,
  SEARCH_CATALOG_UNAVAILABLE,
} SearchStatus;

static Settings s_settings;
static AstroEphemeris s_ephemeris;
static bool s_ephemeris_ready;
static bool s_catalogs_ready;
static bool s_ui_ready;
static Catalog s_catalog;
static CatalogObject s_object;
// Catalog navigation runs serially; shared scratch keeps large objects off the app stack.
static ObjectSearch s_search;
static uint8_t s_catalog_index;
// The catalog the user last selected with Select: the open one, or one waiting to be fetched.
static uint8_t s_cursor_index;
static int8_t s_cursor_direction;
static AppTimer *s_load_timer;
// Satellites (#106): the timer that asks for blob 1 once an object stayed current for
// LOAD_HOLD_MS, and whether that request is in flight.
static AppTimer *s_elements_timer;
static bool s_elements_busy;
static AppTimer *s_hold_refresh_timer;  // hold Down: the refresh request after the location one
static bool s_elements_refresh_sent;  // a refresh (mask 0x04) was sent since the object changed
#if defined(ASTRO_DEBUG)
static bool s_elements_requested;  // a request was sent since the object changed
#endif
// What the current satellite shows (catalog.h), kept by calculate_position_now; CATALOG_SAT_OK
// for any other object.
static CatalogSatelliteState s_satellite_state;
static bool s_loading_banner;
static uint16_t s_object_index;
static bool s_object_valid;
static PositionCache s_solar_cache[SOLAR_CACHE_SIZE];
static PositionCache s_current;
static AstroHorizontal s_horizontal;
static bool s_horizontal_valid;
static bool s_had_position_error;
static AstroEvent s_event;
static bool s_event_valid;
static time_t s_event_calculated;
static AppTimer *s_event_timer;
static AppTimer *s_prefetch_timer;
static AppTimer *s_refresh_timer;
// Per-axis static error, total error (static plus mean drift over the refresh interval) and rate of
// the shown position, in degrees and degrees/s; whether the error is shown next to the caption.
static double s_error_az_deg, s_error_alt_deg, s_rate_az_deg_s, s_rate_alt_deg_s;
static double s_total_az_deg, s_total_alt_deg;
static bool s_label_az, s_label_alt;
static bool s_error_valid;
static uint32_t s_error_refresh_ms = 60000;
static uint32_t s_refresh_interval_ms = 60000;
static EventJob s_event_job;
// The next-pass search of the current satellite (DESIGN section 7.12): the running search, its
// result and when it was requested. The footer shows the result for as long as it is valid.
#if defined(ASTRO_SATELLITES)
typedef struct {
  ASTRO_LOG_TIMER_FIELDS
  time_t requested;
  uint32_t slices;
} PassJob;
static AstroPassSearch s_pass_search;
static AstroPass s_pass;
static PassJob s_pass_job;
static bool s_pass_valid;
static time_t s_pass_calculated;
static double s_pass_start_jd;
static AppTimer *s_pass_timer;
static PassAlert s_pass_alert;
#endif
static AppTimer *s_banner_timer;
static AppTimer *s_flashlight_timer;
static AppTimer *s_save_timer;
static AppTimer *s_repeat_timer;
static AppTimer *s_step_timer;
static int8_t s_repeat_direction;
static int8_t s_step_direction;
static uint16_t s_step_repeat_ms;
static bool s_working;
/* Drawing must happen before a blocking calculation, so older CPUs assume uncached Solar System
 * steps are slow; faster watches show the indicator only after measuring a slow one. */
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
static bool s_slow_positions = false;
#else
static bool s_slow_positions = true;
#endif
static bool s_search_yield;
static bool s_event_deferred;
static bool s_search_calculated;
static bool s_banner_active;
static bool s_banner_controls;
static bool s_selection_after_banner;

static bool precise_display(void) {
#if defined(ASTRO_LOW_MEMORY)
  return false;
#else
  return s_settings.precise;
#endif
}
static bool s_filter_notice_acknowledged;
// Whether storage holds "notice pending" (false, written by show_filter_banner).
static bool s_filter_notice_pending_saved;
static bool s_filter_notice_active;
static bool s_flashlight_on;
static char s_banner_message[128];
static bool s_weather_valid;
static int32_t s_temperature_dc;
static uint8_t s_temperature_unit;
static uint32_t s_weather_expires;
static ScreenState s_screen;

static void update_display(void);
static void calculate_position(bool force);
static void schedule_event(void);
static void schedule_refresh(void);
static void refresh_elements_if_stale(void);
static void show_selection_banner(void);
static void click_provider(void *context);
static void request_step(int direction, uint16_t repeat_ms);
static void deferred_step(void *context);

static bool clock_valid(time_t now) {
  return now >= 946684800;
}

static bool weather_available(time_t now) {
  return s_settings.use_weather && s_weather_valid && clock_valid(now) &&
         (uint64_t)now < s_weather_expires;
}

static double temperature_c(time_t now) {
  return weather_available(now) ? s_temperature_dc / 10.0 : 10.0;
}

static void format_time(char *buffer, size_t size, time_t value) {
  format_clock(buffer, size, localtime(&value), clock_is_24h_style());
}

static void format_angle(char *buffer, size_t size, double angle, bool azimuth) {
  unsigned decimals = precise_display() ? 2 : 1;
  size_t length = azimuth ? format_fixed_wrapped(buffer, size, angle, decimals, 360) :
                            format_fixed(buffer, size, angle, decimals);
  snprintf(buffer + length, size - length, DEG);
}

static void format_angle_placeholder(char *buffer, size_t size) {
  size_t length = format_placeholder(buffer, size, precise_display() ? 2 : 1);
  snprintf(buffer + length, size - length, DEG);
}

/* The estimated error, such as "(±0.025)", when it exceeds half the last digit: an upper-bound
 * budget that includes the drift between refreshes, within which the last digit may change. */
static void set_marker(char *buffer, size_t size, bool label, double total_deg) {
  buffer[0] = '\0';
  if (label) {
    const char *text = astro_error_text(total_deg);
    snprintf(buffer, size, text[0] == '>' ? "(%s)" : "(" PLUS_MINUS "%s)", text);
  }
}

static void format_banner_coordinates(char *buffer, size_t size,
                                      const AstroHorizontal *horizontal, bool satellite) {
  char azimuth[8], altitude[8];
  format_fixed_wrapped(azimuth, sizeof(azimuth), horizontal->azimuth_deg, 0, 360);
  format_fixed(altitude, sizeof(altitude), horizontal->altitude_deg, 0);
  snprintf(buffer, size, "%s %s" DEG "  %s %s" DEG,
           l10n(STR_AZ), azimuth,
           l10n(satellite ? STR_EL : STR_ALT), altitude);
}

static void append_banner_magnitude(char *buffer, size_t size, double magnitude) {
  char formatted[16];
  size_t length = strlen(buffer);
  if (length >= size) return;
  format_fixed(formatted, sizeof(formatted), magnitude, 1);
  snprintf(buffer + length, size - length, "  MAG %s", formatted);
}

/* Whether a provider is the satellite catalog's. Constant false where satellites are not
 * supported, so the compiler drops the satellite code of the 64 KB platforms. */
static bool is_satellite(uint8_t provider) {
  return astro_satellites_supported() && provider == CATALOG_SATELLITE;
}

// Objects read through Favorites keep their source catalog's provider (CatalogObject.provider).
static unsigned position_validity(const CatalogObject *object) {
  // Satellites move too fast to reuse a position: every refresh calculates one (SGP4 takes about
  // 85 us), so there is no cache.
  if (is_satellite(object->provider)) return 0;
  if (object->provider == CATALOG_FIXED) return 3600;
  return object->body_kind == ASTRO_MOON ? 10 : 60;
}

// The ephemeris, or NULL when its resources did not load.
static AstroEphemeris *ephemeris(void) {
  return s_ephemeris_ready ? &s_ephemeris : NULL;
}

// The cached position of Solar System entry `index` of `catalog`, or NULL if it has no slot.
static PositionCache *solar_cache_slot(const Catalog *catalog, uint32_t index) {
  return catalog == &s_catalog && catalog->provider == CATALOG_SOLAR_SYSTEM &&
         index < SOLAR_CACHE_SIZE ? &s_solar_cache[index] : NULL;
}

static bool solar_cached(const PositionCache *cache, const CatalogObject *object, time_t now) {
  return cache->valid && now >= cache->calculated &&
         now - cache->calculated < (time_t)position_validity(object);
}

/* The UTC Julian date a position is calculated for. A satellite crosses the sky at up to a degree
 * a second, so its time has milliseconds; everything else uses whole seconds. */
static double position_jd(const CatalogObject *object, time_t now) {
  if (!is_satellite(object->provider)) return astro_julian_day(now);
  time_t seconds;
  uint16_t milliseconds;
  time_ms(&seconds, &milliseconds);
  return astro_julian_day(seconds) + milliseconds / 86400000.0;
}

static bool apparent_for(const Catalog *catalog, const CatalogObject *object,
                         uint16_t index, time_t now, AstroBodyPosition *result) {
  if (!clock_valid(now)) return false;
  PositionCache *cache = solar_cache_slot(catalog, index);
  if (cache && solar_cached(cache, object, now)) {
    *result = cache->position;
    return true;
  }
  time_t start_s, end_s;
  uint16_t start_ms, end_ms;
  time_ms(&start_s, &start_ms);
  if (!catalog_apparent(catalog, object, ephemeris(), astro_julian_tt(position_jd(object, now)),
                        result)) {
    return false;
  }
  if (cache) {
    time_ms(&end_s, &end_ms);
    if ((end_s - start_s) * 1000 + end_ms - start_ms > WORKING_THRESHOLD_MS) s_slow_positions = true;
    *cache = (PositionCache){.valid = true, .calculated = now, .position = *result};
  }
  return true;
}

static void calculate_horizontal(time_t now);
static void calculate_error(void);

/* A satellite's position and rates, in one function of its own so that none of its locals sit
 * under the ephemeris reads of the other objects (the stack, DESIGN §12.2). No position cache: SGP4
 * runs at every refresh, at the time with milliseconds (position_jd). The rate comes from the
 * position a second later, since a satellite moves among the stars. */
static NOINLINE void calculate_satellite(time_t now) {
  AstroBodyPosition position;
  AstroObserver observer;
  AstroHorizontal later;
  double jd_utc = position_jd(&s_object, now);
  s_satellite_state = catalog_satellite_state(&s_catalog, &s_object, jd_utc, NULL);
  s_current.valid = false;
  if (s_satellite_state != CATALOG_SAT_OK) return;  // not an error: the screen says why
  if (!catalog_satellite_position(&s_catalog, &s_object, astro_julian_tt(jd_utc), &position)) {
    if (!s_had_position_error) {
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not compute satellite %s", s_object.id);
      s_had_position_error = true;
    }
    return;
  }
  s_had_position_error = false;
  s_current = (PositionCache){.valid = true, .calculated = now, .position = position};
  if (!location_observer(&observer)) return;
  s_horizontal_valid = astro_horizontal(jd_utc, &observer, &position.equatorial,
                                        s_settings.refraction, temperature_c(now), &s_horizontal);
  if (!s_horizontal_valid) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not compute satellite horizontal coordinates");
    return;
  }
  double next_jd = jd_utc + 1.0 / 86400.0;
  if (catalog_satellite_position(&s_catalog, &s_object, astro_julian_tt(next_jd), &position) &&
      astro_horizontal(next_jd, &observer, &position.equatorial, s_settings.refraction,
                       temperature_c(now), &later)) {
    double daz = astro_fabs(later.azimuth_deg - s_horizontal.azimuth_deg);
    s_rate_az_deg_s = daz > 180 ? 360 - daz : daz;
    s_rate_alt_deg_s = astro_fabs(later.altitude_deg - s_horizontal.altitude_deg);
  }
}

static void calculate_position_now(bool force) {
  time_t now = time(NULL);
  s_horizontal_valid = false;
  s_rate_az_deg_s = 0;
  s_rate_alt_deg_s = 0;
  s_satellite_state = CATALOG_SAT_OK;
  if (!s_object_valid || !clock_valid(now)) return;
  if (is_satellite(s_catalog.provider)) {
    calculate_satellite(now);
    return;
  }
  unsigned interval = position_validity(&s_object);
  if (force || !s_current.valid || now < s_current.calculated ||
      now - s_current.calculated >= (time_t)interval) {
    AstroBodyPosition result;
    if (!apparent_for(&s_catalog, &s_object, s_object_index, now, &result)) {
      s_current.valid = false;
      if (!s_had_position_error) {
        ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not compute %s", s_object.id);
        s_had_position_error = true;
      }
      return;
    }
    if (result.outside_minor_epochs && !s_had_position_error) {
      ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Minor-planet elements are outside their date range");
    }
    s_had_position_error = result.outside_minor_epochs;
    s_current = (PositionCache){.valid = true, .calculated = now, .position = result};
  }
  calculate_horizontal(now);
}

/* Separate from the position calculation so its locals are not on the stack during
 * ephemeris resource reads. */
static NOINLINE void calculate_horizontal(time_t now) {
  AstroObserver observer;
  if (location_observer(&observer)) {
    s_horizontal_valid = astro_horizontal(astro_julian_day(now), &observer,
      &s_current.position.equatorial, s_settings.refraction, temperature_c(now), &s_horizontal);
    if (!s_horizontal_valid) {
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not compute horizontal coordinates");
    } else {
      AstroHorizontal later;
      if (astro_horizontal(astro_julian_day(now) + 1.0 / 86400.0, &observer,
          &s_current.position.equatorial, s_settings.refraction, temperature_c(now), &later)) {
        double daz = astro_fabs(later.azimuth_deg - s_horizontal.azimuth_deg);
        if (daz > 180) daz = 360 - daz;
        s_rate_az_deg_s = daz;
        s_rate_alt_deg_s = astro_fabs(later.altitude_deg - s_horizontal.altitude_deg);
      }
    }
  }
}

// Forgets the shown labels, so the next position decides them without hysteresis.
static void reset_label_history(void) {
  s_label_az = false;
  s_label_alt = false;
  s_error_valid = false;
}

/* Separate from the horizontal calculation so the error input stays off the ephemeris stack path. */
static NOINLINE void calculate_error(void) {
  AstroErrorInput input = {
    .distance_au = s_current.position.equatorial.distance_au,
    .altitude_deg = s_horizontal.altitude_deg,
    .refraction = s_settings.refraction,
    .rate_az_deg_s = s_rate_az_deg_s,
    .rate_alt_deg_s = s_rate_alt_deg_s,
  };
  if (s_object.provider == CATALOG_FIXED) {
    input.path = ASTRO_PATH_FIXED;
  } else if (is_satellite(s_object.provider)) {
    input.path = ASTRO_PATH_SATELLITE;
    input.element_age_days = s_current.position.element_age_days;
    input.deep_space = catalog_satellite_is_deep();
  } else {
    switch (s_object.body_kind) {
      case ASTRO_SUN: input.path = ASTRO_PATH_SUN; break;
      case ASTRO_MOON: input.path = ASTRO_PATH_MOON; break;
      case ASTRO_PLANET: input.path = ASTRO_PATH_PLANET; break;
      case ASTRO_PLUTO: input.path = ASTRO_PATH_PLUTO; break;
      default:
        input.path = ASTRO_PATH_MINOR;
        input.element_age_days = s_current.position.element_age_days;
        break;
    }
  }
  // The phone sends 0 for a manual location.
  uint32_t accuracy_m = location_accuracy_m();
  input.location_accuracy_m = accuracy_m ? accuracy_m : MANUAL_LOCATION_ACCURACY_M;
  AstroError error;
  astro_error_estimate(&input, &error);
  s_error_az_deg = error.az_deg;
  s_error_alt_deg = error.alt_deg;
  double res_deg = precise_display() ? 0.01 : 0.1;
  uint32_t az_ms = astro_refresh_ms(res_deg, error.az_deg, s_rate_az_deg_s);
  uint32_t alt_ms = astro_refresh_ms(res_deg, error.alt_deg, s_rate_alt_deg_s);
  s_total_az_deg = astro_total_error(error.az_deg, s_rate_az_deg_s, az_ms);
  s_total_alt_deg = astro_total_error(error.alt_deg, s_rate_alt_deg_s, alt_ms);
  s_label_az = astro_error_label(error.az_deg, s_total_az_deg, res_deg, s_label_az);
  s_label_alt = astro_error_label(error.alt_deg, s_total_alt_deg, res_deg, s_label_alt);
  s_error_refresh_ms = az_ms < alt_ms ? az_ms : alt_ms;
  s_error_valid = true;
}

static void calculate_position(bool force) {
  calculate_position_now(force);
  if (s_horizontal_valid) {
    calculate_error();
  } else {
    reset_label_history();
  }
  schedule_refresh();
}

static bool position_at(void *context, double jd_utc, AstroEquatorial *position) {
  (void)context;
  AstroBodyPosition result;
  if (!catalog_apparent(&s_catalog, &s_object, ephemeris(),
                        astro_julian_tt(jd_utc), &result)) {
    return false;
  }
  *position = result.equatorial;
  return true;
}

/* Background work must not run inside a transition animation: the app is single-threaded and
 * a long computation drops frames. Re-arm the timer until the transition has finished. */
static bool defer_while_animating(AppTimer **timer, AppTimerCallback callback) {
  if (!ui_transition_active()) return false;
  *timer = app_timer_register(UI_IDLE_RETRY_MS, callback, NULL);
  if (*timer) return true;
  ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not defer work past a transition");
  return false;
}

#if defined(ASTRO_SATELLITES)
static void pass_callback(void *context);

static bool pass_busy(void) {
  return s_pass_timer != NULL;
}

static void pass_cancel(void) {
  cancel_timer(&s_pass_timer);
  s_pass_valid = false;
  pass_alert_reset(&s_pass_alert);
}

static FormatPassText pass_text(void) {
  return (FormatPassText){
    .aos = l10n(STR_AOS), .los = l10n(STR_LOS), .in = l10n(STR_IN),
    .no_pass = l10n(STR_NO_PASS), .within_next = l10n(STR_WITHIN_NEXT), .days = l10n(STR_DAYS),
    .day_short = l10n(STR_DAY_SHORT), .hour_short = l10n(STR_HOUR_SHORT),
  };
}

/* The event the footer counts down to at `jd_now`: the LOS while the satellite is above the horizon
 * (a pass under way at the search, or the AOS has passed since), else the AOS. False when there is
 * no countdown to show. A search finished before the AOS needs no new search at the AOS: the LOS
 * it found is the next event. */
static bool pass_target(double jd_now, bool *above, double *target_jd) {
  if (!s_pass_valid || (s_pass.kind != ASTRO_PASS_ABOVE && s_pass.kind != ASTRO_PASS_NEXT) ||
      jd_now >= s_pass.los_jd_utc) {
    return false;
  }
  *above = s_pass.kind == ASTRO_PASS_ABOVE || jd_now >= s_pass.aos_jd_utc;
  *target_jd = *above ? s_pass.los_jd_utc : s_pass.aos_jd_utc;
  return true;
}

static double pass_unix(double jd) {
  return (jd - 2440587.5) * 86400.0;
}

/* The footer's next-pass text and its shorter forms for the fit the main window decides on (DESIGN
 * section 9.4). Not inlined: the two local times stay off the stack of update_display. */
static NOINLINE void pass_footer(time_t now) {
  if (!s_pass_valid) return;
  FormatPassText text = pass_text();
  char *event = s_screen.event;
  char (*alt)[sizeof(s_screen.event_alt[0])] = s_screen.event_alt;
  switch (s_pass.kind) {
    case ASTRO_PASS_NEVER_RISES:
      snprintf(event, sizeof(s_screen.event), "%s", l10n(STR_NEVER_RISES));
      return;
    case ASTRO_PASS_GEOSYNCHRONOUS:
      snprintf(event, sizeof(s_screen.event), "%s", l10n(STR_GEOSYNCHRONOUS));
      return;
    case ASTRO_PASS_NONE:
      format_pass_none(event, sizeof(s_screen.event), &text, s_pass.window_days, 0);
      format_pass_none(alt[0], sizeof(s_screen.event_alt[0]), &text, s_pass.window_days, 1);
      format_pass_none(alt[1], sizeof(s_screen.event_alt[1]), &text, s_pass.window_days, 2);
      return;
    case ASTRO_PASS_FAILED:
      return;
    case ASTRO_PASS_ABOVE:
    case ASTRO_PASS_NEXT:
      break;
  }
  bool above;
  double target_jd;
  if (!pass_target(astro_julian_day(now), &above, &target_jd)) return;
  double target = pass_unix(target_jd);
  long remaining = (long)astro_floor(target - (double)now);
  // The clock form rounds to the nearest minute, as the rise/set times do.
  time_t event_time = (time_t)astro_floor(target + 30.0);
  struct tm now_tm, event_tm;
  struct tm *local = localtime(&now);
  if (!local) return;
  now_tm = *local;
  local = localtime(&event_time);
  if (!local) return;
  event_tm = *local;
  bool is_24h = clock_is_24h_style();
  format_pass(event, sizeof(s_screen.event), &text, above, remaining, &now_tm, &event_tm, is_24h, 0);
  format_pass(alt[0], sizeof(s_screen.event_alt[0]), &text, above, remaining, &now_tm, &event_tm,
              is_24h, 1);
  if (!strcmp(event, alt[0])) alt[0][0] = '\0';  // no shorter form (a clock time)
  // The pass's maximum elevation goes on the right until the LOS, unless the peak is behind.
  if (!s_pass.peak_passed) {
    format_pass_max(s_screen.magnitude, sizeof(s_screen.magnitude),
                    s_pass.max_elevation / ASTRO_DEG);
    s_screen.magnitude_is_max = true;
  }
}

/* Milliseconds until the footer's countdown changes by itself, or 0 if it shows none. It also
 * wakes every second in the last hour before the peak, which the alert checks (a pass may last
 * longer than the hour of LOS countdown that is counted by the second). */
static uint32_t pass_change_ms(void) {
  time_t seconds;
  uint16_t milliseconds;
  time_ms(&seconds, &milliseconds);
  bool above;
  double target_jd;
  if (!s_settings.show_event || !pass_target(astro_julian_day(seconds), &above, &target_jd)) {
    return 0;
  }
  long remaining = (long)astro_floor(pass_unix(target_jd) - (double)seconds);
  uint32_t delay = format_pass_change_ms(above, remaining, milliseconds) + COUNTDOWN_SLACK_MS;
  if (!s_pass.peak_passed) {
    long to_peak = (long)astro_floor(pass_unix(s_pass.peak_jd_utc) - (double)seconds);
    if (to_peak >= 0 && to_peak < 3600) {
      uint32_t peak_delay = format_pass_change_ms(true, to_peak, milliseconds) + COUNTDOWN_SLACK_MS;
      if (peak_delay < delay) delay = peak_delay;
    }
  }
  return delay;
}

/* Starts a search from `now` for the current satellite, without touching the result on show: a
 * search that repeats an earlier one replaces it when it is done. No search without usable elements
 * or a location. */
static NOINLINE void pass_start(time_t now) {
  const AstroSgp4State *state;
  const AstroSatElements *elements;
  double limit_days, jd = astro_julian_day(now);
  AstroObserver observer;
  cancel_timer(&s_pass_timer);
  if (catalog_satellite_state(&s_catalog, &s_object, jd, NULL) != CATALOG_SAT_OK ||
      !catalog_satellite_propagator(&state, &elements, &limit_days) ||
      !location_observer(&observer)) {
    s_pass_valid = false;
    return;
  }
  astro_pass_begin(&s_pass_search, state, elements, limit_days, &observer, jd);
  s_pass_job.requested = now;
  s_pass_job.slices = 0;
  ASTRO_LOG_TIMER_START_FIELDS(&s_pass_job.started_seconds, &s_pass_job.started_ms);
  s_pass_timer = app_timer_register(
      s_settings.animations ? EVENT_START_MS : EVENT_START_NO_ANIMATION_MS, pass_callback, NULL);
  if (!s_pass_timer) {
    s_pass_valid = false;
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule pass search");
  }
}

/* One slice of the search. The slices are timer callbacks like the rise/set samples, so buttons and
 * the refresh run between them; a transition or a banner holds the search back. */
static NOINLINE void pass_callback(void *context) {
  (void)context;
  s_pass_timer = NULL;
  if (s_banner_active) {
    s_event_deferred = true;  // restarted when the banner closes (schedule_event)
    ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Pass search held by banner (slice %u)",
              (unsigned)s_pass_job.slices);
    return;
  }
  if (defer_while_animating(&s_pass_timer, pass_callback)) return;
  // The propagator is shared with every position calculation: it must still be this satellite's.
  const AstroSgp4State *state;
  const AstroSatElements *elements;
  double limit_days;
  if (catalog_satellite_state(&s_catalog, &s_object, astro_julian_day(time(NULL)), NULL) !=
          CATALOG_SAT_OK ||
      !catalog_satellite_propagator(&state, &elements, &limit_days) ||
      state != s_pass_search.sgp4) {
    s_pass_valid = false;
    ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Pass search dropped: the elements changed");
    return;
  }
  ASTRO_LOG_TIMER_START();
  bool done = astro_pass_step(&s_pass_search, s_pass_search.sgp4->deep ?
                                              PASS_EVALUATIONS_PER_SLICE_DEEP :
                                              PASS_EVALUATIONS_PER_SLICE);
  ASTRO_LOG_TIMER_END(end_seconds, end_ms);
  s_pass_job.slices++;
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Pass slice: %ld ms",
            (long)ASTRO_LOG_TIMER_ELAPSED(end_seconds, start_seconds, end_ms, start_ms));
  if (!done) {
    s_pass_timer = app_timer_register(PASS_SLICE_GAP_MS, pass_callback, NULL);
    if (!s_pass_timer) {
      s_pass_valid = false;
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule next pass slice");
    }
    return;
  }
  s_pass = *astro_pass_result(&s_pass_search);
  s_pass_valid = true;
  s_pass_calculated = s_pass_job.requested;
  s_pass_start_jd = s_pass_search.start_jd_utc;
  ASTRO_LOG_TIMER_END(finished_seconds, finished_ms);
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG,
            "Pass: kind %d, %lu evals, %lu slices, %ld ms, aos %ld los %ld win %ld",
            (int)s_pass.kind, (unsigned long)astro_pass_evaluations(&s_pass_search),
            (unsigned long)s_pass_job.slices,
            (long)ASTRO_LOG_TIMER_ELAPSED(finished_seconds, s_pass_job.started_seconds,
                                          finished_ms, s_pass_job.started_ms),
            (long)pass_unix(s_pass.aos_jd_utc), (long)pass_unix(s_pass.los_jd_utc),
            (long)(s_pass.window_days * 86400.0));
  // A second line: one log message is cut at about 90 characters.
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Pass peak: %ld, max %ld",
            s_pass.peak_passed ? 0L : (long)pass_unix(s_pass.peak_jd_utc),
            s_pass.peak_passed ? -1L : (long)astro_lround(s_pass.max_elevation / ASTRO_DEG * 100.0));
  schedule_refresh();
  update_display();
}

/* Repeats the search when it is due, while the satellite stays current: as soon as the LOS has
 * passed, when a window with no pass has ended, and every PASS_REPEAT_S like rise/set. The shown
 * result stays until the new one is done, except after the LOS (no stale countdown). */
static void pass_maintain(time_t now) {
  if (s_pass_timer || s_event_deferred) return;
  if (!s_settings.show_event || !s_object_valid || !clock_valid(now) ||
      s_satellite_state != CATALOG_SAT_OK) {
    s_pass_valid = false;
    return;
  }
  bool due = !s_pass_valid;
  if (s_pass_valid) {
    double jd = astro_julian_day(now);
    bool over = (s_pass.kind == ASTRO_PASS_ABOVE || s_pass.kind == ASTRO_PASS_NEXT) &&
                jd >= s_pass.los_jd_utc;
    bool window_end = s_pass.kind == ASTRO_PASS_NONE && jd >= s_pass_start_jd + s_pass.window_days;
    bool periodic = s_pass.kind != ASTRO_PASS_NEVER_RISES &&
                    s_pass.kind != ASTRO_PASS_GEOSYNCHRONOUS &&
                    (now < s_pass_calculated || now - s_pass_calculated >= PASS_REPEAT_S);
    if (over) s_pass_valid = false;
    due = over || window_end || periodic;
  }
  if (due) pass_start(now);
}

/* Vibrates when the AOS countdown of the shown satellite's pass crosses 5 minutes, 1 minute and 0,
 * and at the peak of the pass (DESIGN section 7.12). Called at every refresh and minute tick, which
 * come every second in the last hour before the AOS and the peak (pass_change_ms). It tracks the
 * pass only while it is the one on the main screen; otherwise the next check starts again, so that
 * coming back to it, a new search or a clock change does not fire a late alert (util/pass_alert.h).
 * A pass under way at its search (ABOVE) has no AOS; a peak behind has no alert. */
static NOINLINE void pass_alert_poll(time_t now) {
  bool next = s_pass_valid && s_pass.kind == ASTRO_PASS_NEXT;
  bool above = s_pass_valid && s_pass.kind == ASTRO_PASS_ABOVE;
  bool peak = (next || above) && !s_pass.peak_passed;
  if (!s_settings.show_event || !(next || peak) || !s_object_valid ||
      !is_satellite(s_catalog.provider) || !clock_valid(now) || !ui_main_window_is_top()) {
    pass_alert_reset(&s_pass_alert);
    return;
  }
  double aos_unix = pass_unix(s_pass.aos_jd_utc), peak_unix = pass_unix(s_pass.peak_jd_utc);
  int threshold = pass_alert_check(&s_pass_alert, now, next ? &aos_unix : NULL,
                                   peak ? &peak_unix : NULL);
  if (threshold == PASS_ALERT_NONE) return;
  if (threshold == PASS_ALERT_PEAK) {
    if (!s_settings.pass_alerts) {
      ASTRO_LOG(APP_LOG_LEVEL_INFO, "Pass alert peak skipped: setting off");
    } else if (quiet_time_is_active()) {
      ASTRO_LOG(APP_LOG_LEVEL_INFO, "Pass alert peak skipped: Quiet Time");
    } else {
      ASTRO_LOG(APP_LOG_LEVEL_INFO, "Pass alert: peak");
      // A subtle double pulse: on, off, on.
      static const uint32_t s_peak_pulse[] = {80, 120, 80};
      vibes_enqueue_custom_pattern(
          (VibePattern){.durations = s_peak_pulse, .num_segments = ARRAY_LENGTH(s_peak_pulse)});
    }
    return;
  }
  if (!s_settings.pass_alerts) {
    ASTRO_LOG(APP_LOG_LEVEL_INFO, "Pass alert %d s skipped: setting off", threshold);
  } else if (quiet_time_is_active()) {
    ASTRO_LOG(APP_LOG_LEVEL_INFO, "Pass alert %d s skipped: Quiet Time", threshold);
  } else {
    ASTRO_LOG(APP_LOG_LEVEL_INFO, "Pass alert: %d s", threshold);
    if (threshold > 0) vibes_short_pulse(); else vibes_long_pulse();
  }
}
#else
static inline bool pass_busy(void) { return false; }
static inline void pass_cancel(void) {}
static inline void pass_start(time_t now) { (void)now; }
static inline void pass_maintain(time_t now) { (void)now; }
static inline void pass_footer(time_t now) { (void)now; }
static inline void pass_alert_poll(time_t now) { (void)now; }
static inline uint32_t pass_change_ms(void) { return 0; }
#endif

static void event_callback(void *context) {
  (void)context;
  s_event_timer = NULL;
  if (s_banner_active) {
    // A banner opened mid-job; restart when it closes (see schedule_event).
    s_event_deferred = true;
    ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Rise/set held by banner (sample %u)",
              (unsigned)s_event_job.sample);
    return;
  }
  if (defer_while_animating(&s_event_timer, event_callback)) {
    if (!s_event_job.deferred_logged) {
      s_event_job.deferred_logged = true;
      ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Rise/set deferred by transition (sample %u)",
                (unsigned)s_event_job.sample);
    }
    return;
  }
  if (s_event_job.moving && s_event_job.sample < ASTRO_EVENT_SAMPLES) {
    unsigned index = s_event_job.sample++;
    double jd = s_event_job.positions.start_jd_utc + index * ASTRO_EVENT_SAMPLE_DAYS;
    ASTRO_LOG_TIMER_START();
    bool sampled = position_at(NULL, jd, &s_event_job.positions.positions[index]);
    ASTRO_LOG_TIMER_END(sample_end_seconds, sample_end_ms);
    ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Rise/set sample %u: %ld ms", (unsigned)index,
              (long)ASTRO_LOG_TIMER_ELAPSED(sample_end_seconds, start_seconds,
                                            sample_end_ms, start_ms));
    if (!sampled) {
      s_event_calculated = time(NULL);
      ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Could not calculate rise/set position");
      update_display();
      return;
    }
    if (s_event_job.sample < ASTRO_EVENT_SAMPLES) {
      s_event_timer = app_timer_register(1, event_callback, NULL);
      if (!s_event_timer) {
        s_event_calculated = time(NULL);
        ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule next rise/set sample");
      }
      return;
    }
  }
  AstroPositionAt event_position = s_event_job.moving ? astro_event_interpolate : position_at;
  void *event_context = s_event_job.moving ? &s_event_job.positions : NULL;
  s_event_valid = astro_next_event(s_event_job.positions.start_jd_utc, &s_event_job.observer,
                                   event_position, event_context, s_event_job.moving,
                                   s_event_job.sun, s_event_job.moon, &s_event);
  ASTRO_LOG_TIMER_END(end_seconds, end_ms);
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Rise/set calculation: %ld ms",
          (long)ASTRO_LOG_TIMER_ELAPSED(end_seconds, s_event_job.started_seconds,
                                        end_ms, s_event_job.started_ms));
  s_event_calculated = s_event_job.requested;
  if (!s_event_valid) ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Could not calculate next rise/set");
  update_display();
}

static void schedule_event(void) {
  cancel_timer(&s_event_timer);
  s_event_valid = false;
  pass_cancel();
  // Rise/set samples block between held steps, so wait until navigation stops. Only
  // the main screen shows rise/set, so wait for any banner to close too (#94).
  s_event_deferred = s_repeat_direction != 0 || s_banner_active;
  if (s_event_deferred) return;
  time_t now = time(NULL);
  if (!s_settings.show_event || !s_object_valid || !clock_valid(now)) return;
  // The rise/set search would treat a satellite as a fixed star at its current geocentric place
  // (meaningless): a satellite gets the next-pass search instead (DESIGN section 7.12).
  if (is_satellite(s_catalog.provider)) {
    pass_start(now);
    return;
  }
  AstroObserver observer;
  if (!location_observer(&observer)) return;
  s_event_job = (EventJob){
    .positions.start_jd_utc = astro_julian_day(now),
    .observer = observer,
    .requested = now,
    .moving = s_object.provider == CATALOG_SOLAR_SYSTEM,
    .sun = s_object.provider == CATALOG_SOLAR_SYSTEM && s_object.body_kind == ASTRO_SUN,
    .moon = s_object.provider == CATALOG_SOLAR_SYSTEM && s_object.body_kind == ASTRO_MOON,
  };
  ASTRO_LOG_TIMER_START_FIELDS(&s_event_job.started_seconds, &s_event_job.started_ms);
  s_event_timer = app_timer_register(
      s_settings.animations ? EVENT_START_MS : EVENT_START_NO_ANIMATION_MS, event_callback, NULL);
  if (!s_event_timer) {
    s_event_calculated = now;
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule rise/set calculation");
  }
}

// Label of the current object's type, or "" if the record or its source catalog hides it.
static const char *object_type_label(void) {
  return s_object.type_hidden ? "" : l10n_object_type(s_object.type);
}

// The current object's type icon (ScreenState.type_icon). The Sun and the planets have their own
// icons after the object types; planet index 2 is the Earth.
static uint8_t object_type_icon(void) {
  if (s_object.provider == CATALOG_SOLAR_SYSTEM) {
    if (s_object.body_kind == ASTRO_SUN) return L10N_OBJECT_TYPE_COUNT + 1;
    if (s_object.body_kind == ASTRO_PLANET) {
      return L10N_OBJECT_TYPE_COUNT + 2 + s_object.body_index - (s_object.body_index > 2);
    }
  }
  return s_object.type < L10N_OBJECT_TYPE_COUNT ? s_object.type + 1 : 0;
}

/* Why the current satellite has no position (DESIGN §9.7), or NULL if that is not the reason.
 * "Elements need refresh" is narrower than the former "Orbital elements need refresh" (171 px) in Gothic 18, which fits the 192 px reason line of
 * the widest rectangular screen with satellites (emery); the round screens draw an icon only. */
static const char *satellite_reason(void) {
  if (!is_satellite(s_catalog.provider)) return NULL;
  switch (s_satellite_state) {
    case CATALOG_SAT_OK: return NULL;
    case CATALOG_SAT_TOO_OLD:
      return s_elements_busy ? l10n(STR_LOADING_ELEMENTS) : l10n(STR_ELEMENTS_NEED_REFRESH);
    case CATALOG_SAT_NO_ELEMENTS:
      return s_elements_busy ? l10n(STR_LOADING_ELEMENTS) : l10n(STR_ELEMENTS_NEED_REFRESH);
  }
  return NULL;
}

static void update_display(void) {
  if (!s_ui_ready) return;
  time_t now = time(NULL);
  memset(&s_screen, 0, sizeof(s_screen));
  s_screen.inverted = s_settings.inverted;
  s_screen.precise = precise_display();
  s_screen.flashlight = s_flashlight_on;
  s_screen.animate = s_settings.animations;
  s_screen.reason = "";
  if (s_object_valid) s_screen.type_icon = object_type_icon();
  // The label, coordinates, error markers, rise/set and magnitude share storage with the banner
  // text in ScreenState.
  bool main_text = !s_banner_active;
  if (s_settings.show_time && clock_valid(now)) {
    format_time(s_screen.clock, sizeof(s_screen.clock), now);
  }
  if (weather_available(now)) {
    double degrees = s_temperature_unit ? s_temperature_dc * 9.0 / 50.0 + 32.0 :
                                          s_temperature_dc / 10.0;
    size_t length = format_fixed(s_screen.temperature, sizeof(s_screen.temperature), degrees, 0);
    snprintf(s_screen.temperature + length, sizeof(s_screen.temperature) - length, DEG "%c",
             s_temperature_unit ? 'F' : 'C');
  }
  if (main_text && s_object_valid) {
    // Without a common name, the type label stands in for it unless the catalog hides it.
    const char *shown_name = s_object.name[0] ? s_object.name : object_type_label();
    if (s_settings.label_mode == 0) {
      snprintf(s_screen.label, sizeof(s_screen.label), "%s",
               s_object.id[0] ? s_object.id : shown_name);
    } else if (s_settings.label_mode == 1) {
      snprintf(s_screen.label, sizeof(s_screen.label), "%s",
               s_object.name[0] ? s_object.name : s_object.id[0] ? s_object.id : shown_name);
    } else {
      snprintf(s_screen.label, sizeof(s_screen.label), "%s%s%s", s_object.id,
               s_object.id[0] && shown_name[0] ? ": " : "", shown_name);
#if defined(LARGE_COORDINATE_LAYOUT)
      if (!s_object.name[0] && shown_name[0]) s_screen.label_id_len = strlen(s_object.id);
#endif
    }
  }
  AstroObserver observer;
  bool has_location = location_observer(&observer);
  LocationStatus location = location_status(now);
  s_screen.no_coordinates = !clock_valid(now) || !has_location ||
                            !s_horizontal_valid || !s_horizontal.azimuth_defined;
  if (!s_object_valid && s_catalog.provider == CATALOG_FAVORITES) {
    // Empty Favorites: the title and what to do, in place of an object.
    if (main_text) snprintf(s_screen.label, sizeof(s_screen.label), "%s", s_catalog.title);
    s_screen.reason = l10n(STR_FAV_EMPTY);
    s_screen.reason_short = l10n(STR_FAV_EMPTY_SHORT);
  } else if (!has_location && (location == LOCATION_ACQUIRING || location == LOCATION_MISSING)) {
    if (location != LOCATION_ACQUIRING || s_refresh_interval_ms != 1000 || now % 2 == 0) {
      s_screen.icon = STATUS_ICON_LOCATION;
    }
    s_screen.reason = l10n(STR_NO_GPS);
  } else if (!has_location && location == LOCATION_ERROR) {
    s_screen.icon = STATUS_ICON_LOCATION_PROBLEM;
    s_screen.reason = location_denied() ? l10n(STR_LOCATION_DENIED) : l10n(STR_NO_GPS);
  } else if (!clock_valid(now)) {
    s_screen.icon = STATUS_ICON_CLOCK;
    s_screen.reason = l10n(STR_CLOCK_UNSET);
  } else if (!s_catalogs_ready || !s_object_valid || (has_location && !s_current.valid)) {
    s_screen.icon = STATUS_ICON_WARNING;
    const char *sat_reason = s_object_valid ? satellite_reason() : NULL;
    s_screen.reason = sat_reason ? sat_reason : l10n(STR_POSITION_UNAVAILABLE);
  } else if (location == LOCATION_WARNING) {
    s_screen.icon = STATUS_ICON_WARNING;
  } else if (location == LOCATION_ACQUIRING || location == LOCATION_MISSING) {
    s_screen.icon = STATUS_ICON_LOCATION;
    s_screen.reason = l10n(STR_NO_GPS);
  }
  if (s_horizontal_valid && !s_horizontal.azimuth_defined) s_screen.icon = STATUS_ICON_WARNING;
  if (main_text) {
#if defined(ASTRO_SATELLITES)
    s_screen.satellite = s_object_valid && is_satellite(s_catalog.provider);
#endif
    if (s_horizontal_valid && s_horizontal.azimuth_defined) {
      format_angle(s_screen.azimuth, sizeof(s_screen.azimuth), s_horizontal.azimuth_deg, true);
      if (s_error_valid) {
        set_marker(s_screen.az_marker, sizeof(s_screen.az_marker), s_label_az, s_total_az_deg);
      }
    } else {
      format_angle_placeholder(s_screen.azimuth, sizeof(s_screen.azimuth));
    }
    if (s_horizontal_valid) {
      format_angle(s_screen.altitude, sizeof(s_screen.altitude), s_horizontal.altitude_deg,
                   false);
      if (s_error_valid) {
        set_marker(s_screen.alt_marker, sizeof(s_screen.alt_marker), s_label_alt, s_total_alt_deg);
      }
    } else {
      format_angle_placeholder(s_screen.altitude, sizeof(s_screen.altitude));
    }
  }
  if (main_text && s_object_valid && is_satellite(s_catalog.provider)) {
    if (!s_screen.no_coordinates && s_settings.show_event) pass_footer(now);
  } else if (main_text && !s_screen.no_coordinates && s_settings.show_event && s_event_valid) {
    if (s_event.kind == ASTRO_EVENT_RISE || s_event.kind == ASTRO_EVENT_SET) {
      time_t event_time = (time_t)astro_floor((s_event.jd_utc - 2440587.5) * 86400.0 + 30.0);
      char formatted[20];
      format_time(formatted, sizeof(formatted), event_time);
      snprintf(s_screen.event, sizeof(s_screen.event), "%s %s",
               l10n(s_event.kind == ASTRO_EVENT_RISE ? STR_RISE : STR_SET), formatted);
    } else if (s_event.kind == ASTRO_EVENT_CIRCUMPOLAR) {
      snprintf(s_screen.event, sizeof(s_screen.event), "%s", l10n(STR_CIRCUMPOLAR));
    } else if (s_event.kind == ASTRO_EVENT_NEVER_RISES) {
      snprintf(s_screen.event, sizeof(s_screen.event), "%s", l10n(STR_NEVER_RISES));
    }
  }
  if (main_text && s_settings.show_magnitude && s_current.valid &&
      s_current.position.magnitude_known) {
    format_fixed(s_screen.magnitude, sizeof(s_screen.magnitude), s_current.position.magnitude, 1);
  }
  s_screen.banner = s_banner_active;
  s_screen.working = s_working;
  s_screen.filter_notice = s_filter_notice_active;
  if (s_banner_active) {
    s_screen.has_message = s_banner_message[0];
    if (s_screen.has_message) {
      snprintf(s_screen.banner_message, sizeof(s_screen.banner_message), "%s", s_banner_message);
    } else {
      snprintf(s_screen.banner_catalog, sizeof(s_screen.banner_catalog), "%s", s_catalog.title);
      snprintf(s_screen.banner_catalog_short, sizeof(s_screen.banner_catalog_short), "%s",
               s_catalog.short_title);
      snprintf(s_screen.banner_id, sizeof(s_screen.banner_id), "%s", s_object.id);
      // A named object shows its type above the ID; an unnamed one shows it in the name row.
      const char *type_label = object_type_label();
      snprintf(s_screen.banner_name, sizeof(s_screen.banner_name), "%s",
               s_object.name[0] ? s_object.name : type_label);
      s_screen.banner_type = s_object.name[0] ? type_label : "";
      s_screen.banner_index = s_object_index + 1;
      s_screen.banner_count = s_catalog.count;
      const char *sat_reason = s_object_valid ? satellite_reason() : NULL;
      if (sat_reason && !s_working) {
        // No position to preview: say what the satellite needs. Missing or too old elements
        // are refreshed once the satellite stays selected (schedule_elements).
        snprintf(s_screen.banner_coordinates, sizeof(s_screen.banner_coordinates), "%s",
                 s_satellite_state == CATALOG_SAT_NO_ELEMENTS || s_satellite_state == CATALOG_SAT_TOO_OLD ?
                 l10n(STR_ELEMENTS_NEED_REFRESH) : sat_reason);
      } else if (!s_screen.no_coordinates && !s_working) {
        format_banner_coordinates(s_screen.banner_coordinates,
                                  sizeof(s_screen.banner_coordinates), &s_horizontal,
                                  is_satellite(s_catalog.provider));
        if (s_settings.show_magnitude && s_current.valid &&
            s_current.position.magnitude_known) {
          append_banner_magnitude(s_screen.banner_coordinates,
                                  sizeof(s_screen.banner_coordinates),
                                  s_current.position.magnitude);
        }
      }
    }
  }
  bool banner_controls = s_banner_active && !s_filter_notice_active && !s_banner_message[0];
  if (banner_controls != s_banner_controls) {
    s_banner_controls = banner_controls;
    ui_set_click_config_provider(click_provider);
  }
  ui_update(&s_screen);
}

/* Start rise/set held back while a banner covered the main screen. */
static void resume_event_after_banner(void) {
  if (s_event_deferred && !s_banner_active) schedule_event();
}

/* Closes the banner, with any selection banner queued behind it, and redraws the main screen. */
static void hide_banner(void) {
  cancel_timer(&s_banner_timer);
  s_loading_banner = false;
  s_banner_active = false;
  s_selection_after_banner = false;
  update_display();
  resume_event_after_banner();
  refresh_elements_if_stale();  // back on the main screen
}

static void banner_finished(void *context) {
  (void)context;
  s_banner_timer = NULL;
  if (s_repeat_direction || s_step_timer) {
    // Keep navigation controls while a button is held or a step is pending.
    s_banner_timer = app_timer_register(BANNER_MS, banner_finished, NULL);
    if (s_banner_timer) return;
  }
  if (s_selection_after_banner) {
    s_banner_active = false;
    s_selection_after_banner = false;
    show_selection_banner();
    resume_event_after_banner();
  } else {
    hide_banner();
  }
}

/* Shows a banner for `ms`; 0 keeps it until it is replaced or hidden (the loading banner). */
static void banner_for(const char *message, bool selection_after, uint32_t ms) {
  if (s_filter_notice_active) return;
  cancel_timer(&s_banner_timer);
  if (message != s_banner_message) {
    snprintf(s_banner_message, sizeof(s_banner_message), "%s", message ? message : "");
  }
  s_banner_active = true;
  s_loading_banner = !ms;
  s_selection_after_banner = selection_after && s_settings.banner;
  if (ms) s_banner_timer = app_timer_register(ms, banner_finished, NULL);
  if (ms && !s_banner_timer) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule banner dismissal");
    s_banner_active = false;
    s_selection_after_banner = false;
  }
  update_display();
  resume_event_after_banner();
}

static void start_banner(const char *message, bool selection_after) {
  banner_for(message, selection_after, message ? NOTICE_MS : BANNER_MS);
}

static void show_selection_banner(void) {
  if (s_filter_notice_active) return;
  if (s_settings.banner && s_object_valid) start_banner(NULL, false);
  else hide_banner();
}

static void show_filter_notice(void) {
  cancel_timer(&s_banner_timer);
  snprintf(s_banner_message, sizeof(s_banner_message), "%s", l10n(STR_OBJECTS_FILTERED));
  s_selection_after_banner = false;
  s_banner_active = true;
  s_filter_notice_active = true;
  update_display();
}

static void save_selection(void *context) {
  (void)context;
  s_save_timer = NULL;
  if (!selection_save(s_catalog.id, s_object_index)) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not save catalog selection");
  }
}

static void save_selection_later(void) {
  cancel_timer(&s_save_timer);
  s_save_timer = app_timer_register(1000, save_selection, NULL);
  if (!s_save_timer) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule selection save");
    save_selection(NULL);
  }
}

/* Not inlined into the catalog search, which calculates positions deep in the stack. */
static NOINLINE bool object_altitude(time_t now, const AstroObserver *observer,
                                            const AstroEquatorial *position,
                                            double *altitude_deg) {
  AstroHorizontal horizontal;
  if (!astro_horizontal(astro_julian_day(now), observer, position, s_settings.refraction,
                        temperature_c(now), &horizontal)) {
    return false;
  }
  *altitude_deg = horizontal.altitude_deg;
  return true;
}

// Objects in a bypass catalog were chosen on purpose: the filters do not apply to them, except
// Favorites and custom lists when the phone's "Apply filters to Favorites and lists" setting is on.
static bool bypass_filters(const Catalog *catalog) {
  return (catalog->flags & CATALOG_FLAG_BYPASS_FILTERS) &&
         !((catalog->provider == CATALOG_FAVORITES || catalog_is_list(catalog)) &&
           s_settings.filter_lists);
}

static SearchStatus find_object(const Catalog *catalog, uint16_t start, int direction,
                                bool include_start, ObjectSearch *result) {
  ASTRO_LOG_TIMER_START();
  time_t now = time(NULL);
  AstroObserver observer;
  bool has_location = location_observer(&observer) && clock_valid(now);
  // The bypass test is repeated where it is used: a local copy would enlarge this deep frame.
  result->notices.ignored_altitude = !bypass_filters(catalog) &&
                                      s_settings.min_altitude_enabled && !has_location;
  result->notices.skipped_altitude = false;
  bool failed = false;
  uint16_t searched = 0;
  SearchStatus status = SEARCH_NO_MATCH;
  for (uint32_t step = 0; step < catalog->count; ++step) {
    searched = step + 1;
    int32_t candidate_index = (int32_t)start + direction * (int32_t)(step + !include_start);
    candidate_index = (candidate_index % catalog->count + catalog->count) % catalog->count;
    // Removed favorites wait for the phone's answer and are not navigated to.
    if (catalog->provider == CATALOG_FAVORITES && favorites_removed(candidate_index)) continue;
    if (!catalog_object(catalog, candidate_index, &result->object)) {
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not read catalog entry %ld", (long)candidate_index);
      failed = true;
      // A list's reference may be out of date after an app update; its other objects still work.
      if (catalog_is_list(catalog)) continue;
      break;
    }
    result->position = (AstroBodyPosition){
      .magnitude = result->object.magnitude,
      .magnitude_known = result->object.magnitude_known,
    };
    // Only the Solar System catalog itself has the position cache; a Solar System object read
    // through Favorites or a list is always calculated.
    const PositionCache *slot = solar_cache_slot(catalog, (uint32_t)candidate_index);
    if (s_search_yield && result->object.provider == CATALOG_SOLAR_SYSTEM &&
        !(slot && solar_cached(slot, &result->object, now))) {
      // Calculate one uncached position per pass so button releases can cancel held steps.
      if (s_search_calculated) {
        status = SEARCH_PENDING;
        break;
      }
      s_search_calculated = true;
    }
    result->position_known = clock_valid(now) &&
      apparent_for(catalog, &result->object, candidate_index, now, &result->position);
    // A satellite without elements has no position yet; it stays selectable, because the
    // elements are requested only while a satellite is the current object.
    if (clock_valid(now) && !result->position_known &&
        catalog->provider != CATALOG_SATELLITE) {
      ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Could not evaluate catalog entry %s", result->object.id);
      failed = true;
      continue;
    }
    if (!bypass_filters(catalog) && s_settings.max_magnitude_enabled &&
        result->position.magnitude_known &&
        result->position.magnitude > s_settings.max_magnitude) continue;
    if (!bypass_filters(catalog) && s_settings.min_altitude_enabled &&
        has_location) {
      double altitude_deg;
      if (!object_altitude(now, &observer, &result->position.equatorial, &altitude_deg)) {
        ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Could not evaluate altitude for %s", result->object.id);
        failed = true;
        continue;
      }
      if (altitude_deg < s_settings.min_altitude) {
        result->notices.skipped_altitude = true;
        continue;
      }
    }
    result->index = candidate_index;
    result->calculated = now;
    status = SEARCH_MATCH;
    break;
  }
  if (status == SEARCH_NO_MATCH && failed) status = SEARCH_FAILED;
  ASTRO_LOG_TIMER_END(end_seconds, end_ms);
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Catalog search: %u objects, %ld ms",
          searched, (long)ASTRO_LOG_TIMER_ELAPSED(end_seconds, start_seconds, end_ms, start_ms));
  (void)searched;
  return status;
}

static void show_filter_banner(FilterNotices notices) {
  if (notices.ignored_altitude) {
    start_banner(l10n(STR_FILTER_NEEDS_LOCATION), true);
  } else if (notices.skipped_altitude && !s_filter_notice_acknowledged) {
    // Persist storage is written only when the value changes (DESIGN §10.3).
    if (!s_filter_notice_pending_saved) {
      if (persist_write_bool(FILTER_NOTICE_ACK_KEY, false) < 0) {
        ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not save pending filter notice");
      } else {
        s_filter_notice_pending_saved = true;
      }
    }
    show_filter_notice();
  } else {
    show_selection_banner();
  }
}

/* After a selection settles, quietly compute the neighbouring Solar System objects into the
 * position cache so the next single step is normally a cache hit. Computes at most one object
 * per call and reports whether more may remain. */
static NOINLINE bool prefetch_neighbour(void) {
  time_t now = time(NULL);
  if (!clock_valid(now) || s_catalog.provider != CATALOG_SOLAR_SYSTEM || !s_catalog.count) {
    return false;
  }
  for (int step = 0; step < 2; ++step) {
    uint16_t index = (s_object_index + (step ? s_catalog.count - 1 : 1)) % s_catalog.count;
    CatalogObject object;
    AstroBodyPosition position;
    const PositionCache *slot = solar_cache_slot(&s_catalog, index);
    if (!slot || index == s_object_index) continue;
    if (!catalog_object(&s_catalog, index, &object)) return false;
    if (solar_cached(slot, &object, now)) continue;
    ASTRO_LOG_TIMER_START();
    if (!apparent_for(&s_catalog, &object, index, now, &position)) {
      ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Prefetch of entry %u failed", (unsigned)index);
      return false;
    }
    ASTRO_LOG_TIMER_END(end_seconds, end_ms);
    ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Prefetched entry %u in %ld ms", (unsigned)index,
              (long)ASTRO_LOG_TIMER_ELAPSED(end_seconds, start_seconds, end_ms, start_ms));
    return true;
  }
  return false;
}

static void prefetch_callback(void *context) {
  (void)context;
  s_prefetch_timer = NULL;
  bool busy = ui_transition_active() || s_event_timer || s_step_timer || s_repeat_direction ||
              s_working || pass_busy();
  if (!busy && !prefetch_neighbour()) return;
  s_prefetch_timer = app_timer_register(busy ? PREFETCH_RETRY_MS : PREFETCH_NEXT_MS,
                                        prefetch_callback, NULL);
  if (!s_prefetch_timer) ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule next prefetch");
}

static void schedule_prefetch(void) {
  cancel_timer(&s_prefetch_timer);
  if (s_catalog.provider != CATALOG_SOLAR_SYSTEM || !clock_valid(time(NULL))) return;
  s_prefetch_timer = app_timer_register(
      s_settings.animations ? EVENT_START_MS : PREFETCH_NO_ANIMATION_MS, prefetch_callback, NULL);
  if (!s_prefetch_timer) ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule prefetch");
}

#if defined(ASTRO_DEBUG)
// Hundredths of a degree as "-12.34" (APP_LOG has no %f).
static void format_centideg(char *out, size_t size, double degrees) {
  int centi = (int)(degrees * 100.0 + (degrees < 0 ? -0.5 : 0.5));
  snprintf(out, size, "%s%d.%02d", centi < 0 ? "-" : "", abs(centi) / 100, abs(centi) % 100);
}

/* One SAT line for the emulator acceptance case (ui-satellite-elements): the element age, whether
 * a request was sent since the object changed and the satellite's place, from the same
 * catalog_apparent the main screen uses. */
static NOINLINE void debug_log_satellite(void) {
  AstroObserver observer;
  AstroBodyPosition position;
  AstroHorizontal horizontal;
  time_t now = time(NULL);
  double age_days = 0;
  double jd_utc = astro_julian_day(now);
  if (!clock_valid(now) || !s_object_valid || s_catalog.provider != CATALOG_SATELLITE) return;
  CatalogSatelliteState state = catalog_satellite_state(&s_catalog, &s_object, jd_utc, &age_days);
  if (state != CATALOG_SAT_OK && state != CATALOG_SAT_TOO_OLD) return;
  char age[16], elevation[24], azimuth[24] = "-";
  int tenths = (int)(age_days * 240.0 + (age_days < 0 ? -0.5 : 0.5));
  snprintf(age, sizeof(age), "%s%d.%d", tenths < 0 ? "-" : "", abs(tenths) / 10, abs(tenths) % 10);
  snprintf(elevation, sizeof(elevation), "-");
  if (location_observer(&observer) &&
      catalog_apparent(&s_catalog, &s_object, NULL, astro_julian_tt(jd_utc), &position) &&
      astro_horizontal(jd_utc, &observer, &position.equatorial, s_settings.refraction,
                       temperature_c(now), &horizontal)) {
    format_centideg(elevation, sizeof(elevation), horizontal.altitude_deg);
    format_centideg(azimuth, sizeof(azimuth), horizontal.azimuth_deg);
  }
  APP_LOG(APP_LOG_LEVEL_INFO, "SAT %s age=%sh req=%d el=%s az=%s", s_object.id, age,
          s_elements_requested ? 1 : 0, elevation, azimuth);
}
#endif

// The current satellite stayed current for LOAD_HOLD_MS: ask for blob 1 if it is missing or
// changed. One request at a time; a failed one is retried only after the next object, directory
// or connection change (schedule_elements).
static NOINLINE void elements_hold_done(void *context) {
  (void)context;
  s_elements_timer = NULL;
  if (!s_object_valid || s_catalog.provider != CATALOG_SATELLITE || s_elements_busy ||
      s_load_timer || catalog_sync_active()) {
    return;
  }
  if (catalog_sync_elements(s_catalog_index)) {
    s_elements_busy = true;
#if defined(ASTRO_DEBUG)
    s_elements_requested = true;
    APP_LOG(APP_LOG_LEVEL_INFO, "SAT req %d", 0x02);
#endif
    update_display();  // "Loading elements"
  }
#if defined(ASTRO_DEBUG)
  debug_log_satellite();
#endif
  // With the catalog banner open the user may be browsing: the refresh waits for its close.
  refresh_elements_if_stale();
}

/* Whether the current satellite's elements are missing or too old, as of the last position.
 * Only then does a returning phone connection ask again. */
static bool satellite_needs_elements(void) {
  return s_object_valid && s_catalog.provider == CATALOG_SATELLITE &&
         (s_satellite_state == CATALOG_SAT_NO_ELEMENTS || s_satellite_state == CATALOG_SAT_TOO_OLD);
}

/* Asks the phone to fetch new elements (#131) when the satellite on the main screen has none or
 * too old ones, once per object selection. Never while a banner covers the main screen (the user
 * may be browsing catalogs for an unrelated object: hide_banner calls this again when it closes),
 * while the cursor is off the open catalog or while a transfer is pending. */
static NOINLINE void refresh_elements_if_stale(void) {
  if (!catalog_phone_supported() || !astro_satellites_supported() || s_elements_refresh_sent ||
      s_banner_active || s_elements_busy || s_load_timer || s_elements_timer ||
      catalog_sync_active() || s_cursor_index != s_catalog_index || !satellite_needs_elements()) {
    return;
  }
  if (catalog_sync_refresh_elements(s_catalog_index, false)) {
    s_elements_refresh_sent = true;
#if defined(ASTRO_DEBUG)
    APP_LOG(APP_LOG_LEVEL_INFO, "SAT refresh %d", 0x04);
#endif
  }
}

static void schedule_elements(void) {
  if (!catalog_phone_supported() || !astro_satellites_supported()) return;
  cancel_timer(&s_elements_timer);
  if (!s_object_valid || s_catalog.provider != CATALOG_SATELLITE) return;
  s_elements_timer = app_timer_register(LOAD_HOLD_MS, elements_hold_done, NULL);
}

// A blob-1 transfer ended (it was not a catalog load): new elements give a position at once.
static void elements_ended(CatalogStatus status) {
  s_elements_busy = false;
  calculate_position(false);
  // New elements: the old pass times are void, search again.
  if (is_satellite(s_catalog.provider)) schedule_event();
  update_display();
#if defined(ASTRO_DEBUG)
  if (status == CATALOG_OK) debug_log_satellite();
#else
  (void)status;
#endif
}

static void activate_object(const ObjectSearch *selection) {
  s_object_index = selection->index;
  s_object = selection->object;
  s_object_valid = true;
  s_current = (PositionCache){.valid = selection->position_known,
    .calculated = selection->calculated, .position = selection->position};
  s_had_position_error = selection->position_known && selection->position.outside_minor_epochs;
  reset_label_history();
  calculate_position(false);
  schedule_event();
  schedule_prefetch();
#if defined(ASTRO_DEBUG)
  s_elements_requested = false;
#endif
  s_elements_refresh_sent = false;
  schedule_elements();
}

/* Empty Favorites shows its title and a hint instead of an object. */
static void activate_empty(void) {
  s_object_index = 0;
  s_object_valid = false;
  memset(&s_object, 0, sizeof(s_object));
  s_current.valid = false;
  s_event_valid = false;
  cancel_timer(&s_event_timer);
  pass_cancel();
  cancel_timer(&s_prefetch_timer);
  reset_label_history();
  calculate_position(false);
}

static SearchStatus select_catalog(uint8_t catalog_index, bool filter_new,
                                   FilterNotices *notices) {
  static Catalog next;
  if (!catalog_open(catalog_index, &next)) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not open catalog %u", catalog_index);
    return SEARCH_CATALOG_UNAVAILABLE;
  }
  if (next.provider == CATALOG_FAVORITES && !favorites_shown()) {
    s_catalog = next;
    s_catalog_index = s_cursor_index = catalog_index;
    memset(s_solar_cache, 0, sizeof(s_solar_cache));
    activate_empty();
    if (notices) *notices = (FilterNotices){0};
    favorites_request();
    return SEARCH_MATCH;
  }
  int32_t index = 0;
  bool saved = selection_object(next.id, &index);
  if (index < 0 || index >= next.count) {
    ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Ignoring invalid saved catalog entry %ld", (long)index);
    index = 0;
    saved = false;
  }
  if (!saved) index = next.default_index;
  memset(&s_search, 0, sizeof(s_search));
  if (filter_new && !saved) {
    SearchStatus status = find_object(&next, index, 1, true, &s_search);
    if (status != SEARCH_MATCH) return status;
  } else {
    s_search.index = index;
    if (!catalog_object(&next, index, &s_search.object)) {
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not open catalog entry %ld", (long)index);
      return SEARCH_CATALOG_UNAVAILABLE;
    }
  }
  s_catalog = next;
  s_catalog_index = s_cursor_index = catalog_index;
  memset(s_solar_cache, 0, sizeof(s_solar_cache));
  activate_object(&s_search);
  if (notices) *notices = s_search.notices;
  if (s_catalog.provider == CATALOG_FAVORITES) favorites_request();
  return SEARCH_MATCH;
}

// Held repeats change the object without a transition.
static bool cycle_object(int direction, bool animate) {
  if (s_filter_notice_active) {
    s_filter_notice_active = false;
    s_filter_notice_acknowledged = true;
    s_banner_active = false;
    if (persist_write_bool(FILTER_NOTICE_ACK_KEY, true) < 0) {
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not save filter notice acknowledgement");
    } else {
      s_filter_notice_pending_saved = false;
    }
    show_selection_banner();
    return false;
  }
  bool favorites = s_catalog.provider == CATALOG_FAVORITES;
  if (favorites && s_object_valid && !favorites_shown()) {
    activate_empty();  // the last favorite was removed while it was shown
    show_selection_banner();
    return false;
  }
  if (!s_object_valid) return false;
  memset(&s_search, 0, sizeof(s_search));
  /* A favorite that left the list stays shown until the user moves: Down then goes to the entry
   * that took its place. */
  bool left = favorites && !favorites_find(
      favorites_make_ref(s_object.source_id, s_object.source_index), NULL);
  uint16_t start = left && direction > 0 ?
      (uint16_t)((s_object_index + s_catalog.count - 1) % s_catalog.count) : s_object_index;
  SearchStatus status = find_object(&s_catalog, start, direction, false, &s_search);
  if (status == SEARCH_PENDING) return true;
  if (status != SEARCH_MATCH) {
    start_banner(l10n(status == SEARCH_FAILED ? STR_EVALUATION_FAILED : STR_NO_MATCHES), false);
    return false;
  }
  // With one visible object, the search wraps around to the current one.
  bool moved = s_search.index != s_object_index || left;
  activate_object(&s_search);
  selection_resume(s_catalog.id);
  save_selection_later();
  if (animate && moved) ui_slide_next_update(direction > 0 ? UI_SLIDE_UP : UI_SLIDE_DOWN);
  else if (animate) ui_bump_next_update(direction > 0 ? UI_SLIDE_UP : UI_SLIDE_DOWN);
  if (s_banner_controls) s_search.notices.ignored_altitude = false;
  show_filter_banner(s_search.notices);
  return false;
}

static void flashlight_off(void *context) {
  (void)context;
  s_flashlight_timer = NULL;
  if (s_flashlight_on) {
    light_enable(false);
    s_flashlight_on = false;
    update_display();
  }
}

static void apply_backlight(void) {
#if defined(PBL_RGB_BACKLIGHT)
  if (s_settings.red_tint) light_set_color(GColorRed);
  else light_set_system_color();
#endif
  if (!s_settings.flashlight_enabled && s_flashlight_on) {
    cancel_timer(&s_flashlight_timer);
    flashlight_off(NULL);
  }
}

static void toggle_flashlight(void) {
  if (!s_settings.flashlight_enabled) return;
  vibes_short_pulse();
  if (s_flashlight_on) {
    cancel_timer(&s_flashlight_timer);
    flashlight_off(NULL);
    start_banner(l10n(STR_FLASHLIGHT_OFF), false);
  } else {
    s_flashlight_timer = app_timer_register((uint32_t)s_settings.flashlight_minutes * 60000,
                                             flashlight_off, NULL);
    if (!s_flashlight_timer) {
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule flashlight timeout");
      start_banner(l10n(STR_FLASHLIGHT_UNAVAILABLE), false);
      return;
    }
    light_enable(true);
    s_flashlight_on = true;
    start_banner(l10n(STR_FLASHLIGHT_ON), false);
  }
}

static void up_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  request_step(-1, 0);
}

static void down_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  request_step(1, 0);
}

static void hide_loading_banner(void) {
  if (!s_loading_banner) return;
  hide_banner();
}

static void cancel_load(void) {
  if (!catalog_phone_supported()) return;
  cancel_timer(&s_load_timer);
  cancel_timer(&s_elements_timer);
  catalog_sync_cancel();
  if (s_elements_busy) {
    s_elements_busy = false;
    update_display();
  }
  hide_loading_banner();
}

// Opens the catalog at the cursor; `out_of_date` says that a phone catalog's old copy opens.
static void open_catalog(bool out_of_date) {
  int direction = s_cursor_direction;
  cancel_timer(&s_save_timer);
  save_selection(NULL);
  FilterNotices notices = {0};
  SearchStatus status = select_catalog(s_cursor_index, true, &notices);
  if (status == SEARCH_MATCH) {
    save_selection_later();
    ui_slide_next_update(direction > 0 ? UI_SLIDE_LEFT : UI_SLIDE_RIGHT);
    if (out_of_date) start_banner(l10n(STR_OUT_OF_DATE), false);
    else show_filter_banner(notices);
  } else {
    start_banner(l10n(status == SEARCH_NO_MATCH ? STR_NO_MATCHES :
                      status == SEARCH_FAILED ? STR_EVALUATION_FAILED :
                      STR_CATALOG_UNAVAILABLE), false);
  }
}

/* The fetch ended, or could not start: open the catalog, its old copy with a note, or say why
 * not. (With one cache slot the fetch has replaced the open catalog's copy; its objects then
 * fail to read until another catalog is selected.) */
static void load_ended(CatalogStatus status) {
  CacheState state = catalog_availability(s_cursor_index, NULL);
  hide_loading_banner();
  if (status == CATALOG_OK) open_catalog(false);
  else if (state != CACHE_MISSING) open_catalog(true);
  else {
    start_banner(l10n(status == CATALOG_ERR_TOO_LARGE ? STR_TOO_LARGE :
                      status == CATALOG_ERR_UNAVAILABLE ? STR_CATALOG_UNAVAILABLE :
                      STR_PHONE_NEEDED), false);
    // The open catalog stays; a satellite in it still needs its elements (cancel_load stopped
    // the timer).
    schedule_elements();
  }
}

static void catalog_loaded(uint16_t id, CatalogStatus status) {
  (void)id;
  if (s_elements_busy) elements_ended(status);
  else load_ended(status);
}

static void load_hold_done(void *context) {
  (void)context;
  s_load_timer = NULL;
  if (!catalog_sync_start(s_cursor_index)) load_ended(CATALOG_ERR_TIMEOUT);
}

// The phone changed its list: indexes may have moved.
static void directory_changed(void) {
  cancel_load();
  if (!s_catalogs_ready) return;
  if (catalog_find(s_catalog.id, &s_catalog_index)) {
    s_cursor_index = s_catalog_index;
  } else {  // the open catalog left the phone's list: open the first shown one
    s_cursor_index = visibility_step((uint8_t)(catalog_count() - 1), 1);
    open_catalog(false);
  }
  schedule_elements();  // blob 1 may have changed
}

static void cycle_catalog(int direction) {
  if (s_filter_notice_active) return;
  if (!s_catalogs_ready) return;
  cancel_load();
  uint8_t next = visibility_step(s_cursor_index, direction);
  if (next == s_cursor_index) {
    schedule_elements();
    return;
  }
  s_cursor_index = next;
  s_cursor_direction = (int8_t)direction;
  if (next == s_catalog_index) {  // back on the open catalog: nothing to load
    schedule_elements();
    return;
  }
  CacheState state = catalog_phone_supported() ? catalog_availability(next, NULL) : CACHE_FRESH;
  if (state == CACHE_FRESH) {
    open_catalog(false);
  } else if (!connection_service_peek_pebble_app_connection()) {
    load_ended(CATALOG_ERR_TIMEOUT);
  } else {
    // Cycling past the catalog starts no fetch: it must stay selected for LOAD_HOLD_MS.
    banner_for(l10n(STR_LOADING), false, 0);
    s_load_timer = app_timer_register(LOAD_HOLD_MS, load_hold_done, NULL);
    if (!s_load_timer) load_hold_done(NULL);
  }
}

static void select_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  cycle_catalog(1);
}

static void hold_refresh_done(void *context) {
  (void)context;
  s_hold_refresh_timer = NULL;
  if (s_object_valid && s_catalog.provider == CATALOG_SATELLITE &&
      catalog_sync_refresh_elements(s_catalog_index, true)) {
    s_elements_refresh_sent = true;
#if defined(ASTRO_DEBUG)
    APP_LOG(APP_LOG_LEVEL_INFO, "SAT hold refresh %d", 0x04);
#endif
  }
}

static void down_long(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  vibes_short_pulse();
  location_request(true);
  // On a satellite the same hold also refreshes its orbital elements (#131), stale or not. The
  // location request holds the outbox: this one follows after a moment.
  cancel_timer(&s_hold_refresh_timer);
  if (catalog_phone_supported() && astro_satellites_supported() && s_object_valid &&
      s_catalog.provider == CATALOG_SATELLITE) {
    s_hold_refresh_timer = app_timer_register(HOLD_REFRESH_DELAY_MS, hold_refresh_done, NULL);
  }
  start_banner(l10n(STR_UPDATING_LOCATION), false);
}

/* The entries changed: follow the shown object to its position, or show the first favorite in an
 * empty Favorites. */
static void favorites_changed(void) {
  uint16_t position;
  if (s_catalog.provider == CATALOG_FAVORITES) {
    s_catalog.count = favorites_count();
    if (s_object_valid) {
      if (favorites_find(favorites_make_ref(s_object.source_id, s_object.source_index),
                         &position)) {
        s_object_index = position;
      }
    } else if (favorites_shown()) {
      memset(&s_search, 0, sizeof(s_search));
      if (find_object(&s_catalog, 0, 1, true, &s_search) == SEARCH_MATCH) activate_object(&s_search);
    }
    update_display();
  }
  if (favorites_full_refused()) start_banner(l10n(STR_FAV_FULL), false);
}

static void up_long(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  vibes_short_pulse();
  if (!s_object_valid) {
    // Empty Favorites: the status line says "Hold Up to add objects", so explain what to hold it on.
    if (s_catalog.provider == CATALOG_FAVORITES) start_banner(l10n(STR_FAV_EMPTY_HINT), false);
    return;
  }
  if (!favorites_can_reference(s_object.source_id, s_object.source_index)) {
    // Favorites holds built-in objects only (DESIGN section 8.9): say so rather than buzz alone.
    start_banner(l10n(is_satellite(s_catalog.provider) ? STR_FAV_SATELLITE : STR_FAV_UNSUPPORTED),
                 false);
    return;
  }
  FavoritesChange change = favorites_toggle(
      favorites_make_ref(s_object.source_id, s_object.source_index));
  // Added, removed (each with "will sync" when the phone is away), then full and phone needed.
  StringId text = change == FAVORITES_FULL ? STR_FAV_FULL :
                  change == FAVORITES_PHONE_NEEDED ? STR_PHONE_NEEDED :
                  (StringId)(STR_FAV_ADDED + change +
                             (connection_service_peek_pebble_app_connection() ? 0 : 2));
  if (change <= FAVORITES_REMOVED) favorites_changed();
  start_banner(l10n(text), false);
}

static void select_long(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  if (s_banner_controls) cycle_catalog(-1);
  else toggle_flashlight();
}

static void banner_select_down(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  if (s_banner_controls) cancel_timer(&s_banner_timer);
}

static void repeat_step(void *context) {
  (void)context;
  s_repeat_timer = NULL;
  if (s_repeat_direction) request_step(s_repeat_direction, OBJECT_REPEAT_MS);
}

// Held repeats stop when released; a deliberate press always finishes its step.
static bool step_cancelled(int direction, uint16_t repeat_ms) {
  if (repeat_ms != OBJECT_REPEAT_MS || s_repeat_direction == direction) return false;
  s_working = false;
  update_display();
  if (s_repeat_direction) request_step(s_repeat_direction, OBJECT_REPEAT_DELAY_MS);
  return true;
}

/* The repeat timer restarts only after a step finishes, so slow steps cannot queue repeats
 * that would keep moving the selection after the button is released. */
static void run_step(int direction, uint16_t repeat_ms) {
  s_search_yield = s_working;
  s_search_calculated = false;
  bool pending = cycle_object(direction, repeat_ms != OBJECT_REPEAT_MS);
  s_search_yield = false;
  if (pending && !step_cancelled(direction, repeat_ms)) {
    s_step_timer = app_timer_register(WORKING_RENDER_MS, deferred_step, NULL);
    if (s_step_timer) return;
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not continue object step");
    s_working = false;
    update_display();
  }
  if (pending) return;
  if (s_working) {
    s_working = false;
    update_display();
  }
  if (s_repeat_direction == direction) {
    s_repeat_timer = app_timer_register(repeat_ms, repeat_step, NULL);
    if (!s_repeat_timer) ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule object repeat");
  }
}

static void deferred_step(void *context) {
  (void)context;
  s_step_timer = NULL;
  if (!step_cancelled(s_step_direction, s_step_repeat_ms)) {
    run_step(s_step_direction, s_step_repeat_ms);
  }
}

static NOINLINE bool step_may_be_slow(int direction) {
  if (!s_slow_positions || !s_object_valid || !s_catalog.count ||
      (s_catalog.provider != CATALOG_SOLAR_SYSTEM && s_catalog.provider != CATALOG_FAVORITES &&
       !catalog_is_list(&s_catalog))) {
    return false;
  }
  time_t now = time(NULL);
  bool filtered = !bypass_filters(&s_catalog) &&
                  (s_settings.min_altitude_enabled || s_settings.max_magnitude_enabled);
  for (uint16_t step = 1; step <= (filtered ? s_catalog.count : 1); ++step) {
    uint16_t index = (s_object_index + direction * step + s_catalog.count * 2) % s_catalog.count;
    CatalogObject object;
    if (!catalog_object(&s_catalog, index, &object)) return true;
    // Fixed objects are quick; a Solar System one is slow unless it is in the position cache.
    const PositionCache *slot = solar_cache_slot(&s_catalog, index);
    if (object.provider == CATALOG_SOLAR_SYSTEM && !(slot && solar_cached(slot, &object, now))) {
      return true;
    }
  }
  return false;
}

static void request_step(int direction, uint16_t repeat_ms) {
  if (s_step_timer) return;
  if (!s_filter_notice_active && s_settings.banner && step_may_be_slow(direction)) {
    // Draw the working indicator before the blocking calculation starts.
    s_working = true;
    s_step_direction = direction;
    s_step_repeat_ms = repeat_ms;
    if (s_banner_active) update_display();
    else start_banner(NULL, false);
    s_step_timer = app_timer_register(WORKING_RENDER_MS, deferred_step, NULL);
    if (s_step_timer) return;
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule object step");
  }
  run_step(direction, repeat_ms);
}

static void navigation_pressed(ClickRecognizerRef recognizer, void *context) {
  (void)context;
  int direction = click_recognizer_get_button_id(recognizer) == BUTTON_ID_UP ? -1 : 1;
  s_repeat_direction = direction;
  cancel_timer(&s_repeat_timer);
  request_step(direction, OBJECT_REPEAT_DELAY_MS);
}

static void stop_repeat(void) {
  s_repeat_direction = 0;
  cancel_timer(&s_repeat_timer);
  if (s_event_deferred) schedule_event();
}

static void navigation_released(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  stop_repeat();
}

static void banner_select_up(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  if (s_banner_controls && !s_banner_timer) show_selection_banner();
}

static void banner_back(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  hide_banner();
}

static void main_back(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer; (void)context;
  window_stack_pop(true);
}

static void click_provider(void *context) {
  (void)context;
  if (s_banner_controls) {
    window_raw_click_subscribe(BUTTON_ID_UP, navigation_pressed, navigation_released, NULL);
    window_raw_click_subscribe(BUTTON_ID_DOWN, navigation_pressed, navigation_released, NULL);
    window_single_click_subscribe(BUTTON_ID_BACK, banner_back);
    window_raw_click_subscribe(BUTTON_ID_SELECT, banner_select_down, banner_select_up, NULL);
  } else {
    // A release is not delivered once the raw handlers are replaced.
    stop_repeat();
    window_single_click_subscribe(BUTTON_ID_UP, up_click);
    window_single_click_subscribe(BUTTON_ID_DOWN, down_click);
    window_single_click_subscribe(BUTTON_ID_BACK, main_back);
    window_long_click_subscribe(BUTTON_ID_DOWN, 700, down_long, NULL);
    window_long_click_subscribe(BUTTON_ID_UP, 700, up_long, NULL);
  }
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, 700, select_long, NULL);
}

static void location_changed(bool new_fix) {
  if (new_fix) {
    reset_label_history();
    calculate_position(false);
    schedule_event();
  }
  update_display();
}

static void connection_changed(bool connected) {
  location_connection_changed(connected);
  if (connected) {
    favorites_resend();
    // The phone is back: ask again for elements a satellite lacks or has outgrown.
    if (satellite_needs_elements()) schedule_elements();
  }
  update_display();
}

static void refresh_callback(void *context) {
  (void)context;
  s_refresh_timer = NULL;
  if (defer_while_animating(&s_refresh_timer, refresh_callback)) return;
  calculate_position(false);
  time_t now = time(NULL);
  pass_maintain(now);
  pass_alert_poll(now);
  update_display();
}

/* Keep the shown value within half a digit of the true position: the interval is the shorter of the
 * two axes' (see astro_refresh_ms); 60 s without a valid position. */
static void schedule_refresh(void) {
  cancel_timer(&s_refresh_timer);
  uint32_t interval_ms = s_horizontal_valid && s_error_valid ? s_error_refresh_ms : REFRESH_MAX_MS;
  if (is_satellite(s_catalog.provider) && s_horizontal_valid) {
    // A pass countdown changes every second (m:ss) or at the minute boundary (h:mm): redraw then,
    // not only at the position's refresh or the minute tick.
    uint32_t countdown_ms = pass_change_ms();
    if (countdown_ms && countdown_ms < interval_ms) interval_ms = countdown_ms;
  }
  s_refresh_interval_ms = interval_ms;
  s_refresh_timer = app_timer_register(interval_ms, refresh_callback, NULL);
  if (!s_refresh_timer) ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule refresh");
}

/* The OS minute tick keeps the clock, weather and event state current and resyncs the timer. */
static void tick(struct tm *tick_time, TimeUnits units) {
  (void)tick_time; (void)units;
  test_sgp4_tick();
  time_t now = time(NULL);
  if (s_weather_valid && clock_valid(now) && (uint64_t)now >= s_weather_expires) {
    s_weather_valid = false;
    ASTRO_LOG(APP_LOG_LEVEL_INFO, "Weather reading expired");
  }
  calculate_position(false);
  bool satellite = is_satellite(s_catalog.provider);
  if (satellite) pass_maintain(now);
  pass_alert_poll(now);
  bool event_passed = s_event_valid &&
    (s_event.kind == ASTRO_EVENT_RISE || s_event.kind == ASTRO_EVENT_SET) &&
    astro_julian_day(now) >= s_event.jd_utc;
  if (!satellite && s_settings.show_event && !s_event_timer && clock_valid(now) &&
      (event_passed || !s_event_calculated || now < s_event_calculated ||
       now - s_event_calculated >= 600)) {
    schedule_event();
  }
  update_display();
}

static void process_weather(DictionaryIterator *iterator) {
  Tuple *clear = dict_find(iterator, MESSAGE_KEY_WX_CLEAR);
  if (clear && clear->value->int32) s_weather_valid = false;
  Tuple *temperature = dict_find(iterator, MESSAGE_KEY_WX_TEMP_DC);
  Tuple *unit = dict_find(iterator, MESSAGE_KEY_WX_TEMP_UNIT);
  Tuple *expires = dict_find(iterator, MESSAGE_KEY_WX_EXPIRES);
  if (!temperature && !unit && !expires) return;
  if (!temperature || !unit || !expires ||
      temperature->value->int32 < -1000 || temperature->value->int32 > 800 ||
      unit->value->int32 < 0 || unit->value->int32 > 1 || expires->value->int32 <= 0) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid weather message");
    s_weather_valid = false;
    return;
  }
  s_temperature_dc = temperature->value->int32;
  s_temperature_unit = unit->value->int32;
  s_weather_expires = expires->value->uint32;
  s_weather_valid = true;
}

static void inbox_received(DictionaryIterator *iterator, void *context) {
  (void)context;
  if (catalog_phone_supported() && catalog_sync_process(iterator)) return;
  Tuple *ready = dict_find(iterator, MESSAGE_KEY_JS_READY);
  if (ready && ready->value->int32) {
    location_phone_ready();
    favorites_resend();
  }
  location_process_message(iterator);
  if (favorites_process(iterator)) favorites_changed();
  bool settings_changed = settings_apply(&s_settings, iterator);
  // A catalog hidden while it is on screen stays until the next Select.
  visibility_apply(iterator);
  process_weather(iterator);
  // Acceptance tests set the active catalog's flags; opening a catalog reads them again.
  Tuple *test_flags = dict_find(iterator, MESSAGE_KEY_TEST_CATALOG_FLAGS);
  if (test_flags && test_flags->length == sizeof(test_flags->value->uint32)) {
    s_catalog.flags = (uint8_t)test_flags->value->uint32;
  }
  if (settings_changed) {
    reset_label_history();
    apply_backlight();
    schedule_event();
  }
  calculate_position(false);
  update_display();
  Tuple *capture = dict_find(iterator, MESSAGE_KEY_TEST_CAPTURE);
  if (capture && ((capture->type != TUPLE_INT && capture->type != TUPLE_UINT) ||
                  capture->length != sizeof(capture->value->uint32))) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid test capture request");
  } else if (capture && capture->value->uint32) {
    APP_LOG(APP_LOG_LEVEL_INFO, "TEST_TARGET %lu %u %u %ld",
      (unsigned long)capture->value->uint32, s_catalog_index, s_object_index,
      (long)time(NULL));
    if (catalog_phone_supported()) {
      APP_LOG(APP_LOG_LEVEL_INFO, "TEST_PERSIST %lu %lu %u",
        (unsigned long)capture->value->uint32, (unsigned long)catalog_cache_writes(),
        s_catalog.id);
    }
    APP_LOG(APP_LOG_LEVEL_INFO, "TEST_FAVORITES %lu %lu %u",
      (unsigned long)capture->value->uint32, (unsigned long)favorites_writes(),
      (unsigned)favorites_shown());
    ui_capture_next_frame(capture->value->uint32);
  }
}

static void inbox_dropped(AppMessageResult reason, void *context) {
  (void)context;
  ASTRO_LOG_CODE(APP_LOG_LEVEL_ERROR, "Incoming message dropped", reason);
}

static void outbox_sent(DictionaryIterator *iterator, void *context) {
  (void)iterator; (void)context;
  favorites_outbox_sent();
}

static void outbox_failed(DictionaryIterator *iterator, AppMessageResult reason, void *context) {
  (void)iterator; (void)context;
  favorites_outbox_failed();
  ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Outgoing message failed: %d", (int)reason);
  location_outbox_failed();
}

static NOINLINE void init(void) {
  if (!setlocale(LC_ALL, "")) {
    ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Could not initialize system locale");
  }
  bool settings_existed = settings_saved();
  settings_load(&s_settings);
  bool filter_notice_saved = persist_exists(FILTER_NOTICE_ACK_KEY);
  s_filter_notice_acknowledged = filter_notice_saved && persist_read_bool(FILTER_NOTICE_ACK_KEY);
  s_filter_notice_pending_saved = filter_notice_saved && !s_filter_notice_acknowledged;
  apply_backlight();
  s_catalogs_ready = catalog_init();
  ResHandle ephemeris_resource = resource_get_handle(RESOURCE_ID_EPHEMERIS_PACK);
  s_ephemeris_ready = astro_ephemeris_init(&s_ephemeris, catalog_resource_read,
                                            ephemeris_resource);
  if (!s_catalogs_ready) ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not initialize catalog resources");
  if (!s_ephemeris_ready) ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not initialize ephemeris resources");
  selection_migrate();
  favorites_init();
  if (s_catalogs_ready) visibility_load(settings_existed);
  uint16_t saved_id;
  uint8_t saved_catalog = 0;
  // A catalog that is no longer in the pack falls back to the first one.
  if (selection_active(&saved_id)) catalog_find(saved_id, &saved_catalog);
  // A phone catalog whose cached copy is gone opens the first catalog; nothing is fetched at launch.
  if (catalog_phone_supported() && s_catalogs_ready &&
      catalog_availability(saved_catalog, NULL) == CACHE_MISSING) {
    saved_catalog = 0;
  }
  // A hidden saved catalog opens the next shown one; its saved object is kept.
  if (s_catalogs_ready) {
    uint16_t id;
    if (catalog_entry(saved_catalog, &id, NULL) && !visibility_shown(id)) {
      saved_catalog = visibility_step(saved_catalog, 1);
    }
  }
  // A saved Favorites selection whose object cannot be read opens the first catalog.
  if (s_catalogs_ready && select_catalog(saved_catalog, false, NULL) != SEARCH_MATCH &&
      (!saved_catalog || select_catalog(0, false, NULL) != SEARCH_MATCH)) {
    s_catalogs_ready = false;
  }
  if (!ui_init(click_provider)) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not initialize user interface");
    return;
  }
  s_ui_ready = true;
  app_message_register_inbox_received(inbox_received);
  app_message_register_inbox_dropped(inbox_dropped);
  app_message_register_outbox_sent(outbox_sent);
  app_message_register_outbox_failed(outbox_failed);
  AppMessageResult result = app_message_open(512, 64);
  if (result != APP_MSG_OK) {
    ASTRO_LOG_CODE(APP_LOG_LEVEL_ERROR, "Could not open AppMessage", result);
  }
  if (catalog_phone_supported()) catalog_sync_init(catalog_loaded, directory_changed);
  location_init(location_changed);
  connection_service_subscribe((ConnectionHandlers){.pebble_app_connection_handler = connection_changed});
  tick_timer_service_subscribe(MINUTE_UNIT, tick);
  test_sgp4_init();
  calculate_position(true);
  schedule_event();
  if (filter_notice_saved && !s_filter_notice_acknowledged) show_filter_notice();
  else update_display();
  ASTRO_LOG(APP_LOG_LEVEL_INFO, "Pebble PushTo Tool started; free heap: %lu bytes",
          (unsigned long)heap_bytes_free());
}

static void deinit(void) {
  if (s_save_timer) {
    cancel_timer(&s_save_timer);
    save_selection(NULL);
  }
  if (catalog_phone_supported()) {
    cancel_timer(&s_load_timer);
    cancel_timer(&s_elements_timer);
    cancel_timer(&s_hold_refresh_timer);
    catalog_sync_cancel();
  }
  cancel_timer(&s_event_timer);
  pass_cancel();
  cancel_timer(&s_prefetch_timer);
  cancel_timer(&s_repeat_timer);
  cancel_timer(&s_step_timer);
  cancel_timer(&s_banner_timer);
  cancel_timer(&s_flashlight_timer);
  flashlight_off(NULL);
  location_deinit();
  cancel_timer(&s_refresh_timer);
  favorites_deinit();
  tick_timer_service_unsubscribe();
  connection_service_unsubscribe();
  app_message_deregister_callbacks();
#if defined(PBL_RGB_BACKLIGHT)
  light_set_system_color();
#endif
  ui_deinit();
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
