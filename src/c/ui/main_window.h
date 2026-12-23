#pragma once

#include <pebble.h>

// emery and gabbro: larger coordinate fonts, 25 px icons and a label that can be shortened.
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
#define LARGE_COORDINATE_LAYOUT
#endif

typedef enum {
  STATUS_ICON_NONE,
  STATUS_ICON_LOCATION,
  STATUS_ICON_LOCATION_PROBLEM,
  STATUS_ICON_CLOCK,
  STATUS_ICON_WARNING,
  // The flashlight indicator, drawn from ScreenState.flashlight; ScreenState.icon never holds it.
  STATUS_ICON_FLASHLIGHT,
} StatusIcon;

// Self-contained: ui_update() copies it, so the caller may change its own state afterwards.
// A screen is drawn either as the main screen or as a banner, so their texts share storage:
// the label, coordinates, markers, rise/set and magnitude are valid only while `banner` is
// false, the banner text only while it is true. `banner_message` and the object texts of a
// banner share storage too: `has_message` says which.
typedef struct {
  bool inverted;
  bool precise;  // 0.01 degree digits (else 0.1).
  bool no_coordinates;
  bool flashlight;
  bool animate;
  bool banner;
  bool working;
  bool filter_notice;
  bool has_message;  // banner: the message below, else the object texts.
  StatusIcon icon;
  // The object's type icon, 1-based in the order of tools/build_type_icons.py; 0 for none.
  uint8_t type_icon;
#if defined(LARGE_COORDINATE_LAYOUT)
  // Length of the ID that may replace a `label` that does not fit (it is followed by stand-in
  // type words only); 0 if the label must not be shortened.
  uint8_t label_id_len;
#endif
  char clock[20];
  char temperature[16];
  // A static l10n string, or "" for none.
  const char *reason;
  // A shorter reason (static l10n string, or NULL) drawn when `reason` does not fit the footer.
  const char *reason_short;
  // Object type label (a static l10n string); empty or NULL for none.
  const char *banner_type;
  uint16_t banner_index;
  uint16_t banner_count;
  union {
    struct {  // main screen (banner false)
      char label[100];
      char azimuth[24];
      char altitude[24];
      // The estimated error, such as "(±0.025)", when it exceeds half the last digit; else empty.
      char az_marker[12], alt_marker[12];
      char event[32];
#if defined(ASTRO_SATELLITES)
      // Shorter forms of `event`, longest first, for when it does not fit; empty for none (the
      // satellite pass footer: drop " in", or "No pass in 2d" and "No pass").
      char event_alt[2][16];
      // True when `magnitude` holds a satellite pass's maximum elevation ("67°"): the right-hand
      // text is then "max 67°", not "Mag ..." (satellites have no magnitude).
      bool magnitude_is_max;
      // The target is a satellite: the second caption reads EL, not ALT.
      bool satellite;
#endif
      char magnitude[16];
    };
    union {  // banner (banner true)
      char banner_message[128];
      struct {
        char banner_catalog[40];
        // Used on rectangular screens when the title and index do not fit on one row.
        char banner_catalog_short[24];
        char banner_id[32];
        char banner_name[64];
        char banner_coordinates[40];
      };
    };
  };
} ScreenState;

// The direction the screen content moves when it changes.
typedef enum {
  UI_SLIDE_NONE,
  UI_SLIDE_UP,
  UI_SLIDE_DOWN,
  UI_SLIDE_LEFT,
  UI_SLIDE_RIGHT,
} UiSlide;

bool ui_init(ClickConfigProvider click_provider);
void ui_deinit(void);
void ui_set_click_config_provider(ClickConfigProvider click_provider);
// The state is copied, so the caller may change it after the call.
void ui_update(const ScreenState *state);
// The next ui_update() pushes the shown screen off in this direction, also when
// it opens the banner. Opening or closing the banner without a slide uses its
// own transition.
void ui_slide_next_update(UiSlide slide);
// The next ui_update() nudges the screen in this direction and back, to show
// that there was nothing further to move to.
void ui_bump_next_update(UiSlide direction);
// True while a screen transition animation is running. Callers keep heavy work
// off these frames.
bool ui_transition_active(void);
#if defined(ASTRO_SATELLITES)
// True while the main window is the top window of the app (no other window above it).
bool ui_main_window_is_top(void);
#endif
void ui_capture_next_frame(uint32_t request);
