#pragma once

#include <pebble.h>

// Which catalogs Select cycles through (DESIGN §8.7). The phone sends the hidden catalog IDs.
#define VISIBILITY_MAX_HIDDEN 16

// Call after catalog_init. Reads the saved list; without one, a new install hides the catalogs
// flagged hidden by default, and an upgrade does the same except for the v0.6.1 catalogs
// (selection_is_legacy), which it keeps shown.
void visibility_load(bool settings_existed);
// Applies CFG_HIDDEN_CATALOGS if the message has it; true if the list changed.
bool visibility_apply(DictionaryIterator *iterator);
bool visibility_shown(uint16_t catalog_id);
// Pack index of the first shown catalog stepping from `from` (exclusive) in a direction,
// wrapping; returns `from` if it is the only one.
uint8_t visibility_step(uint8_t from, int direction);
