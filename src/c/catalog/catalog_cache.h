#pragma once

#include <pebble.h>

// Phone-held catalogs cached in persist storage (DESIGN §8.8). The phone's directory lists the
// catalogs; each one is cached in a slot of 128 B chunk keys, written by catalog_sync.c and read
// by catalog.c through one static chunk buffer.

// Catalog IDs from the phone; 1..0x7FFF belong to the built-in pack (§8.3).
#define CATALOG_PHONE_ID_MIN 0x8000u
// From here on: the app's own phone catalogs (satellites 0xFFF0, NGC/IC 0xFFF1), not custom lists.
#define CATALOG_PHONE_ID_RESERVED 0xFFF0u
#define CATALOG_CHUNK_BYTES 128u
// A catalog is one blob of records and strings, plus an optional second blob (satellite elements).
#define CATALOG_BLOBS 2u
// Phone catalogs listed in the directory.
#define CATALOG_DIR_MAX 8u
#define CATALOG_TITLE_BYTES 24u

/* Cache size: phone catalogs exist only on emery and gabbro (1 MB of persist storage, DESIGN
 * §3.8, §8.8): four custom lists, the NGC/IC list and the satellites stay cached
 * together. Slot chunks are counted over both blobs of a catalog. */
#if !defined(CATALOG_CACHE_SLOTS)
#define CATALOG_CACHE_SLOTS 6u
#endif
#if !defined(CATALOG_CACHE_CHUNKS)
#define CATALOG_CACHE_CHUNKS 128u
#endif

// Results of a transfer step; also the status byte of CAT_ACK and CAT_END (DESIGN §10.2).
typedef enum {
  CATALOG_OK = 0,
  CATALOG_ERR_NOT_REQUESTED = 1,
  CATALOG_ERR_TOO_LARGE = 2,
  CATALOG_ERR_BAD_DATA = 3,
  CATALOG_ERR_SEQUENCE = 4,
  CATALOG_ERR_WRITE = 5,
  CATALOG_ERR_CHECKSUM = 6,
  CATALOG_ERR_UNAVAILABLE = 7,  // the phone does not have the catalog
  CATALOG_ERR_TIMEOUT = 8,      // watch only: the phone did not answer
} CatalogStatus;

typedef enum {
  CACHE_MISSING,  // no usable copy
  CACHE_STALE,    // a complete copy that differs from the directory
  CACHE_FRESH,    // a complete copy that matches the directory
} CacheState;

// One directory entry as the phone sends it and as it is persisted (little-endian).
typedef struct __attribute__((packed)) {
  uint16_t id;
  uint8_t provider;
  uint8_t flags;
  uint32_t length[CATALOG_BLOBS];    // blob 0 is the catalog; blob 1 is optional (0 = none)
  uint32_t checksum[CATALOG_BLOBS];  // FNV-1a 32 of each blob
  char short_title[CATALOG_TITLE_BYTES];
} CatalogDirEntry;

typedef struct {
  uint8_t provider;
  uint32_t length[CATALOG_BLOBS];
} CatalogCacheInfo;

// Reads the saved directory and verifies every slot once. Call before catalog_count().
void catalog_cache_init(void);

uint8_t catalog_dir_count(void);
// ID and flags of directory entry `index`, from RAM.
bool catalog_dir_get(uint8_t index, uint16_t *id, uint8_t *flags);
// Replaces the directory with the CAT_DIRECTORY payload [count, entries...]. Writes only the
// entries that changed. Negative: rejected, nothing changed; 0: no change; positive: changed.
int catalog_dir_apply(const uint8_t *data, size_t length);
// Cache state of entry `index`, judged on blob 0 alone (a changed blob 1 never makes a catalog
// stale); `wanted` gets 1 when blob 0 must be fetched, else 0.
CacheState catalog_dir_state(uint8_t index, uint8_t *wanted);
// Whether entry `index` has a blob 1 (satellite elements) that is not cached or differs from the
// directory, in a slot whose blob 0 is complete.
bool catalog_dir_extra_due(uint8_t index);

// The complete copy of a catalog, whatever its checksum; counts as a use for replacement.
bool catalog_cache_info(uint16_t id, CatalogCacheInfo *info);
// Reads from a verified blob through the static chunk buffer.
bool catalog_cache_read(uint16_t id, uint8_t blob, uint32_t offset, void *destination,
                        size_t length);

// Transfer: begin (refuses what does not fit before writing anything), chunks in order, end
// (read-back checksum, then the complete mark).
CatalogStatus catalog_cache_begin(uint16_t id, uint8_t blob, uint32_t length, uint32_t checksum);
CatalogStatus catalog_cache_chunk(uint16_t sequence, const uint8_t *data, size_t length);
CatalogStatus catalog_cache_end(uint16_t id, uint8_t blob, uint16_t chunks);
void catalog_cache_abort(void);
void catalog_cache_delete(uint16_t id);

// Persist writes made by this module since launch (acceptance tests).
uint32_t catalog_cache_writes(void);
uint32_t catalog_checksum(uint32_t state, const uint8_t *data, size_t length);
#define CATALOG_CHECKSUM_START 0x811C9DC5u
