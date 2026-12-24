#pragma once

#include "../astro/ephemeris.h"
#include "../astro/sgp4.h"
#include "catalog_cache.h"

#include <pebble.h>

typedef enum {
  CATALOG_FIXED = 0,
  CATALOG_SOLAR_SYSTEM = 1,
  // Satellites (#106): accepted only where astro_satellites_supported() is true.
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
  // Object index a catalog opens at when nothing is saved (header default_object - 1); 0 if the
  // header has none or it is out of range.
  uint16_t default_index;
  uint8_t flags;
  uint8_t source;
  CatalogProvider provider;
  // Length of the optional second blob of a phone catalog (satellite elements) when the catalog
  // was opened; 0 = none. Reads through catalog_extra_read see later changes.
  uint32_t extra_length;
  char title[40];
  char short_title[24];
} Catalog;

// FixedRecord.flags bit 0: do not print this object's type label (DESIGN §8.3).
#define CATALOG_RECORD_TYPE_HIDDEN 0x01
// Bit 1, phone catalogs only: the record's first 4 bytes are a reference (favorites.h) to an object
// of a built-in catalog, which is read instead.
#define CATALOG_RECORD_REFERENCE 0x02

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
  // Satellites: index of the object's ElementRecord in blob 1 (catalog_satellite_elements).
  uint16_t element_index;
  // Satellites: NORAD number parsed from the id string; must match the ElementRecord.
  uint32_t norad;
  uint8_t type;
  // The record's flag, or the source catalog's hidden_types mask.
  bool type_hidden;
  // The source catalog's provider, ID and the object's index there. For an object read through
  // Favorites or a reference in a list these name the source.
  uint8_t provider;
  uint16_t source_id;
  uint16_t source_index;
} CatalogObject;

// Object type of every record of a satellite catalog (DESIGN §8.3). Outside the 16-bit
// hidden_types mask, so never hidden.
#define CATALOG_OBJECT_TYPE_SATELLITE 16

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

/* Whether the catalog is a custom list: a fixed one from the phone, not one of the app's own
 * (NGC/IC). Only lists can hold references. */
static inline bool catalog_is_list(const Catalog *catalog) {
  return catalog_phone_supported() && catalog->source == CATALOG_SOURCE_PHONE &&
         catalog->provider == CATALOG_FIXED && catalog->id < CATALOG_PHONE_ID_RESERVED;
}

bool catalog_init(void);
uint8_t catalog_count(void);
// Indexes run over the built-in catalogs (pack order), then the phone's directory entries.
bool catalog_open(uint8_t index, Catalog *catalog);
// Position of the catalog with a permanent ID; false if there is none.
bool catalog_find(uint16_t id, uint8_t *index);
// Whether a phone catalog can be opened from the cache, judged on blob 0 alone, and whether a
// fetch must bring it (`wanted` 1, else 0). Built-in catalogs are always fresh.
CacheState catalog_availability(uint8_t index, uint8_t *wanted);
// Whether the phone catalog at `index` has a second blob (satellite elements) that the cache
// lacks or that differs from the directory.
bool catalog_elements_due(uint8_t index);
// Reads from the second blob of an open phone catalog, as it is cached now.
bool catalog_extra_read(const Catalog *catalog, uint32_t offset, void *buffer, size_t length);
// Permanent ID and flags from the directory entry alone; much cheaper than catalog_open.
bool catalog_entry(uint8_t index, uint16_t *id, uint8_t *flags);
// True if the catalog header says not to print the label of this object type.
bool catalog_type_hidden(const Catalog *catalog, uint8_t type);
bool catalog_object(const Catalog *catalog, uint16_t index, CatalogObject *object);
/* Elements of one satellite from blob 1: checks the blob header (magic, version, record size,
 * count), the index, that the record's NORAD number equals `norad` and the VALID flag, and converts the fixed-point record (DESIGN §8.3).
 * False where satellites are not supported, for a catalog that is not a satellite catalog, and
 * for any record that is absent or invalid. */
bool catalog_satellite_elements(const Catalog *catalog, uint16_t element_index, uint32_t norad,
                                AstroSatElements *out);
// What a satellite shows (DESIGN §9.7).
typedef enum {
  CATALOG_SAT_OK,              // usable elements within the age limit
  CATALOG_SAT_NO_ELEMENTS,     // blob 1 or this record is absent, invalid (VALID clear, as a 0.7.x
                               // flag-only deep-space record) or refused by SGP4
  CATALOG_SAT_TOO_OLD,         // |age| exceeds astro_satellite_age_limit_days
} CatalogSatelliteState;
/* The state of `object` (a satellite of `catalog`) at the UTC Julian date. Prepares the
 * propagator on the way (catalog_apparent uses it), so it is cheap to call on every refresh.
 * `age_days` (may be NULL) gets jd_utc minus the element epoch for the states that have
 * elements (OK, TOO_OLD). CATALOG_SAT_NO_ELEMENTS where satellites are not supported. */
CatalogSatelliteState catalog_satellite_state(const Catalog *catalog, const CatalogObject *object,
                                              double jd_utc, double *age_days);
/* The propagator of the satellite that catalog_satellite_state last prepared, for the pass search
 * (DESIGN section 7.12): the static state (not a copy), its elements and its age limit in days.
 * Call it right after catalog_satellite_state returned CATALOG_SAT_OK for the object: any later
 * call for another satellite replaces the state, and a search must then restart. False where there
 * is no usable state, and where satellites are not supported. */
bool catalog_satellite_propagator(const AstroSgp4State **state, const AstroSatElements **elements,
                                  double *age_limit_days);
/* Whether the propagator that catalog_satellite_state last prepared is a deep-space one (period of
 * 225 minutes or more, SDP4): the error model's deep envelope applies (DESIGN section 7.9). False
 * without a usable state and where satellites are not supported. */
bool catalog_satellite_is_deep(void);
/* The conversion alone: one 40-byte ElementRecord to elements. False if VALID is not set or a
 * value is out of range. */
bool catalog_satellite_decode(const uint8_t record[40], AstroSatElements *out);
/* The satellite branch of catalog_apparent on its own, so that a caller that knows the object is a
 * satellite does not link a path to the ephemeris reads (DESIGN §12.2, stack). False where
 * satellites are not supported. */
bool catalog_satellite_position(const Catalog *catalog, const CatalogObject *object, double jd_tt,
                                AstroBodyPosition *position);
/* Apparent geocentric position of the object at jd_tt. A satellite is propagated with SGP4 from
 * its cached elements (one static propagator state, rebuilt only when the record changes) and
 * has element_age_days set; no position (false) without usable elements, past the age limit,
 * and where satellites are not supported. */
bool catalog_apparent(const Catalog *catalog, const CatalogObject *object,
                      const AstroEphemeris *ephemeris, double jd_tt,
                      AstroBodyPosition *position);
bool catalog_resource_read(void *context, uint32_t offset, void *buffer, size_t length);
