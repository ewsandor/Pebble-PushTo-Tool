#include "main_window.h"

#include "../logging.h"
#include "../services/l10n.h"

#include <stdio.h>
#include <string.h>

#define DEG "\xc2\xb0"

// Gothic 18 ink starts 7 px below the text origin. Allow for descenders
// in the footer, but center the clock/temperature on the digit height.
#define GOTHIC_18_INK_TOP 7
#define STATUS_TEXT_INK_H 11
#define FOOTER_TEXT_INK_H 14

// Held buttons repeat 200 ms after a step finishes, so a slide never queues up.
#define SLIDE_MS 200
#define CRT_OPEN_MS 250
// Returning to the main screen is quicker, like the OS dismissing a window.
#define CRT_CLOSE_MS 150
#define BUMP_MS 200
// A bump moves the screen by this fraction of its height or width.
#define BUMP_FRACTION 16

#if defined(PBL_PLATFORM_EMERY)
#define CAPTION_INK_TOP GOTHIC_18_INK_TOP
#define CAPTION_INK_H 11
#else
#define CAPTION_INK_TOP 5
#define CAPTION_INK_H 9
#endif

// Gabbro's main screen, in visible ink: each caption is this far above its value, and the gaps
// between the groups (clock, label, AZ, ALT, footer) are equal at about 13 px.
#define GABBRO_CAPTION_GAP 4
// From the top of one footer line to the next on a round screen: 8 px between the lines.
#define ROUND_FOOTER_LINE_H 19
// A footer of one line is centered in the space of two.
#define ROUND_FOOTER_ONE_LINE_Y (ROUND_FOOTER_LINE_H / 2)
#if defined(PBL_PLATFORM_GABBRO)
#define ROUND_LABEL_INSET 37
#else
#define ROUND_LABEL_INSET 36
#endif

typedef struct {
  int16_t status_h, label_y, label_h, label_ink_top, label_ink_bottom, footer_y;
  const char *status_font, *label_font, *caption_font, *footer_font;
  bool round;
} Layout;

typedef struct {
  const char *key;
  uint8_t ink_top, ink_h;
} CoordinateFont;

// Digit ink relative to the Pebble text origin, in descending size order.
static const CoordinateFont s_coordinate_fonts[] = {
#ifdef LARGE_COORDINATE_LAYOUT
  {FONT_KEY_LECO_60_NUMBERS_AM_PM, 18, 42},
  {FONT_KEY_LECO_42_NUMBERS, 13, 29},
#else
  {FONT_KEY_LECO_38_BOLD_NUMBERS, 11, 27},
  {FONT_KEY_LECO_32_BOLD_NUMBERS, 10, 22},
  {FONT_KEY_LECO_28_LIGHT_NUMBERS, 8, 20},
#endif
};

static Window *s_window;
static Layer *s_canvas;
// The status icons, then the type icons of the shown screen and of the one a transition replaces.
#define TYPE_SLOT (STATUS_ICON_FLASHLIGHT + 1)
static GDrawCommandImage *s_icons[TYPE_SLOT + 2];
static uint32_t s_type_resources[2];  // Of the loaded type icons; 0 for an empty slot.
static const ScreenState *s_screen;
static GFont s_value_font;
static const CoordinateFont *s_value_metrics;
static bool s_font_precise;
static bool s_font_initialized;
static bool s_icons_inverted;
static uint8_t s_icon_errors;
static uint32_t s_capture;

typedef enum {
  TRANSITION_NONE,
  TRANSITION_SLIDE,
  // The banner opens from, and closes to, a line across the middle like a CRT.
  TRANSITION_CRT_OPEN,
  TRANSITION_CRT_CLOSE,
  // The screen nudges toward the pressed direction and springs back.
  TRANSITION_BUMP,
} Transition;

// Duration and curve of each transition.
static const struct {
  uint16_t ms;
  AnimationCurve curve;
} s_transition_timing[] = {
  [TRANSITION_SLIDE] = {SLIDE_MS, AnimationCurveEaseInOut},
  [TRANSITION_CRT_OPEN] = {CRT_OPEN_MS, AnimationCurveEaseOut},
  [TRANSITION_CRT_CLOSE] = {CRT_CLOSE_MS, AnimationCurveEaseOut},
  [TRANSITION_BUMP] = {BUMP_MS, AnimationCurveEaseInOut},
};

// The back layer shows the screen that is uncovered during a transition.
static Layer *s_back;
// Copies of the drawn states, so the outgoing screen can still be drawn while the caller's
// state already holds the next one.
static const ScreenState *s_back_snapshot;
static const ScreenState *s_front_snapshot;
static ScreenState s_snapshots[2];
static uint8_t s_current;
static bool s_shown;
static Animation *s_animation;
static Transition s_transition;
static AnimationProgress s_progress;
// The direction the incoming screen enters from, in whole screens.
static GPoint s_slide_from;
static UiSlide s_pending_slide;
static UiSlide s_pending_bump;

#ifdef LARGE_COORDINATE_LAYOUT
static const uint32_t s_icon_resources[] = {
  0, RESOURCE_ID_ICON_LOCATION_25, RESOURCE_ID_ICON_LOCATION_PROBLEM_25,
  RESOURCE_ID_ICON_CLOCK_25, RESOURCE_ID_ICON_WARNING_25, RESOURCE_ID_ICON_FLASHLIGHT_25};
#else
static const uint32_t s_icon_resources[] = {
   0, RESOURCE_ID_ICON_LOCATION_18, RESOURCE_ID_ICON_LOCATION_PROBLEM_18,
  RESOURCE_ID_ICON_CLOCK_18, RESOURCE_ID_ICON_WARNING_18, RESOURCE_ID_ICON_FLASHLIGHT_18};
#endif

// The type icon resources, which package.json registers in this order per size.
#define TYPE_ICONS(X) \
  X(STAR) X(GALAXY) X(OPEN_CLUSTER) X(GLOBULAR_CLUSTER) X(NEBULA) X(PLANETARY_NEBULA) \
  X(CONSTELLATION) X(OTHER) X(DOUBLE_STAR) X(ASTERISM) X(PLANET) X(DWARF_PLANET) X(ASTEROID) \
  X(MOON) X(VARIABLE_STAR) X(MULTIPLE_STAR) X(SATELLITE) X(SUN) X(MERCURY) X(VENUS) X(MARS) \
  X(JUPITER) X(SATURN) X(URANUS) X(NEPTUNE)
#define TYPE_ICON_INDEX(NAME) TYPE_INDEX_##NAME,
enum { TYPE_ICONS(TYPE_ICON_INDEX) };

#define TYPE_ICON_GAP 4
#ifdef LARGE_COORDINATE_LAYOUT
#define TYPE_ICON_SIZE 25
#define TYPE_ICON(NAME) RESOURCE_ID_TYPE_##NAME##_25
#else
#define TYPE_ICON_SIZE 18
#define TYPE_ICON(NAME) RESOURCE_ID_TYPE_##NAME##_18
#endif
#define TYPE_ICON_ORDER(NAME) _Static_assert( \
    TYPE_ICON(NAME) == TYPE_ICON(STAR) + TYPE_INDEX_##NAME, "type icon resource order");
TYPE_ICONS(TYPE_ICON_ORDER)

#if defined(PBL_PLATFORM_EMERY)
// The banner has the icon above the ID.
#define BANNER_ICON(NAME) RESOURCE_ID_TYPE_##NAME##_50
#define BANNER_ICON_ORDER(NAME) _Static_assert( \
    BANNER_ICON(NAME) == BANNER_ICON(STAR) + TYPE_INDEX_##NAME, "banner icon resource order");
TYPE_ICONS(BANNER_ICON_ORDER)
#endif

static Layout layout(void) {
#if defined(PBL_PLATFORM_EMERY)
  return (Layout){.status_h = 24, .label_y = 24, .label_h = 26, .label_ink_top = 5, .label_ink_bottom = 30, .footer_y = 200,
    .status_font = FONT_KEY_GOTHIC_18_BOLD, .label_font = FONT_KEY_GOTHIC_24_BOLD,
    .caption_font = FONT_KEY_GOTHIC_18_BOLD, .footer_font = FONT_KEY_GOTHIC_18};
#elif defined(PBL_PLATFORM_GABBRO)
  // label_y and ROUND_LABEL_INSET keep a full-width label at least 6 px inside the circle without
  // making "M13: Hercules Cluster" smaller. label_ink_bottom is the label's baseline, and footer_y
  // is the top of the capitals in the footer's first line.
  return (Layout){.label_y = 40, .label_h = 26, .label_ink_bottom = 24, .footer_y = 211, .round = true,
    .status_font = FONT_KEY_GOTHIC_18_BOLD, .label_font = FONT_KEY_GOTHIC_24_BOLD,
    .caption_font = FONT_KEY_GOTHIC_14_BOLD, .footer_font = FONT_KEY_GOTHIC_18};
#elif defined(PBL_ROUND)
  return (Layout){.label_y = 27, .label_h = 22, .label_ink_bottom = 21, .round = true,
    .status_font = FONT_KEY_GOTHIC_14_BOLD, .label_font = FONT_KEY_GOTHIC_18_BOLD,
    .caption_font = FONT_KEY_GOTHIC_14_BOLD};
#else
  return (Layout){.status_h = 20, .label_y = 18, .label_h = 22, .label_ink_top = 7, .label_ink_bottom = 19, .footer_y = 144,
    .status_font = FONT_KEY_GOTHIC_18_BOLD, .label_font = FONT_KEY_GOTHIC_18_BOLD,
    .caption_font = FONT_KEY_GOTHIC_14_BOLD, .footer_font = FONT_KEY_GOTHIC_18};
#endif
}

static void draw_text(GContext *context, const char *text, const char *font,
                      GRect rect, GTextAlignment alignment) {
  if (!text || !text[0] || !font) {
    return;
  }
  graphics_draw_text(context, text, fonts_get_system_font(font), rect,
                     GTextOverflowModeTrailingEllipsis, alignment, NULL);
}

static int text_width(const char *text, const char *font) {
  if (!text || !text[0]) {
    return 0;
  }
  return graphics_text_layout_get_content_size(text, fonts_get_system_font(font),
      GRect(0, 0, 500, 60), GTextOverflowModeWordWrap, GTextAlignmentLeft).w;
}

static const char *fit_font(const char *text, int width, const char *const *fonts,
                            unsigned count) {
  for (unsigned i = 0; i < count; ++i) {
    if (text_width(text, fonts[i]) <= width) return fonts[i];
  }
  return fonts[count - 1];
}

// The index of the first font of `fonts` from `first` (largest first) in which `text`, wrapped
// to `width` and centered, is at most `max_h` high; the last if none is. `height` gets the
// text height in that font.
static unsigned fit_font_height(const char *text, int width, int max_h,
                                   const char *const *fonts, unsigned count, unsigned first,
                                   int *height) {
  unsigned i = first;
  int h;
  while ((h = graphics_text_layout_get_content_size(text, fonts_get_system_font(fonts[i]),
             GRect(0, 0, width, 1000), GTextOverflowModeWordWrap, GTextAlignmentCenter).h) >
             max_h && i + 1 < count) {
    ++i;
  }
  if (height) *height = h;
  return i;
}

static void choose_font(const Layout *item, int16_t width) {
  int available = item->round ? width - 40 : width - 8;
  const char *widest = s_screen->precise ? "359.99" DEG : "359.9" DEG;
  unsigned i = 0;
#ifdef LARGE_COORDINATE_LAYOUT
  if (s_screen->precise) i = 1;
#endif
  while (i + 1 < ARRAY_LENGTH(s_coordinate_fonts) &&
         text_width(widest, s_coordinate_fonts[i].key) > available) ++i;
  s_value_metrics = &s_coordinate_fonts[i];
  s_value_font = fonts_get_system_font(s_value_metrics->key);
  s_font_precise = s_screen->precise;
  s_font_initialized = true;
}

static void draw_coordinates(GContext *context, GSize size, const Layout *item) {
  int width = size.w;
  int digit_top = s_value_metrics->ink_top;
  int digit_h = s_value_metrics->ink_h;
  int y = item->label_y - 2 + item->label_ink_bottom;
#if defined(PBL_PLATFORM_GABBRO)
  // Three equal gaps: label to AZ, AZ value to ALT, and ALT value to the footer.
  int caption_gap = GABBRO_CAPTION_GAP;
  int spare = item->footer_y - y - 2 * (CAPTION_INK_H + caption_gap + digit_h);
#else
  // Chalk has no footer; reserve the narrow bottom of its circular display.
  int bottom = item->footer_font ? item->footer_y : size.h - 18;
  int spare = bottom - y - 2 * (CAPTION_INK_H + digit_h);
#endif
  GTextAlignment caption_align = item->round ? GTextAlignmentCenter : GTextAlignmentLeft;
  GTextAlignment value_align = item->round ? GTextAlignmentCenter : GTextAlignmentRight;
  StringId captions[] = {STR_AZ, STR_ALT};
#if defined(ASTRO_SATELLITES)
  if (s_screen->satellite) captions[1] = STR_EL;  // The satellite tracking term.
#endif
  const char *values[] = {s_screen->azimuth, s_screen->altitude};
  const char *markers[] = {s_screen->az_marker, s_screen->alt_marker};

  // Distribute spare pixels across the gaps, at most one pixel apart.
  for (int i = 0; i < 2; ++i) {
#if defined(PBL_PLATFORM_GABBRO)
    int caption_y = y + ((i + 1) * spare + 1) / 3;
    int value_y = caption_y + CAPTION_INK_H + caption_gap;
#else
    int caption_y = y + ((2 * i + 1) * spare + 2) / 5;
    int value_y = y + CAPTION_INK_H + ((2 * i + 2) * spare + 2) / 5;
#endif
    char caption[32];
    snprintf(caption, sizeof(caption), "%s%s%s", l10n(captions[i]), markers[i][0] ? " " : "",
             markers[i]);
    draw_text(context, caption, item->caption_font,
              GRect(item->round ? 0 : 4, caption_y - CAPTION_INK_TOP,
                    item->round ? width : width - 8, 20), caption_align);
    graphics_draw_text(context, values[i], s_value_font,
                       GRect(0, value_y - digit_top, width - (item->round ? 0 : 4), 60),
                       GTextOverflowModeFill, value_align, NULL);
    if (s_capture) {
      int ink_w = graphics_text_layout_get_content_size(values[i], s_value_font,
        GRect(0, 0, 500, 60), GTextOverflowModeFill, value_align).w;
      int x = item->round ? (width - ink_w) / 2 : width - 4 - ink_w;
      APP_LOG(APP_LOG_LEVEL_INFO, "TEST_ROW %lu %d %d %d %d %d",
              (unsigned long)s_capture, i, x, value_y, ink_w, digit_h);
    }
    y += CAPTION_INK_H + digit_h;
#if defined(PBL_PLATFORM_GABBRO)
    y += caption_gap;
#endif
  }
}

static void draw_separator(GContext *context, int width, int y) {
  graphics_context_set_stroke_color(context, s_screen->inverted ? GColorWhite : GColorBlack);
  graphics_context_set_stroke_width(context, 1);
  graphics_draw_line(context, GPoint(0, y), GPoint(width, y));
}

static void draw_icon(GContext *context, unsigned icon, int x, int y, int size) {
  if (!icon || icon >= ARRAY_LENGTH(s_icons)) {
    return;
  }
  if (!s_icons[icon]) {
    int text_y = y + (size - STATUS_TEXT_INK_H) / 2 - GOTHIC_18_INK_TOP;
    draw_text(context, "!", FONT_KEY_GOTHIC_18_BOLD, GRect(x, text_y, size, size),
              GTextAlignmentCenter);
    return;
  }
  gdraw_command_image_draw(context, s_icons[icon], GPoint(x, y));
}

static GColor invert_icon_color(GColor color) {
  if (!gcolor_equal(color, GColorClear)) color.argb ^= 0x3f;
  return color;
}

static bool invert_icon_command(GDrawCommand *command, uint32_t index, void *context) {
  (void)index;
  (void)context;
  gdraw_command_set_fill_color(command, invert_icon_color(gdraw_command_get_fill_color(command)));
  gdraw_command_set_stroke_color(command, invert_icon_color(gdraw_command_get_stroke_color(command)));
  return true;
}

static void invert_icon(GDrawCommandImage *image) {
  gdraw_command_list_iterate(gdraw_command_image_get_command_list(image), invert_icon_command, NULL);
}

static void set_icon_theme(bool inverted) {
  if (s_icons_inverted == inverted) return;
  for (unsigned i = 1; i < ARRAY_LENGTH(s_icons); ++i) {
    if (s_icons[i]) invert_icon(s_icons[i]);
  }
  s_icons_inverted = inverted;
}

// Loads `resource` into the empty slot `icon` of s_icons; resource 0 is no icon.
static void load_icon(unsigned icon, uint32_t resource) {
  if (!resource || s_icons[icon]) return;
  s_icons[icon] = gdraw_command_image_create_with_resource(resource);
  if (!s_icons[icon]) {
    if (!(s_icon_errors & (1u << icon))) {
      ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not load icon %u", icon);
      s_icon_errors |= 1u << icon;
    }
  } else {
    if (s_icons_inverted) invert_icon(s_icons[icon]);
    s_icon_errors &= ~(1u << icon);
  }
}

static void unload_icon(unsigned icon) {
  if (!s_icons[icon]) return;
  gdraw_command_image_destroy(s_icons[icon]);
  s_icons[icon] = NULL;
}

static bool flashlight_visible(const ScreenState *state) {
#if defined(PBL_ROUND)
  return state->flashlight && state->icon == STATUS_ICON_NONE;
#else
  return state->flashlight;
#endif
}

// The resource of the type icon that a screen draws, or 0.
static uint32_t type_resource(const ScreenState *state) {
  if (!state->type_icon || (state->banner && state->has_message)) return 0;
#ifndef LARGE_COORDINATE_LAYOUT
  if (!state->banner) return 0;  // No icon on the small main screens: the label needs the width.
#endif
#if defined(PBL_PLATFORM_EMERY)
  if (state->banner) return BANNER_ICON(STAR) + state->type_icon - 1;
#endif
  return TYPE_ICON(STAR) + state->type_icon - 1;
}

// Type icon slot i belongs to s_snapshots[i].
static void update_type_icons(const ScreenState *state, const ScreenState *outgoing) {
  for (unsigned i = 0; i < 2; ++i) {
    const ScreenState *screen = &s_snapshots[i];
    uint32_t resource = screen == state || screen == outgoing ? type_resource(screen) : 0;
    if (resource == s_type_resources[i]) continue;
    unload_icon(TYPE_SLOT + i);
    load_icon(TYPE_SLOT + i, resource);
    s_type_resources[i] = s_icons[TYPE_SLOT + i] ? resource : 0;
  }
}

// The loaded type icon of the screen being drawn, or NULL.
static GDrawCommandImage *type_image(void) {
  return s_icons[TYPE_SLOT + (s_screen - s_snapshots)];
}

// Keeps the icons of both screens loaded while a transition draws them.
static void update_icons(const ScreenState *state, const ScreenState *outgoing) {
  for (unsigned i = 1; i <= STATUS_ICON_WARNING; ++i) {
    if (i != state->icon && (!outgoing || i != outgoing->icon)) unload_icon(i);
  }
  load_icon(state->icon, s_icon_resources[state->icon]);
  if (outgoing) load_icon(outgoing->icon, s_icon_resources[outgoing->icon]);
  if (flashlight_visible(state) || (outgoing && flashlight_visible(outgoing))) {
    load_icon(STATUS_ICON_FLASHLIGHT, s_icon_resources[STATUS_ICON_FLASHLIGHT]);
  } else {
    unload_icon(STATUS_ICON_FLASHLIGHT);
  }
  update_type_icons(state, outgoing);
}

#if defined(ASTRO_SATELLITES)
/* The event text that fits `room` pixels: the full text, else its shorter forms in turn (only the
 * satellite pass footer has them, DESIGN section 9.6), else the shortest, which is then clipped. */
static const char *fit_event(const Layout *item, int room) {
  const char *chosen = s_screen->event;
  if (text_width(chosen, item->footer_font) <= room) return chosen;
  for (unsigned i = 0; i < sizeof(s_screen->event_alt) / sizeof(s_screen->event_alt[0]); ++i) {
    if (!s_screen->event_alt[i][0]) break;
    chosen = s_screen->event_alt[i];
    if (text_width(chosen, item->footer_font) <= room) break;
  }
  return chosen;
}

// The one footer line of a round screen without magnitude: where the circle is still wide.
static void draw_round_event(GContext *context, GRect bounds, const Layout *item) {
  int width = bounds.size.w;
  int room = width - 120;  // the circle is narrow here: keep clear of its edge
  int y = item->footer_y + ROUND_FOOTER_ONE_LINE_Y - GOTHIC_18_INK_TOP;
  draw_text(context, fit_event(item, room), item->footer_font,
            GRect((width - room) / 2, y, room, 22), GTextAlignmentCenter);
}
#endif

// The right-hand footer text: "Magnitude 1.2", or "Peak elevation 67°" for a satellite pass's
// peak elevation (DESIGN section 9.4); the short form is "mag 1.2" or "Peak EL 67°".
static void right_text(char *buffer, size_t size, bool long_form) {
#if defined(ASTRO_SATELLITES)
  if (s_screen->magnitude_is_max) {
    snprintf(buffer, size, "%s %s", l10n(long_form ? STR_PEAK : STR_PEAK_SHORT),
             s_screen->magnitude);
    return;
  }
#endif
  snprintf(buffer, size, "%s %s", l10n(long_form ? STR_MAGNITUDE : STR_MAG_SHORT),
           s_screen->magnitude);
}

/* The top of the footer text on a rectangular screen: centered under the separator. The
 * banner's AZ/ALT preview uses the same row. */
static int footer_text_y(GRect bounds, const Layout *item) {
  int top = item->footer_y + 1;
  return top + (bounds.size.h - top - FOOTER_TEXT_INK_H) / 2 - GOTHIC_18_INK_TOP;
}

static void draw_footer(GContext *context, GRect bounds, const Layout *item) {
  if (!item->footer_font) {
    return;
  }
  int width = bounds.size.w;
  int footer_y = item->footer_y;
  int text_y = footer_y;
  if (!item->round) {
    draw_separator(context, width, footer_y);
    text_y = footer_text_y(bounds, item);
  } else {
    text_y += ROUND_FOOTER_ONE_LINE_Y - GOTHIC_18_INK_TOP;  // For a reason, which is one line.
  }
  if (s_screen->no_coordinates) {
    // A round screen shows a reason as its status icon only, except with no icon (empty Favorites).
    if (!item->round || (s_screen->icon == STATUS_ICON_NONE && s_screen->reason[0])) {
      const char *reason = s_screen->reason;
      if (s_screen->reason_short && text_width(reason, item->footer_font) > width - 8) {
        reason = s_screen->reason_short;
      }
      draw_text(context, reason, item->footer_font,
                GRect(4, text_y, width - 8, 24), GTextAlignmentCenter);
    }
    return;
  }
  // Static scratch: drawing is not reentrant, and the app stack is only 2 KB (issue #66).
  static char magnitude[32];
  magnitude[0] = '\0';
  if (item->round) {
    // The shorter rise/set text goes on the lower line, where the circle is narrowest.
    int line_h = ROUND_FOOTER_LINE_H;
    int magnitude_w = width - 80;
    int event_w = width - 110;
    if (s_screen->magnitude[0]) {
      right_text(magnitude, sizeof(magnitude), true);
      if (text_width(magnitude, item->footer_font) > magnitude_w) {
        right_text(magnitude, sizeof(magnitude), false);
#if defined(ASTRO_SATELLITES)
        // A maximum elevation that does not fit is left out; the event then has the line.
        if (s_screen->magnitude_is_max &&
            text_width(magnitude, item->footer_font) > magnitude_w) {
          magnitude[0] = '\0';
        }
#endif
      }
    }
    int y = footer_y - GOTHIC_18_INK_TOP;
    if (!magnitude[0] || !s_screen->event[0]) y += ROUND_FOOTER_ONE_LINE_Y;
    if (magnitude[0]) {
      draw_text(context, magnitude, item->footer_font,
                GRect((width - magnitude_w) / 2, y, magnitude_w, line_h + 4),
                GTextAlignmentCenter);
      y += line_h;
    }
#if defined(ASTRO_SATELLITES)
    if (!magnitude[0]) {
      draw_round_event(context, bounds, item);
      return;
    }
    const char *round_event = s_screen->magnitude_is_max ? fit_event(item, event_w) : s_screen->event;
#else
    const char *round_event = s_screen->event;
#endif
    draw_text(context, round_event, item->footer_font,
              GRect((width - event_w) / 2, y, event_w, line_h + 4), GTextAlignmentCenter);
    return;
  }
  // The event is never truncated for the right-hand text: a satellite's event takes the shorter
  // forms it has before the maximum elevation goes, which is dropped (or shortened) first.
#if defined(ASTRO_SATELLITES)
  const char *event = s_screen->magnitude[0] && !s_screen->magnitude_is_max ?
                      s_screen->event : fit_event(item, width - 8);
#else
  const char *event = s_screen->event;
#endif
  if (s_screen->magnitude[0]) {
    right_text(magnitude, sizeof(magnitude), true);
    // The event and a gap, then the right-hand text in its long form, its short form or not at all.
    int room = width - 8 - text_width(event, item->footer_font) - (event[0] ? 12 : 0);
    if (text_width(magnitude, item->footer_font) > room) {
      right_text(magnitude, sizeof(magnitude), false);
    }
    if (text_width(magnitude, item->footer_font) > room) magnitude[0] = '\0';
  }
  draw_text(context, event, item->footer_font, GRect(4, text_y, width - 8, 24),
            GTextAlignmentLeft);
  draw_text(context, magnitude, item->footer_font,
            GRect(4, text_y, width - 8, 24), GTextAlignmentRight);
}

/* Draws the type icon at the left edge of `box`, or so that it and `text_w` px of text are
 * centered in it, centered on `cap_mid` (the middle of the text's capitals), and leaves the
 * text's part in `box`. False, with `box` unchanged, without an icon.
 * Not inlined, and it returns before the text is drawn: text drawing is the deepest path of the
 * 2 KB stack (DESIGN section 12.2), so no frame of the icon code is under it. */
static bool __attribute__((noinline)) draw_type_icon(GContext *context, GRect *box, int text_w,
                                                     int cap_mid, bool centered) {
  GDrawCommandImage *image = type_image();
  if (!image) return false;
  // The image is as wide as its drawing (tools/build_type_icons.py), so the gap is the same.
  int lead = gdraw_command_image_get_bounds_size(image).w +
             (centered && !text_w ? 0 : TYPE_ICON_GAP);
  int spare = centered ? box->size.w - lead - text_w : 0;
  if (spare > 0) {
    box->origin.x += spare / 2;
    box->size.w -= spare - 1;
  }
  gdraw_command_image_draw(context, image, GPoint(box->origin.x, cap_mid - TYPE_ICON_SIZE / 2));
  box->origin.x += lead;
  box->size.w -= lead;
  return true;
}

// The type icon and `text` as one group in `box`: at its left edge, or centered.
static inline __attribute__((always_inline)) void draw_type_text(
    GContext *context, const char *text, const char *font, GRect box, int cap_mid,
    bool centered) {
  if (draw_type_icon(context, &box, centered ? text_width(text, font) : 0, cap_mid, centered)) {
    centered = false;
  }
  draw_text(context, text, font, box, centered ? GTextAlignmentCenter : GTextAlignmentLeft);
}

// The main screen's object label; emery and gabbro put the type icon before it.
static inline __attribute__((always_inline)) void draw_label(
    GContext *context, const Layout *item, int x, int width, bool centered) {
  GRect box = GRect(x, item->label_y - 2, width, item->label_h);
  const char *text = s_screen->label, *font = item->label_font;
#ifdef LARGE_COORDINATE_LAYOUT
  // A label that does not fit drops the stand-in type words, then takes a smaller font.
  int cap_mid = box.origin.y + 17;
  GDrawCommandImage *image = type_image();
  int room = width - (image ? gdraw_command_image_get_bounds_size(image).w + TYPE_ICON_GAP : 0);
  static char id[sizeof(s_screen->banner_id)];  // Off the 2 KB stack; see draw_footer.
  if (s_screen->label_id_len && text_width(text, font) > room) {
    memcpy(id, text, s_screen->label_id_len);
    id[s_screen->label_id_len] = '\0';
    text = id;
  }
  if (text_width(text, font) > room) {
    font = FONT_KEY_GOTHIC_18_BOLD;
    box.origin.y += 4;
  }
  draw_type_text(context, text, font, box, cap_mid, centered);
#else
  draw_text(context, text, font, box, centered ? GTextAlignmentCenter : GTextAlignmentLeft);
#endif
}

static void draw_main(GContext *context, GRect bounds, Layout *item) {
  int width = bounds.size.w;
  int icon_size = width >= 200 ? 25 : 18;
  if (!s_font_initialized || s_font_precise != s_screen->precise) {
    choose_font(item, width);
  }
  if (!item->round) {
    // The label's nominal bottom balances names with and without descenders. On emery the label
    // row is as tall as its type icon.
    int label_h = item->label_ink_bottom - item->label_ink_top;
    int spare = item->footer_y - item->status_h - 1 - label_h -
                2 * (CAPTION_INK_H + s_value_metrics->ink_h);
    item->label_y = item->status_h + 1 + spare / 6 - item->label_ink_top + 2;
    int time_y = (item->status_h - STATUS_TEXT_INK_H + 1) / 2 - GOTHIC_18_INK_TOP;
    int icon_y = (item->status_h - icon_size) / 2;
    draw_text(context, s_screen->clock, item->status_font,
              GRect(4, time_y, 100, item->status_h), GTextAlignmentLeft);
    int icons = (s_screen->icon != STATUS_ICON_NONE) + s_screen->flashlight;
    draw_text(context, s_screen->temperature, item->status_font,
              GRect(0, time_y, width - 4 - icons * icon_size, item->status_h),
              GTextAlignmentRight);
    int x = width - icon_size;
    if (s_screen->icon != STATUS_ICON_NONE) {
      draw_icon(context, s_screen->icon, x, icon_y, icon_size);
      x -= icon_size;
    }
    if (s_screen->flashlight) draw_icon(context, STATUS_ICON_FLASHLIGHT, x, icon_y, icon_size);
    draw_separator(context, width, item->status_h);
  } else {
    static char status[40];  // Off the 2 KB stack; see draw_footer.
    unsigned icon = s_screen->icon ? s_screen->icon :
                    (s_screen->flashlight ? STATUS_ICON_FLASHLIGHT : STATUS_ICON_NONE);
    bool show_temperature = width >= 200 && s_screen->temperature[0] && !icon;
    snprintf(status, sizeof(status), "%s%s%s", s_screen->clock,
             s_screen->clock[0] && show_temperature ? "  " : "",
             show_temperature ? s_screen->temperature : "");
    int time_y, icon_y;
#ifdef LARGE_COORDINATE_LAYOUT
    // Inset the row from the narrow top of the circle. Center both elements
    // on the same axis above the catalog's visible glyphs.
    int status_mid = 28;  // Gabbro only; 14 px of clear space above the label's capitals.
    time_y = status_mid - STATUS_TEXT_INK_H / 2 - GOTHIC_18_INK_TOP;
    icon_y = status_mid - (icon_size - 1) / 2;
#else
    int status_mid = item->label_y - 10;
    time_y = status_mid - 4 - 5; // Gothic 14: 9 px of ink starting 5 px down.
    icon_y = status_mid - icon_size / 2;
#endif
    draw_text(context, status, item->status_font,
              GRect(0, time_y, width, 22), GTextAlignmentCenter);
    if (icon) {
      int x = width / 2 + text_width(status, item->status_font) / 2 + 3;
      if (x + icon_size > width - 35) x = width - 35 - icon_size;
      draw_icon(context, icon, x, icon_y, icon_size);
    }
  }
  // One call site, so that no frame of its own is under the label's text drawing.
  draw_label(context, item, item->round ? ROUND_LABEL_INSET : 4,
             width - (item->round ? 2 * ROUND_LABEL_INSET : 8), item->round);
  draw_coordinates(context, bounds.size, item);
  draw_footer(context, bounds, item);
}

static void draw_banner(GContext *context, GRect bounds, const Layout *item) {
  int width = bounds.size.w, height = bounds.size.h;
  bool small = width < 200;
  int top = item->round ? (small ? 18 : 40) : 0;
  int side = item->round ? (small ? 24 : 36) : 4;
  if (s_screen->has_message) {
    GRect message_rect = GRect(side, height / 2 - 32, width - 2 * side, 80);
    if (s_screen->filter_notice) {
      int margin = item->round ? (small ? 30 : 40) : 8;
      message_rect = GRect(side, margin, width - 2 * side, height - 2 * margin);
    }
    static const char *const message_fonts[] = {FONT_KEY_GOTHIC_24_BOLD, FONT_KEY_GOTHIC_18_BOLD,
                                                FONT_KEY_GOTHIC_14_BOLD};
    int message_h;
    const char *message_font = message_fonts[fit_font_height(s_screen->banner_message,
        message_rect.size.w, message_rect.size.h, message_fonts, ARRAY_LENGTH(message_fonts), 0,
        &message_h)];
    if (s_screen->filter_notice && message_h < message_rect.size.h) {
      message_rect.origin.y += (message_rect.size.h - message_h) / 2;
      message_rect.size.h = message_h;
    }
    graphics_draw_text(context, s_screen->banner_message,
      fonts_get_system_font(message_font), message_rect,
      GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    return;
  }
  static char index[24];  // Off the 2 KB stack; see draw_footer.
  snprintf(index, sizeof(index), "%u / %u", s_screen->banner_index, s_screen->banner_count);
  // Rows at fixed heights per screen: the title, then the object type, the ID,
  // the common name (up to two lines) and, on emery and gabbro, the AZ/ALT
  // preview at the bottom edge. A missing line leaves its row empty.
  // Positions are the tops of the capitals. The type, ID and name form one
  // group with equal gaps between glyphs; the group is centered (allowing for
  // a two-line name) between the title and the preview or bottom edge, and the
  // preview is as far from the bottom edge as the title is from the top.
  // The type icon shares the type row; emery instead has a large one above the
  // ID and the type words below the name (see below).
  bool large = width >= 200 && height >= 220;
  int type_cap, id_cap, name_cap, name_h, preview_cap;
  if (item->round) {
    type_cap = small ? 58 : 83;
    id_cap = small ? 79 : 110;
    name_cap = small ? 116 : 149;
    name_h = small ? 44 : 52;
    preview_cap = height - 57;
  } else {
    type_cap = large ? 25 : 39;  // large is emery: the top of its banner icon
    id_cap = large ? 82 : 63;
    name_cap = large ? 123 : 100;
    name_h = large ? 76 : 72;
    preview_cap = height - 18;
  }
  const char *catalog = s_screen->banner_catalog;
  const char *title_font = FONT_KEY_GOTHIC_18_BOLD;
  if (item->round) {
    const char *title_fonts[] = {FONT_KEY_GOTHIC_18_BOLD, FONT_KEY_GOTHIC_14_BOLD};
    title_font = fit_font(catalog, width - 2 * side, title_fonts, ARRAY_LENGTH(title_fonts));
    draw_text(context, catalog, title_font, GRect(side, top, width - 2 * side, 22),
              GTextAlignmentCenter);
    draw_text(context, index, FONT_KEY_GOTHIC_14_BOLD, GRect(0, top + 18, width, 22),
              GTextAlignmentCenter);
  } else {
    // The title shares one row with the index; it falls back to the short title.
    int room = width - 2 * side - 4 - text_width(index, FONT_KEY_GOTHIC_18_BOLD);
    if (text_width(catalog, title_font) > room) title_font = FONT_KEY_GOTHIC_14_BOLD;
    if (text_width(catalog, title_font) > room && s_screen->banner_catalog_short[0]) {
      catalog = s_screen->banner_catalog_short;
      title_font = text_width(catalog, FONT_KEY_GOTHIC_18_BOLD) <= room ?
                   FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD;
    }
    draw_text(context, catalog, title_font, GRect(side, 0, room, 22), GTextAlignmentLeft);
    draw_text(context, index, FONT_KEY_GOTHIC_18_BOLD, GRect(0, 0, width - 4, 22),
              GTextAlignmentRight);
  }
  const char *type = s_screen->banner_type ? s_screen->banner_type : "";
  const char *primary = s_screen->banner_id[0] ? s_screen->banner_id : s_screen->banner_name;
  const char *secondary = s_screen->banner_id[0] ? s_screen->banner_name : "";
  const char *primary_fonts[] = {FONT_KEY_BITHAM_42_BOLD, FONT_KEY_BITHAM_30_BLACK,
                                 FONT_KEY_GOTHIC_28_BOLD, FONT_KEY_GOTHIC_24_BOLD,
                                 FONT_KEY_GOTHIC_18_BOLD};
  // Distance from the top of each font's line box to the middle of its capitals,
  // so every font is drawn on the center line of Bitham 42's 29 px capitals.
  static const uint8_t primary_centers[] = {27, 20, 19, 16, 12};
#if defined(PBL_PLATFORM_EMERY)
  // Two fixed positions, so that nothing moves between the objects of a catalog: one with lines
  // below the ID (room for two name lines and the type words) and a lower one for an ID alone.
  int shift = secondary[0] || type[0] ? 4 : 36;
  id_cap += shift;
  name_cap += shift;
  if (type[0]) name_h = 60;
  GDrawCommandImage *image = type_image();
  if (image) {
    gdraw_command_image_draw(context, image,
                             GPoint((width - gdraw_command_image_get_bounds_size(image).w) / 2,
                                    type_cap + shift));
  }
#else
  // Gothic line boxes start 10 px (24 and 28) or 7 px (18) above the capitals.
  draw_type_text(context, type, large ? FONT_KEY_GOTHIC_24 : FONT_KEY_GOTHIC_18,
                 GRect(side, type_cap - (large ? 10 : 7), width - 2 * side, 28),
                 type_cap + (large ? 7 : 5), true);
#endif
  int id_center = id_cap + 14;
  unsigned primary_step = 0;
  while (primary_step + 1 < ARRAY_LENGTH(primary_fonts) &&
         text_width(primary, primary_fonts[primary_step]) > width - 2 * side) {
    ++primary_step;
  }
  draw_text(context, primary, primary_fonts[primary_step],
            GRect(side, id_center - primary_centers[primary_step], width - 2 * side, 50),
            GTextAlignmentCenter);
  static const uint8_t name_pads[] = {10, 10, 7};
  unsigned name_step = 0;
  int name_used = 0;
  if (secondary[0]) {
    // The largest font that fits the name's row, then ellipsis.
    const char *name_fonts[] = {FONT_KEY_GOTHIC_28_BOLD, FONT_KEY_GOTHIC_24_BOLD,
                                FONT_KEY_GOTHIC_18_BOLD};
    name_step = fit_font_height(secondary, width - 2 * side, name_h, name_fonts,
                                ARRAY_LENGTH(name_fonts), large ? 0 : 1, &name_used);
    graphics_draw_text(context, secondary, fonts_get_system_font(name_fonts[name_step]),
      GRect(side, name_cap - name_pads[name_step], width - 2 * side, name_h),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
#if defined(PBL_PLATFORM_EMERY)
  if (name_used > name_h) name_used = name_h;
  draw_text(context, type, FONT_KEY_GOTHIC_24,
            GRect(side, name_cap - name_pads[name_step] + name_used - 1, width - 2 * side, 28),
            GTextAlignmentCenter);
#endif
  if (s_screen->working) {
    draw_text(context, "...", FONT_KEY_GOTHIC_28_BOLD,
              GRect(side, large ? preview_cap - 14 : height - (item->round ? 48 : 34),
                    width - 2 * side, 34), GTextAlignmentCenter);
  } else if (large && s_screen->banner_coordinates[0]) {
    const char *preview_fonts[] = {FONT_KEY_GOTHIC_18, FONT_KEY_GOTHIC_14};
    const char *preview_font = fit_font(s_screen->banner_coordinates, width - 2 * side,
                                       preview_fonts, ARRAY_LENGTH(preview_fonts));
    // On a rectangular screen, the same row as the main screen's footer text, so that the text
    // does not move when the screen changes between the main screen and a banner.
    int preview_y = item->round ? preview_cap - 6 : footer_text_y(bounds, item);
    draw_text(context, s_screen->banner_coordinates, preview_font,
              GRect(side, preview_y, width - 2 * side, 26), GTextAlignmentCenter);
  }
}

static void place_layer(Layer *layer, GRect frame, GSize screen) {
  layer_set_frame(layer, frame);
  // Content stays where it is on screen when the frame only clips it.
  layer_set_bounds(layer, GRect(0, frame.origin.y > 0 && frame.size.h < screen.h ?
                                   -frame.origin.y : 0, screen.w, screen.h));
  layer_mark_dirty(layer);
}

static void apply_transition(void) {
  if (!s_canvas || !s_back) return;
  GSize screen = layer_get_bounds(window_get_root_layer(s_window)).size;
  GRect full = GRect(0, 0, screen.w, screen.h);
  const ScreenState *current = &s_snapshots[s_current];
  const ScreenState *outgoing = &s_snapshots[s_current ^ 1];
  int32_t remaining = ANIMATION_NORMALIZED_MAX - s_progress;
  s_front_snapshot = current;
  s_back_snapshot = outgoing;
  switch (s_transition) {
    case TRANSITION_SLIDE: {
      // Both screens move together; the incoming one pushes the outgoing one off.
      GPoint in = GPoint(s_slide_from.x * screen.w * remaining / ANIMATION_NORMALIZED_MAX,
                         s_slide_from.y * screen.h * remaining / ANIMATION_NORMALIZED_MAX);
      place_layer(s_canvas, GRect(in.x, in.y, screen.w, screen.h), screen);
      place_layer(s_back, GRect(in.x - s_slide_from.x * screen.w,
                                in.y - s_slide_from.y * screen.h, screen.w, screen.h), screen);
      break;
    }
    case TRANSITION_CRT_OPEN:
    case TRANSITION_CRT_CLOSE: {
      // The banner is always in the front band; closing uncovers the main screen.
      bool open = s_transition == TRANSITION_CRT_OPEN;
      if (!open) {
        s_front_snapshot = outgoing;
        s_back_snapshot = current;
      }
      int16_t height = screen.h * (open ? s_progress : remaining) / ANIMATION_NORMALIZED_MAX;
      place_layer(s_canvas, GRect(0, (screen.h - height) / 2, screen.w, height), screen);
      place_layer(s_back, full, screen);
      break;
    }
    case TRANSITION_BUMP: {
      // Out to the full distance at the midpoint, then back.
      int32_t half = ANIMATION_NORMALIZED_MAX / 2;
      int32_t reach = s_progress < half ? s_progress : ANIMATION_NORMALIZED_MAX - s_progress;
      s_back_snapshot = NULL;
      place_layer(s_canvas, GRect(-s_slide_from.x * screen.w / BUMP_FRACTION * reach / half,
                                  -s_slide_from.y * screen.h / BUMP_FRACTION * reach / half,
                                  screen.w, screen.h), screen);
      break;
    }
    default:
      s_back_snapshot = NULL;
      place_layer(s_canvas, full, screen);
      break;
  }
  layer_set_hidden(s_back, !s_back_snapshot);
}

static void transition_update(Animation *animation, const AnimationProgress progress) {
  if (animation != s_animation) return;
  s_progress = progress;
  apply_transition();
}

static void finish_transition(void) {
  s_transition = TRANSITION_NONE;
  if (s_shown) update_icons(&s_snapshots[s_current], NULL);
  apply_transition();
}

static void transition_stopped(Animation *animation, bool finished, void *context) {
  (void)finished; (void)context;
  // stop_transition() has already finished an animation it unscheduled.
  if (animation != s_animation) return;
  s_animation = NULL;
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Transition stop");
  finish_transition();
}

// Unschedules the running animation without calling transition_stopped's finish.
static void cancel_animation(void) {
  Animation *animation = s_animation;
  s_animation = NULL;
  if (animation) animation_unschedule(animation);
}

static void stop_transition(void) {
  cancel_animation();
  finish_transition();
}

static void start_transition(Transition transition) {
  static const AnimationImplementation implementation = {.update = transition_update};
  Animation *animation = animation_create();
  if (!animation) {
    ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Could not create screen transition");
    return;
  }
  animation_set_implementation(animation, &implementation);
  animation_set_duration(animation, s_transition_timing[transition].ms);
  animation_set_curve(animation, s_transition_timing[transition].curve);
  animation_set_handlers(animation, (AnimationHandlers){.stopped = transition_stopped}, NULL);
  s_animation = animation;
  s_transition = transition;
  s_progress = 0;
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Transition start %d", (int)transition);
  if (!animation_schedule(animation)) {
    s_animation = NULL;
    s_transition = TRANSITION_NONE;
    animation_destroy(animation);
  }
}

static GPoint slide_origin(UiSlide slide) {
  switch (slide) {
    case UI_SLIDE_UP: return GPoint(0, 1);
    case UI_SLIDE_DOWN: return GPoint(0, -1);
    case UI_SLIDE_LEFT: return GPoint(1, 0);
    case UI_SLIDE_RIGHT: return GPoint(-1, 0);
    default: return GPointZero;
  }
}

static Transition choose_transition(const ScreenState *state, UiSlide slide, UiSlide bump,
                                    GPoint *from) {
  if (!state->animate || !s_shown || !s_canvas || !s_back) return TRANSITION_NONE;
  const ScreenState *shown = &s_snapshots[s_current];
  // Theme and precision changes redraw at once.
  if (shown->inverted != state->inverted || shown->precise != state->precise) {
    return TRANSITION_NONE;
  }
  // A press that moves on slides, even when it also opens the banner.
  if (slide != UI_SLIDE_NONE) {
    *from = slide_origin(slide);
    return TRANSITION_SLIDE;
  }
  if (shown->banner != state->banner) {
    return state->banner ? TRANSITION_CRT_OPEN : TRANSITION_CRT_CLOSE;
  }
  if (bump != UI_SLIDE_NONE) {
    *from = slide_origin(bump);
    return TRANSITION_BUMP;
  }
  return TRANSITION_NONE;
}

// The edges of a CRT band are drawn as bright scan lines.
static void draw_band_edges(GContext *context, GRect visible, GSize screen) {
  if (s_transition != TRANSITION_CRT_OPEN && s_transition != TRANSITION_CRT_CLOSE) return;
  if (visible.size.h >= screen.h) return;
  graphics_fill_rect(context, GRect(0, visible.origin.y, screen.w, 2), 0, GCornerNone);
  graphics_fill_rect(context, GRect(0, visible.origin.y + visible.size.h - 2, screen.w, 2),
                     0, GCornerNone);
}

static void canvas_update(Layer *layer, GContext *context) {
  const ScreenState *snapshot = layer == s_back ? s_back_snapshot : s_front_snapshot;
  if (!snapshot) return;
  s_screen = snapshot;
  GRect frame = layer_get_frame(layer);
  GRect bounds = layer_get_bounds(layer);
  // Drawing is relative to the bounds origin; cover all of the visible frame.
  GRect visible = GRect(-bounds.origin.x, -bounds.origin.y, frame.size.w, frame.size.h);
  bounds.origin = GPointZero;
  Layout item = layout();
  GColor background = s_screen->inverted ? GColorBlack : GColorWhite;
  GColor foreground = s_screen->inverted ? GColorWhite : GColorBlack;
  graphics_context_set_fill_color(context, background);
  graphics_fill_rect(context, visible, 0, GCornerNone);
  graphics_context_set_text_color(context, foreground);
  graphics_context_set_stroke_color(context, foreground);
  if (s_screen->banner) draw_banner(context, bounds, &item);
  else draw_main(context, bounds, &item);
  if (layer == s_canvas) {
    graphics_context_set_fill_color(context, foreground);
    draw_band_edges(context, visible, bounds.size);
  }
  if (s_capture && snapshot == &s_snapshots[s_current]) {
    // The label, coordinates, markers, rise/set and magnitude share storage with the banner
    // text: they read as empty during a banner.
    const bool main = !s_screen->banner;
    APP_LOG(APP_LOG_LEVEL_INFO, "TEST_SCREEN %lu %d %d %d %s|%s|%s |%s|%s",
      (unsigned long)s_capture, s_screen->banner, s_screen->inverted,
      s_screen->precise, main ? s_screen->label : "",
      main ? s_screen->azimuth : "", main ? s_screen->altitude : "",
      main ? s_screen->az_marker : "", main ? s_screen->alt_marker : "");
    APP_LOG(APP_LOG_LEVEL_INFO, "TEST_DETAIL %lu %d %d %d %s|%s|%s|%s|%s",
      (unsigned long)s_capture, s_screen->flashlight, s_screen->filter_notice,
      s_screen->icon, s_screen->clock, s_screen->temperature,
      main ? s_screen->event : "", main ? s_screen->magnitude : "", s_screen->reason);
    if (s_screen->banner) {
      APP_LOG(APP_LOG_LEVEL_INFO, "TEST_BANNER %lu %s", (unsigned long)s_capture,
              s_screen->has_message ? s_screen->banner_message : "");
      // The preview row of a selection banner: AZ/ALT, or why there is none (satellites).
      if (!s_screen->has_message) {
        APP_LOG(APP_LOG_LEVEL_INFO, "TEST_PREVIEW %lu %s", (unsigned long)s_capture,
                s_screen->banner_coordinates);
      }
    }
    s_capture = 0;
  }
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_back = layer_create(layer_get_bounds(root));
  s_canvas = layer_create(layer_get_bounds(root));
  if (!s_canvas || !s_back) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not create main display layer");
    if (s_back) layer_destroy(s_back);
    if (s_canvas) layer_destroy(s_canvas);
    s_back = s_canvas = NULL;
    return;
  }
  layer_set_update_proc(s_back, canvas_update);
  layer_set_update_proc(s_canvas, canvas_update);
  layer_set_hidden(s_back, true);
  layer_add_child(root, s_back);
  layer_add_child(root, s_canvas);
}

static void window_unload(Window *window) {
  (void)window;
  stop_transition();
  for (unsigned i = 1; i < ARRAY_LENGTH(s_icons); ++i) {
    unload_icon(i);
  }
  s_type_resources[0] = s_type_resources[1] = 0;
  if (s_canvas) layer_destroy(s_canvas);
  if (s_back) layer_destroy(s_back);
  s_canvas = s_back = NULL;
}

bool ui_init(ClickConfigProvider click_provider) {
  s_window = window_create();
  if (!s_window) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not create application window");
    return false;
  }
  window_set_click_config_provider(s_window, click_provider);
  window_set_window_handlers(s_window, (WindowHandlers){.load = window_load, .unload = window_unload});
  window_stack_push(s_window, true);
  return s_canvas != NULL;
}

void ui_deinit(void) {
  if (s_window) window_destroy(s_window);
  s_window = NULL;
  s_screen = NULL;
  s_front_snapshot = s_back_snapshot = NULL;
  s_shown = false;
  s_pending_slide = s_pending_bump = UI_SLIDE_NONE;
}

#if defined(ASTRO_SATELLITES)
bool ui_main_window_is_top(void) {
  return s_window && window_stack_get_top_window() == s_window;
}
#endif

void ui_set_click_config_provider(ClickConfigProvider click_provider) {
  if (s_window) window_set_click_config_provider(s_window, click_provider);
}

void ui_update(const ScreenState *state) {
  if (!state) return;
  UiSlide slide = s_pending_slide, bump = s_pending_bump;
  s_pending_slide = s_pending_bump = UI_SLIDE_NONE;
  GPoint from = GPointZero;
  Transition transition = choose_transition(state, slide, bump, &from);
  // A bump uncovers the window behind the canvas.
  if (s_window) {
    window_set_background_color(s_window, state->inverted ? GColorBlack : GColorWhite);
  }
  if (transition != TRANSITION_NONE) {
    // An interrupted transition continues from the screen it was bringing in.
    cancel_animation();
    s_current ^= 1;
  }
  s_snapshots[s_current] = *state;
  s_shown = true;
  set_icon_theme(state->inverted);
  if (transition != TRANSITION_NONE) {
    s_slide_from = from;
    start_transition(transition);
  }
  // Turning animations off also ends a transition that is still running.
  if (!state->animate) cancel_animation();
  if (!s_animation) s_transition = TRANSITION_NONE;
  update_icons(&s_snapshots[s_current],
               s_transition != TRANSITION_NONE ? &s_snapshots[s_current ^ 1] : NULL);
  apply_transition();
}

void ui_slide_next_update(UiSlide slide) {
  s_pending_slide = slide;
}

void ui_bump_next_update(UiSlide direction) {
  s_pending_bump = direction;
}

bool ui_transition_active(void) {
  return s_animation != NULL;
}

void ui_capture_next_frame(uint32_t request) {
  // Captured frames show the settled screen.
  stop_transition();
  s_capture = request;
  if (s_canvas) layer_mark_dirty(s_canvas);
}
