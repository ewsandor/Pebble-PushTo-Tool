#pragma once

#include "../astro/ephemeris.h"

#include <pebble.h>

typedef enum {
  CATALOG_FIXED = 0,
  CATALOG_SOLAR_SYSTEM = 1,
} CatalogProvider;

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
  CatalogProvider provider;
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
  bool type_hidden;
} CatalogObject;

bool catalog_init(void);
uint8_t catalog_count(void);
bool catalog_open(uint8_t index, Catalog *catalog);
// Pack position of the catalog with a permanent ID; false if the pack has none.
bool catalog_find(uint16_t id, uint8_t *index);
// Permanent ID and flags from the directory entry alone; much cheaper than catalog_open.
bool catalog_entry(uint8_t index, uint16_t *id, uint8_t *flags);
// True if the catalog header says not to print the label of this object type.
bool catalog_type_hidden(const Catalog *catalog, uint8_t type);
bool catalog_object(const Catalog *catalog, uint16_t index, CatalogObject *object);
bool catalog_apparent(const Catalog *catalog, const CatalogObject *object,
                      const AstroEphemeris *ephemeris, double jd_tt,
                      AstroBodyPosition *position);
bool catalog_resource_read(void *context, uint32_t offset, void *buffer, size_t length);
