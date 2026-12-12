#pragma once

#include "../astro/ephemeris.h"
#include "catalog_cache.h"

#include <pebble.h>

typedef enum {
  CATALOG_FIXED = 0,
  CATALOG_SOLAR_SYSTEM = 1,
  // Reserved for satellites (#106): accepted only where astro_satellites_supported() is true.
  CATALOG_SATELLITE = 2,
  // The user's list of references to objects of other catalogs (favorites.h); has no records.
  CATALOG_FAVORITES = 3,
} CatalogProvider;

// Where a catalog's blob is read from.
typedef enum {
  CATALOG_SOURCE_PACK = 0,   // the resource pack: built-in catalogs
  CATALOG_SOURCE_PHONE = 1,  // the persist cache of a phone catalog (catalog_cache.h)
} CatalogSource;

// Per-catalog flags from the pack directory (DESIGN §8.3).
// The elevation and magnitude filters do not apply while cycling this catalog.
#define CATALOG_FLAG_BYPASS_FILTERS 0x01
// Objects can move quickly across the sky (satellites); reserved for refresh and precision.
#define CATALOG_FLAG_FAST_MOVER 0x02
// Hidden from Select cycling until the phone sends a list that shows it (new installs only).
#define CATALOG_FLAG_HIDDEN_BY_DEFAULT 0x04

typedef struct {
  uint32_t offset;
  uint32_t length;
  uint32_t records_offset;
  uint32_t strings_offset;
  uint16_t count;
  uint16_t record_size;
  uint16_t id;
  // Bit n set: the banner and label do not print the type label of object type n.
  uint16_t hidden_types;
  uint8_t flags;
  uint8_t source;
  CatalogProvider provider;
  // Length of the optional second blob of a phone catalog (satellite elements); 0 = none.
  uint32_t extra_length;
  char title[40];
  char short_title[24];
} Catalog;

// FixedRecord.flags bit 0: do not print this object's type label (DESIGN §8.3).
#define CATALOG_RECORD_TYPE_HIDDEN 0x01

typedef struct {
  char id[32];
  char name[64];
  double ra_deg;
  double dec_deg;
  double pm_ra_mas;
  double pm_dec_mas;
  double magnitude;
  bool magnitude_known;
  AstroBodyKind body_kind;
  uint8_t body_index;
  uint8_t type;
  // The record's flag, or the source catalog's hidden_types mask.
  bool type_hidden;
  // The source catalog's provider, ID and the object's index there. For an object read through
  // Favorites these name the source, not Favorites.
  uint8_t provider;
  uint16_t source_id;
  uint16_t source_index;
} CatalogObject;

/* Whether this platform holds catalogs from the phone (DESIGN §8.8). The CATALOG_PHONE platform
 * list in wscript decides; app code asks here, not with the macro, so the compiler drops the
 * code for the other platforms. */
static inline bool catalog_phone_supported(void) {
#if defined(CATALOG_PHONE)
  return true;
#else
  return false;
#endif
}

bool catalog_init(void);
uint8_t catalog_count(void);
// Indexes run over the built-in catalogs (pack order), then the phone's directory entries.
bool catalog_open(uint8_t index, Catalog *catalog);
// Position of the catalog with a permanent ID; false if there is none.
bool catalog_find(uint16_t id, uint8_t *index);
bool catalog_is_phone(uint8_t index);
// Short title of a phone catalog from the directory (valid until the next catalog call);
// "" for a built-in catalog.
const char *catalog_short_title(uint8_t index);
// Whether a phone catalog can be opened from the cache, and which blobs a fetch must bring
// (bit per blob). Built-in catalogs are always fresh.
CacheState catalog_availability(uint8_t index, uint8_t *wanted);
// Reads from the second blob of an open phone catalog.
bool catalog_extra_read(const Catalog *catalog, uint32_t offset, void *buffer, size_t length);
// Permanent ID and flags from the directory entry alone; much cheaper than catalog_open.
bool catalog_entry(uint8_t index, uint16_t *id, uint8_t *flags);
// True if the catalog header says not to print the label of this object type.
bool catalog_type_hidden(const Catalog *catalog, uint8_t type);
bool catalog_object(const Catalog *catalog, uint16_t index, CatalogObject *object);
bool catalog_apparent(const Catalog *catalog, const CatalogObject *object,
                      const AstroEphemeris *ephemeris, double jd_tt,
                      AstroBodyPosition *position);
bool catalog_resource_read(void *context, uint32_t offset, void *buffer, size_t length);
