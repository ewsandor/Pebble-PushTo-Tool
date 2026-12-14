#include "catalog.h"

#include "../astro/accuracy.h"
#include "../util/bytes.h"
#include "favorites.h"

#include <string.h>

#define PACK_VERSION 3
#define CATALOG_HEADER_SIZE 20u
#define PACK_HEADER_SIZE 8u
#define DIRECTORY_ENTRY_SIZE 12u

static ResHandle s_pack;
static size_t s_pack_size;
static uint8_t s_count;

bool catalog_resource_read(void *context, uint32_t offset, void *buffer, size_t length) {
  ResHandle resource = context;
  if (!resource) {
    return false;
  }
  size_t size = resource_size(resource);
  if (offset > size || length > size - offset) {
    return false;
  }
  return resource_load_byte_range(resource, offset, buffer, length) == length;
}

bool catalog_init(void) {
  uint8_t header[8];
  s_pack = resource_get_handle(RESOURCE_ID_CATALOG_PACK);
  if (!s_pack) {
    return false;
  }
  s_pack_size = resource_size(s_pack);
  if (!catalog_resource_read(s_pack, 0, header, sizeof(header)) ||
      memcmp(header, "ASCP", 4) != 0 || header[4] != PACK_VERSION || header[5] == 0 ||
      PACK_HEADER_SIZE + (uint32_t)header[5] * DIRECTORY_ENTRY_SIZE > s_pack_size) {
    return false;
  }
  s_count = header[5];
  if (catalog_phone_supported()) catalog_cache_init();
  return true;
}

uint8_t catalog_count(void) {
  return catalog_phone_supported() ? s_count + catalog_dir_count() : s_count;
}

/* All reads of a catalog's records and strings go through this one function, selected by the
 * catalog's source: the resource pack, or the persist cache's chunk buffer. */
static bool read_blob(const Catalog *catalog, uint32_t offset, void *buffer, size_t length) {
  if (catalog_phone_supported() && catalog->source == CATALOG_SOURCE_PHONE) {
    return catalog_cache_read(catalog->id, 0, offset, buffer, length);
  }
  return catalog_resource_read(s_pack, catalog->offset + offset, buffer, length);
}

static bool read_string(const Catalog *catalog, uint16_t string_offset,
                        char *destination, size_t capacity) {
  if (!capacity || catalog->strings_offset >= catalog->length ||
      string_offset >= catalog->length - catalog->strings_offset) {
    return false;
  }
  size_t copied = 0;
  uint32_t offset = catalog->strings_offset + string_offset;
  while (offset < catalog->length) {
    uint8_t bytes[32];
    size_t available = catalog->length - offset;
    size_t batch = available < sizeof(bytes) ? available : sizeof(bytes);
    if (!read_blob(catalog, offset, bytes, batch)) {
      return false;
    }
    for (size_t i = 0; i < batch; ++i) {
      if (bytes[i] == 0) {
        destination[copied] = '\0';
        return true;
      }
      if (copied + 1 >= capacity) return false;
      destination[copied++] = (char)bytes[i];
    }
    offset += batch;
  }
  return false;
}

static bool read_directory(uint8_t index, uint8_t directory[DIRECTORY_ENTRY_SIZE]) {
  return index < s_count &&
         catalog_resource_read(s_pack, PACK_HEADER_SIZE + index * DIRECTORY_ENTRY_SIZE,
                               directory, DIRECTORY_ENTRY_SIZE);
}

bool catalog_find(uint16_t id, uint8_t *index) {
  for (uint8_t i = 0; id && i < catalog_count(); ++i) {
    uint16_t found;
    if (catalog_entry(i, &found, NULL) && found == id) {
      *index = i;
      return true;
    }
  }
  return false;
}

CacheState catalog_availability(uint8_t index, uint8_t *wanted) {
  if (wanted) *wanted = 0;
  return index < s_count ? CACHE_FRESH : catalog_dir_state(index - s_count, wanted);
}

bool catalog_elements_due(uint8_t index) {
  return catalog_phone_supported() && index >= s_count &&
         catalog_dir_extra_due(index - s_count);
}

bool catalog_entry(uint8_t index, uint16_t *id, uint8_t *flags) {
  uint8_t directory[DIRECTORY_ENTRY_SIZE];
  if (catalog_phone_supported() && index >= s_count) {
    return catalog_dir_get(index - s_count, id, flags);
  }
  if (!read_directory(index, directory)) return false;
  if (id) *id = bytes_u16(directory + 10);
  if (flags) *flags = directory[9];
  return true;
}

static uint16_t record_size(CatalogProvider provider) {
  return provider == CATALOG_FIXED ? 20 : provider == CATALOG_SOLAR_SYSTEM ? 16 :
         provider == CATALOG_FAVORITES ? 0 : 8;
}

// Reads and checks the blob's header and titles; source, offset, length, id, flags and provider
// are set.
static bool decode_header(Catalog *catalog) {
  uint8_t header[CATALOG_HEADER_SIZE];
  if (catalog->length < sizeof(header) || !read_blob(catalog, 0, header, sizeof(header))) {
    return false;
  }
  catalog->count = bytes_u16(header);
  catalog->record_size = bytes_u16(header + 2);
  catalog->records_offset = bytes_u32(header + 4);
  catalog->strings_offset = bytes_u32(header + 8);
  catalog->hidden_types = bytes_u16(header + 16);
  uint16_t default_object = bytes_u16(header + 18);
  catalog->default_index = default_object && default_object <= catalog->count ?
                           (uint16_t)(default_object - 1) : 0;
  if (catalog->provider == CATALOG_FAVORITES) {
    // No records: the count is the list's, and may be 0.
    catalog->count = favorites_count();
    catalog->record_size = 0;
    catalog->records_offset = catalog->strings_offset;
  }
  return (catalog->count || catalog->provider == CATALOG_FAVORITES) &&
         catalog->record_size == record_size(catalog->provider) &&
         catalog->records_offset >= sizeof(header) &&
         catalog->records_offset <= catalog->length &&
         (!catalog->record_size ||
          catalog->count <= (catalog->length - catalog->records_offset) / catalog->record_size) &&
         catalog->strings_offset >= catalog->records_offset +
                                    catalog->count * catalog->record_size &&
         read_string(catalog, bytes_u16(header + 12), catalog->title, sizeof(catalog->title)) &&
         read_string(catalog, bytes_u16(header + 14), catalog->short_title,
                     sizeof(catalog->short_title));
}

static bool open_phone(uint8_t position, Catalog *catalog) {
  CatalogCacheInfo info;
  uint16_t id;
  uint8_t flags;
  if (!catalog_dir_get(position, &id, &flags) || !catalog_cache_info(id, &info) ||
      info.provider > CATALOG_SATELLITE ||
      (info.provider == CATALOG_SATELLITE && !astro_satellites_supported())) {
    return false;
  }
  catalog->source = CATALOG_SOURCE_PHONE;
  catalog->length = info.length[0];
  catalog->extra_length = info.length[1];
  catalog->provider = (CatalogProvider)info.provider;
  catalog->flags = flags;
  catalog->id = id;
  return true;
}

bool catalog_open(uint8_t index, Catalog *catalog) {
  uint8_t directory[DIRECTORY_ENTRY_SIZE];
  if (!catalog) return false;
  memset(catalog, 0, sizeof(*catalog));
  if (catalog_phone_supported() && index >= s_count) {
    return open_phone(index - s_count, catalog) && decode_header(catalog);
  }
  if (!read_directory(index, directory)) return false;
  catalog->offset = bytes_u32(directory);
  catalog->length = bytes_u32(directory + 4);
  if ((directory[8] > CATALOG_SOLAR_SYSTEM && directory[8] != CATALOG_FAVORITES) || catalog->offset > s_pack_size ||
      catalog->length > s_pack_size - catalog->offset) {
    return false;
  }
  catalog->provider = (CatalogProvider)directory[8];
  catalog->flags = directory[9];
  catalog->id = bytes_u16(directory + 10);
  return decode_header(catalog);
}

bool catalog_extra_read(const Catalog *catalog, uint32_t offset, void *buffer, size_t length) {
  CatalogCacheInfo info;
  // The length is read from the cache, not from `catalog`: blob 1 may arrive after the open.
  return catalog && catalog->source == CATALOG_SOURCE_PHONE &&
         catalog_cache_info(catalog->id, &info) && offset <= info.length[1] &&
         length <= info.length[1] - offset &&
         catalog_cache_read(catalog->id, 1, offset, buffer, length);
}

bool catalog_type_hidden(const Catalog *catalog, uint8_t type) {
  return catalog && type < 16 && (catalog->hidden_types & (1u << type));
}

bool catalog_object(const Catalog *catalog, uint16_t index, CatalogObject *object) {
  uint8_t record[20];
  if (catalog && catalog->provider == CATALOG_FAVORITES) {
    return object && favorites_object(index, object);
  }
  if (!catalog || !object || index >= catalog->count ||
      !read_blob(catalog, catalog->records_offset + index * catalog->record_size, record,
                 catalog->record_size)) {
    return false;
  }
  memset(object, 0, sizeof(*object));
  object->provider = (uint8_t)catalog->provider;
  object->source_id = catalog->id;
  object->source_index = index;
  uint16_t id_offset, name_offset;
  if (catalog->provider == CATALOG_FIXED) {
    object->ra_deg = (int32_t)bytes_u32(record) / 3600000.0;
    object->dec_deg = (int32_t)bytes_u32(record + 4) / 3600000.0;
    object->pm_ra_mas = (int16_t)bytes_u16(record + 8);
    object->pm_dec_mas = (int16_t)bytes_u16(record + 10);
    int16_t magnitude = (int16_t)bytes_u16(record + 12);
    object->magnitude_known = magnitude != INT16_MIN;
    object->magnitude = magnitude / 100.0;
    object->type = record[14];
    object->type_hidden = (record[15] & CATALOG_RECORD_TYPE_HIDDEN) != 0;
    id_offset = bytes_u16(record + 16);
    name_offset = bytes_u16(record + 18);
  } else if (catalog_phone_supported() && catalog->provider == CATALOG_SATELLITE) {
    // SatelliteRecord (DESIGN §8.3): name_str 0 = no name yet.
    id_offset = bytes_u16(record);
    name_offset = bytes_u16(record + 2);
    object->element_index = bytes_u16(record + 4);
    object->type = CATALOG_OBJECT_TYPE_SATELLITE;
  } else {
    if (record[0] > ASTRO_MINOR) {
      return false;
    }
    object->body_kind = (AstroBodyKind)record[0];
    object->body_index = record[1];
    id_offset = bytes_u16(record + 2);
    name_offset = bytes_u16(record + 4);
    object->type = record[6];
  }
  object->type_hidden = object->type_hidden || catalog_type_hidden(catalog, object->type);
  if (!read_string(catalog, id_offset, object->id, sizeof(object->id)) ||
      !(!name_offset && object->type == CATALOG_OBJECT_TYPE_SATELLITE ? true :
        read_string(catalog, name_offset, object->name, sizeof(object->name)))) {
    return false;
  }
  if (object->type == CATALOG_OBJECT_TYPE_SATELLITE) {
    // The id string is the NORAD number; catalog_satellite_elements matches it against blob 1.
    for (const char *c = object->id; *c >= '0' && *c <= '9'; ++c) {
      object->norad = object->norad * 10u + (uint32_t)(*c - '0');
    }
  }
  return true;
}

#define ELEMENT_BLOB_MAGIC 0x53u
#define ELEMENT_BLOB_VERSION 1u
#define ELEMENT_HEADER_SIZE 8u
#define ELEMENT_RECORD_SIZE 40u
#define ELEMENT_FLAG_VALID 0x01u
#define ELEMENT_FLAG_DEEP_SPACE 0x02u
#define TURN_RAD (2.0 * ASTRO_PI / 4294967296.0)

bool catalog_satellite_decode(const uint8_t record[40], AstroSatElements *out) {
  if (!astro_satellites_supported() || !(record[10] & ELEMENT_FLAG_VALID)) return false;
  float bstar;
  memcpy(&bstar, record + 36, sizeof(bstar));
  double eccentricity = bytes_u32(record + 28) * 1e-9;
  double revolutions_per_day = bytes_u32(record + 32) * 1e-8;
  if (eccentricity >= 1.0 || revolutions_per_day <= 0.0 || bstar != bstar) return false;
  out->epoch_jd_utc = 2440587.5 + ((double)bytes_u32(record + 4) + bytes_u16(record + 8) / 1000.0) / 86400.0;
  out->inclination = bytes_u32(record + 12) * TURN_RAD;
  out->raan = bytes_u32(record + 16) * TURN_RAD;
  out->arg_perigee = bytes_u32(record + 20) * TURN_RAD;
  out->mean_anomaly = bytes_u32(record + 24) * TURN_RAD;
  out->eccentricity = eccentricity;
  out->mean_motion = revolutions_per_day * 2.0 * ASTRO_PI / 1440.0;
  out->bstar = bstar;
  return true;
}

/* One ElementRecord of blob 1 into `buffer` (40 bytes): checks the blob header (magic, version,
 * record size, count), the index and that the record's NORAD number equals `norad`. The buffer
 * holds the blob header first, so the stack stays at 40 B, no deeper than the 20 B record of
 * catalog_object plus the cache read. */
static bool read_element_record(const Catalog *catalog, uint16_t element_index, uint32_t norad,
                                uint8_t buffer[ELEMENT_RECORD_SIZE]) {
  return catalog_phone_supported() && astro_satellites_supported() && catalog &&
         catalog->provider == CATALOG_SATELLITE &&
         catalog_extra_read(catalog, 0, buffer, ELEMENT_HEADER_SIZE) &&
         buffer[0] == ELEMENT_BLOB_MAGIC && buffer[1] == ELEMENT_BLOB_VERSION &&
         buffer[2] == ELEMENT_RECORD_SIZE && element_index < bytes_u16(buffer + 4) &&
         catalog_extra_read(catalog, ELEMENT_HEADER_SIZE + element_index * ELEMENT_RECORD_SIZE,
                            buffer, ELEMENT_RECORD_SIZE) &&
         // A blob 1 from before a list change may hold another satellite at this index.
         bytes_u32(buffer) == norad;
}

bool catalog_satellite_elements(const Catalog *catalog, uint16_t element_index, uint32_t norad,
                                AstroSatElements *out) {
  uint8_t buffer[ELEMENT_RECORD_SIZE];
  return out && read_element_record(catalog, element_index, norad, buffer) &&
         catalog_satellite_decode(buffer, out);
}

// The DEEP_SPACE record (flags bit 1): the mean motion in rev/day and the eccentricity.
static bool decode_deep_space(const uint8_t record[ELEMENT_RECORD_SIZE], double *rev_per_day,
                              double *eccentricity) {
  if (!(record[10] & ELEMENT_FLAG_DEEP_SPACE)) return false;
  if (rev_per_day) *rev_per_day = bytes_u32(record + 32) * 1e-8;
  if (eccentricity) *eccentricity = bytes_u32(record + 28) * 1e-9;
  return true;
}

bool catalog_satellite_deep_space(const Catalog *catalog, uint16_t element_index, uint32_t norad,
                                  double *mean_motion_rev_day, double *eccentricity) {
  uint8_t buffer[ELEMENT_RECORD_SIZE];
  return read_element_record(catalog, element_index, norad, buffer) &&
         decode_deep_space(buffer, mean_motion_rev_day, eccentricity);
}

#if defined(ASTRO_SATELLITES)
// A geosynchronous orbit: about one revolution per day and nearly circular (DESIGN §8.3).
static bool is_geosynchronous(double rev_per_day, double eccentricity) {
  return rev_per_day >= 0.9 && rev_per_day <= 1.1 && eccentricity < 0.1;
}

/* The propagator state of the current satellite. The state is static (248 B, not on the stack)
 * and rebuilt only when the record it came from changes: another satellite (the NORAD number is
 * the record's first field) or newer elements. `s_record_ok` stays false if the record has no
 * usable elements, so that a refusal is not retried on every refresh. */
static AstroSgp4State s_sgp4;
static AstroSatElements s_elements;
static uint8_t s_record[ELEMENT_RECORD_SIZE];
static double s_age_limit_days;
static bool s_record_known, s_record_ok;

static bool prepare_state(const uint8_t record[ELEMENT_RECORD_SIZE]) {
  if (s_record_known && memcmp(record, s_record, sizeof(s_record)) == 0) return s_record_ok;
  s_record_known = true;
  memcpy(s_record, record, sizeof(s_record));
  s_record_ok = catalog_satellite_decode(record, &s_elements) &&
                astro_sgp4_init(&s_elements, &s_sgp4);
  if (s_record_ok) {
    s_age_limit_days = astro_satellite_age_limit_days(
        astro_satellite_perigee_km(s_elements.mean_motion, s_elements.eccentricity));
  }
  return s_record_ok;
}

/* Not inlined: the 40-byte record stays off the stack during the propagation. */
static __attribute__((noinline)) CatalogSatelliteState satellite_load(
    const Catalog *catalog, const CatalogObject *object, double jd_utc, double *age_days) {
  uint8_t record[ELEMENT_RECORD_SIZE];
  double rev_per_day, eccentricity;
  if (!read_element_record(catalog, object->element_index, object->norad, record)) {
    return CATALOG_SAT_NO_ELEMENTS;
  }
  if (decode_deep_space(record, &rev_per_day, &eccentricity)) {
    return is_geosynchronous(rev_per_day, eccentricity) ? CATALOG_SAT_GEOSYNCHRONOUS :
                                                          CATALOG_SAT_DEEP_SPACE;
  }
  if (!prepare_state(record)) return CATALOG_SAT_NO_ELEMENTS;
  double age = jd_utc - s_elements.epoch_jd_utc;
  if (age_days) *age_days = age;
  return astro_fabs(age) > s_age_limit_days ? CATALOG_SAT_TOO_OLD : CATALOG_SAT_OK;
}

/* One SGP4 propagation from the current elements (Vallado et al., AIAA 2006-6753) to the apparent
 * place of the satellite, in the frame astro_horizontal expects. jd_utc comes from the
 * caller's TT (astro_julian_tt adds a constant, so the inverse is the same constant). */
__attribute__((noinline)) bool catalog_satellite_position(const Catalog *catalog,
                                                           const CatalogObject *object,
                                                           double jd_tt,
                                                           AstroBodyPosition *position) {
  double r_km[3], v_km_s[3], age = 0;
  double jd_utc = jd_tt - (astro_julian_tt(jd_tt) - jd_tt);
  if (satellite_load(catalog, object, jd_utc, &age) != CATALOG_SAT_OK ||
      astro_sgp4_propagate(&s_sgp4, age * 1440.0, r_km, v_km_s) ||
      !astro_satellite_equatorial(jd_utc, r_km, &position->equatorial)) {
    return false;
  }
  position->magnitude = 0;
  position->magnitude_known = false;
  position->outside_minor_epochs = false;
  position->element_age_days = age;
  return true;
}

bool catalog_satellite_propagator(const AstroSgp4State **state, const AstroSatElements **elements,
                                  double *age_limit_days) {
  if (!s_record_known || !s_record_ok) return false;
  *state = &s_sgp4;
  *elements = &s_elements;
  *age_limit_days = s_age_limit_days;
  return true;
}

CatalogSatelliteState catalog_satellite_state(const Catalog *catalog, const CatalogObject *object,
                                              double jd_utc, double *age_days) {
  return catalog && object ? satellite_load(catalog, object, jd_utc, age_days) :
                             CATALOG_SAT_NO_ELEMENTS;
}
#else
bool catalog_satellite_propagator(const AstroSgp4State **state, const AstroSatElements **elements,
                                  double *age_limit_days) {
  (void)state; (void)elements; (void)age_limit_days;
  return false;
}

CatalogSatelliteState catalog_satellite_state(const Catalog *catalog, const CatalogObject *object,
                                              double jd_utc, double *age_days) {
  (void)catalog; (void)object; (void)jd_utc; (void)age_days;
  return CATALOG_SAT_NO_ELEMENTS;
}

bool catalog_satellite_position(const Catalog *catalog, const CatalogObject *object, double jd_tt,
                                AstroBodyPosition *position) {
  (void)catalog; (void)object; (void)jd_tt; (void)position;
  return false;
}
#endif

/* Not inlined: fixed-object corrections would otherwise enlarge the frame that stays on the
 * stack during Solar System resource reads. */
static __attribute__((noinline)) bool fixed_apparent(const CatalogObject *object, double jd_tt,
                                                      AstroBodyPosition *position) {
  if (!astro_fixed_apparent(jd_tt, object->ra_deg, object->dec_deg,
                            object->pm_ra_mas, object->pm_dec_mas,
                            &position->equatorial)) {
    return false;
  }
  position->magnitude = object->magnitude;
  position->magnitude_known = object->magnitude_known;
  position->outside_minor_epochs = false;
  position->element_age_days = 0;
  return true;
}

/* The object's provider decides, not the catalog's: an object read through Favorites keeps its
 * source catalog's. */
bool catalog_apparent(const Catalog *catalog, const CatalogObject *object,
                      const AstroEphemeris *ephemeris, double jd_tt,
                      AstroBodyPosition *position) {
  (void)catalog;
  if (!object || !position) {
    return false;
  }
#if defined(ASTRO_SATELLITES)
  // Satellites are never favorites, so `catalog` is the satellite catalog itself.
  if (catalog_phone_supported() && object->provider == CATALOG_SATELLITE) {
    return catalog && catalog_satellite_position(catalog, object, jd_tt, position);
  }
#endif
  return object->provider == CATALOG_FIXED ? fixed_apparent(object, jd_tt, position) :
         object->provider == CATALOG_SOLAR_SYSTEM &&
         astro_ephemeris_position(ephemeris, object->body_kind, object->body_index,
                                  jd_tt, position);
}
