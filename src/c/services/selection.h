#pragma once

#include <pebble.h>

// Selection memory, keyed by permanent catalog ID (DESIGN §8.7, §10.3).

// Moves selections saved by versions that keyed them by catalog position. Run once at launch,
// before reading a selection; it does nothing once the old keys are gone.
void selection_migrate(void);
// The catalog ID that was active at exit; false if none was saved.
bool selection_active(uint16_t *catalog_id);
// The object index last selected in a catalog; false if none was saved.
bool selection_object(uint16_t catalog_id, int32_t *object_index);
bool selection_save(uint16_t catalog_id, uint16_t object_index);
// True for the five catalogs of the v0.6.1 registry, which an upgrade keeps shown (DESIGN §8.7).
bool selection_is_legacy(uint16_t catalog_id);
