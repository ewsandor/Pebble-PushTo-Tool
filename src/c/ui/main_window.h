#pragma once

#include <pebble.h>

typedef enum {
  STATUS_ICON_NONE,
  STATUS_ICON_LOCATION,
  STATUS_ICON_LOCATION_PROBLEM,
  STATUS_ICON_CLOCK,
  STATUS_ICON_WARNING,
} StatusIcon;

typedef struct {
  bool inverted;
  bool precise;  // Maximum precision is 0.01 degree (else 0.1).
  // Display step index per axis (0..4 = 0.01..1 degree), 255 when not shown; markers such as
  // "(±0.025)", the estimated error, when the axis is coarser than the maximum precision, else empty.
  uint8_t az_step, el_step;
  char az_marker[12], el_marker[12];
  bool no_coordinates;
  bool flashlight;
  bool animate;
  StatusIcon icon;
  char clock[20];
  char temperature[16];
  char label[100];
  char azimuth[24];
  char elevation[24];
  char event[32];
  char magnitude[16];
  char reason[40];
  bool banner;
  bool working;
  bool filter_notice;
  const char *banner_message;
  const char *banner_catalog;
  const char *banner_id;
  const char *banner_name;
  char banner_coordinates[40];
  uint16_t banner_index;
  uint16_t banner_count;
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
void ui_capture_next_frame(uint32_t request);
