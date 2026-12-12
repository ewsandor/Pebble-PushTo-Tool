#pragma once

#include "../astro/astro.h"

#include <pebble.h>

typedef struct {
  uint8_t version;
  uint8_t source;
  uint8_t altitude_known;
  int32_t latitude_e6;
  int32_t longitude_e6;
  int32_t elevation_m;
  uint32_t accuracy_m;
  uint32_t timestamp;
} LocationFix;

typedef enum {
  LOCATION_MISSING,
  LOCATION_ACQUIRING,
  LOCATION_VALID,
  LOCATION_WARNING,
  LOCATION_ERROR,
} LocationStatus;

// Why a location request failed. 1 to 3 are the LOC_ERROR codes the phone sends
// (src/pkjs/index.js); the watch also uses LOCATION_ERR_FAILED for its own failures.
typedef enum {
  LOCATION_ERR_NONE = 0,
  LOCATION_ERR_PROMPT = 1,  // permission not yet asked
  LOCATION_ERR_DENIED = 2,
  LOCATION_ERR_FAILED = 3,  // no fix, timeout, disconnect, bad message or unusable outbox
} LocationError;

typedef void (*LocationChanged)(bool new_fix);

void location_init(LocationChanged changed);
void location_deinit(void);
void location_phone_ready(void);
void location_request(bool forced);
void location_connection_changed(bool connected);
void location_outbox_failed(void);
void location_process_message(DictionaryIterator *iterator);
bool location_observer(AstroObserver *observer);
LocationStatus location_status(time_t now);
// Horizontal accuracy of the current fix in metres; 0 for a manual location or no fix.
uint32_t location_accuracy_m(void);
bool location_denied(void);
