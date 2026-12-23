#pragma once

#include "catalog.h"

#include <pebble.h>

/* The Favorites catalog (issue #7, DESIGN §8.9): a list of references to objects of the built-in
 * catalogs, kept in RAM in the order they were added. The phone holds the master list; the watch
 * keeps a cached copy (persist keys 14 and 15) and the changes the phone has not confirmed yet
 * (key 16), so favorites work with no phone. */

#if defined(ASTRO_LOW_MEMORY)
#define FAVORITES_LIMIT 50
#else
#define FAVORITES_LIMIT 100
#endif
// Distinct objects changed on the watch that no stored phone list reflects yet.
#define FAVORITES_MAX_PENDING 16
// Entries beyond the limit: removed favorites that stay until a received list reflects the change.
#define FAVORITES_SLACK FAVORITES_MAX_PENDING

typedef enum {
  FAVORITES_ADDED,
  FAVORITES_REMOVED,
  FAVORITES_FULL,          // the list is at the watch's limit; nothing changed
  FAVORITES_PHONE_NEEDED,  // too many unconfirmed changes; nothing changed
} FavoritesChange;

/* A reference is 24 bits: the source catalog's ID (bits 0-14) and the object's index there
 * (bits 15-23). Only built-in catalogs (IDs 1 to 0x7FFF) can be referenced. */
static inline uint32_t favorites_make_ref(uint16_t catalog_id, uint16_t index) {
  return (uint32_t)(catalog_id & 0x7FFF) | ((uint32_t)index << 15);
}
static inline uint16_t favorites_ref_catalog(uint32_t ref) { return (uint16_t)(ref & 0x7FFF); }
static inline uint16_t favorites_ref_index(uint32_t ref) { return (uint16_t)((ref >> 15) & 0x1FF); }
// Whether an object of this catalog at this index can be a favorite.
static inline bool favorites_can_reference(uint16_t catalog_id, uint16_t index) {
  return catalog_id && catalog_id <= 0x7FFF && index < 512;
}

// Loads the stored list and applies the stored unconfirmed changes.
void favorites_init(void);
// Saves the changes no received list reflects yet to key 16 (if they differ); exit only.
void favorites_deinit(void);
/* The list holds entries: the favorites, in the order they were added, and the ones removed on
 * the watch that the phone has not confirmed yet (they stay until it does, so the one on screen
 * stays on screen). Catalog positions index the entries. */
uint8_t favorites_count(void);
// Favorites that are not removed.
uint8_t favorites_shown(void);
// Position in the entries of the object of this reference; false if there is no entry.
bool favorites_find(uint32_t ref, uint16_t *position);
// Whether the entry at a position is removed (and must be skipped).
bool favorites_removed(uint16_t position);
// Reads the object a reference names through its source catalog; false if there is none.
bool favorites_reference_object(uint32_t ref, CatalogObject *object);
// Reads the object at a position through its source catalog.
bool favorites_object(uint16_t position, CatalogObject *object);
// Makes the object a favorite if it is not one, else removes it, and sends the change.
FavoritesChange favorites_toggle(uint32_t ref);
// Handles the favorites keys of an AppMessage (FAV_RESULT, FAV_LIST). True if the entries changed.
bool favorites_process(DictionaryIterator *iterator);
// True once after the phone refused an add because its list is full.
bool favorites_full_refused(void);
// Persist writes of favorites values since launch (the TEST_FAVORITES line).
uint32_t favorites_writes(void);
// Sends the changes the phone has not confirmed again (JS_READY, reconnect).
void favorites_resend(void);
// Asks the phone for its list, after the unconfirmed changes.
void favorites_request(void);
// The outbox is free again / a message failed.
void favorites_outbox_sent(void);
void favorites_outbox_failed(void);
