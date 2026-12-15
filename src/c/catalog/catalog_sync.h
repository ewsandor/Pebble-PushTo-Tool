#pragma once

#include "catalog_cache.h"

// Watch side of the phone catalog transfer (DESIGN §8.8, §10.2): stop-and-wait, one message in
// flight, each answered by a CAT_ACK. The phone side is src/pkjs/catalog_phone.js (with catalog_blob.js).

// `done` runs when a transfer started with catalog_sync_start ends (not when it is cancelled);
// `directory_changed` when the phone's directory changed or a catalog was deleted.
typedef void (*CatalogSyncDone)(uint16_t catalog_id, CatalogStatus status);
void catalog_sync_init(CatalogSyncDone done, void (*directory_changed)(void));
// Asks the phone for blob 0 of the phone catalog at catalog index `index` if the cache lacks it
// or it is stale; false if there is nothing to fetch. Never asks for blob 1.
bool catalog_sync_start(uint8_t index);
// Asks for blob 1 (satellite elements, request mask 0x02) of that catalog if catalog_elements_due;
// false if not due. Ends through `done` like catalog_sync_start; both stop a transfer in flight.
bool catalog_sync_elements(uint8_t index);
// Asks the phone to fetch new orbital elements now (request mask 0x04, no blob; `all` adds 0x08:
// even elements that are not stale). Sent whether or
// not blob 1 is due, starts no transfer and gets no direct answer: new elements arrive as a
// changed directory. False if it could not be sent.
bool catalog_sync_refresh_elements(uint8_t index, bool all);
// Whether a transfer is in flight.
bool catalog_sync_active(void);
// Stops the transfer without calling `done`; what was written stays incomplete and unused.
void catalog_sync_cancel(void);
// Handles the CAT_* keys of an incoming message; true if it had any.
bool catalog_sync_process(DictionaryIterator *iterator);
