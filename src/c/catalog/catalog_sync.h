#pragma once

#include "catalog_cache.h"

// Watch side of the phone catalog transfer (DESIGN §8.8, §10.2): stop-and-wait, one message in
// flight, each answered by a CAT_ACK. The phone side is src/pkjs/catalog_sync.js.

// `done` runs when a transfer started with catalog_sync_start ends (not when it is cancelled);
// `directory_changed` when the phone's directory changed or a catalog was deleted.
typedef void (*CatalogSyncDone)(uint16_t catalog_id, CatalogStatus status);
void catalog_sync_init(CatalogSyncDone done, void (*directory_changed)(void));
void catalog_sync_deinit(void);
// Asks the phone for the blobs of the phone catalog at catalog index `index` that the cache lacks.
bool catalog_sync_start(uint8_t index);
// Stops the transfer without calling `done`; what was written stays incomplete and unused.
void catalog_sync_cancel(void);
// Handles the CAT_* keys of an incoming message; true if it had any.
bool catalog_sync_process(DictionaryIterator *iterator);
