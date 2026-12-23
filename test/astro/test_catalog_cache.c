/* Phone catalogs in the persist cache (DESIGN §8.8): the directory, the transfer, the reader and
 * the decoder in catalog.c working on top of it, against a RAM persist store. */
#include "../../src/c/catalog/catalog.h"
#include "../../src/c/catalog/favorites.h"
#include "../../src/c/services/selection.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KEYS 400
#define MESSIER 0x26c5
#define FIRST 0x8001
#define OBJECTS 10

static struct { uint32_t key; size_t size; uint8_t data[256]; bool used; } s_store[KEYS];
static int s_fail_after = -1;  // persist writes that still succeed; -1 = no limit
static int s_failures;
static uint32_t s_unused;

bool persist_exists(uint32_t key) {
  for (int i = 0; i < KEYS; ++i) if (s_store[i].used && s_store[i].key == key) return true;
  return false;
}

static int find_key(uint32_t key) {
  for (int i = 0; i < KEYS; ++i) if (s_store[i].used && s_store[i].key == key) return i;
  return -1;
}

int persist_read_data(uint32_t key, void *buffer, const size_t size) {
  int i = find_key(key);
  if (i < 0) return -1;
  size_t count = s_store[i].size < size ? s_store[i].size : size;
  memcpy(buffer, s_store[i].data, count);
  return (int)count;
}

int32_t persist_read_int(uint32_t key) {
  int32_t value = 0;
  persist_read_data(key, &value, sizeof(value));
  return value;
}

int persist_write_data(uint32_t key, const void *data, const size_t size) {
  if (size > 256 || s_fail_after == 0) return -1;
  if (s_fail_after > 0) --s_fail_after;
  int i = find_key(key);
  for (int j = 0; i < 0 && j < KEYS; ++j) if (!s_store[j].used) i = j;
  if (i < 0) return -1;
  s_store[i].used = true;
  s_store[i].key = key;
  s_store[i].size = size;
  memcpy(s_store[i].data, data, size);
  return (int)size;
}

status_t persist_write_int(uint32_t key, int32_t value) {
  return persist_write_data(key, &value, sizeof(value)) == (int)sizeof(value) ? 4 : -1;
}

status_t persist_delete(uint32_t key) {
  int i = find_key(key);
  if (i >= 0) s_store[i].used = false;
  return 0;
}

static uint8_t s_pack[256];
static size_t s_pack_size;

ResHandle resource_get_handle(uint32_t id) {
  (void)id;
  return s_pack;
}

size_t resource_size(ResHandle handle) {
  (void)handle;
  return s_pack_size;
}

size_t resource_load_byte_range(ResHandle handle, uint32_t start, uint8_t *buffer, size_t count) {
  (void)handle;
  memcpy(buffer, s_pack + start, count);
  return count;
}

static void check(bool condition, const char *message) {
  if (!condition) {
    printf("FAIL: %s\n", message);
    ++s_failures;
  }
}

static void put16(uint8_t *p, uint16_t v) { p[0] = v & 0xFF; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFF); put16(p + 2, v >> 16); }

typedef struct { uint8_t bytes[1024]; uint32_t length; uint32_t checksum; } Blob;

/* A catalog blob in the §8.3 layout: `count` records of `record_size` bytes, then strings. Object
 * names are long, so records and strings cross the 128 B chunk boundaries. */
static void make_blob(Blob *blob, uint8_t provider, uint16_t count) {
  static const uint16_t sizes[] = {20, 16, 8};
  uint16_t record_size = sizes[provider];
  uint8_t *b = blob->bytes;
  uint8_t strings[700] = {0};
  uint16_t at = 1, title = at, short_title;
  memset(b, 0, sizeof(blob->bytes));
  at += sprintf((char *)strings + at, "Phone test list") + 1;
  short_title = at;
  at += sprintf((char *)strings + at, "Phone") + 1;
  uint32_t records = 20, strings_at = records + (uint32_t)count * record_size;
  for (uint16_t i = 0; i < count; ++i) {
    uint8_t *r = b + records + i * record_size;
    uint16_t id = at;
    at += sprintf((char *)strings + at, "P%u", i) + 1;
    uint16_t name = at;
    at += sprintf((char *)strings + at, "Phone object number %u with a long name", i) + 1;
    if (provider == 0) {
      put32(r, (uint32_t)(i * 3600000)); put32(r + 4, (uint32_t)(int32_t)(-i * 360000));
      put16(r + 12, (uint16_t)(500 + i)); r[14] = 7; r[15] = i & 1;  /* TYPE_HIDDEN */
      put16(r + 16, id); put16(r + 18, name);
    } else if (provider == 1) {
      r[0] = 2; r[1] = (uint8_t)i; put16(r + 2, id); put16(r + 4, name); r[6] = 10;  /* planet */
    } else {
      put16(r, id); put16(r + 2, i == 1 ? 0 : name); put16(r + 4, i);  /* SatelliteRecord */
    }
  }
  put16(b, count); put16(b + 2, record_size); put32(b + 4, records); put32(b + 8, strings_at);
  put16(b + 12, title); put16(b + 14, short_title);
  put16(b + 16, 0x0480);  /* hide_types: other (7), planet (10) */
  memcpy(b + strings_at, strings, at);
  blob->length = strings_at + at;
  blob->checksum = catalog_checksum(CATALOG_CHECKSUM_START, b, blob->length);
}

/* A blob 1 (DESIGN §8.3): the header and `count` ElementRecords; record 1 has VALID clear. `seed`
 * shifts the epochs so that two blobs differ. */
static void make_elements(Blob *blob, uint16_t count, uint32_t seed) {
  uint8_t *b = blob->bytes;
  memset(b, 0, sizeof(blob->bytes));
  b[0] = 0x53; b[1] = 1; b[2] = 40; put16(b + 4, count);
  for (uint16_t i = 0; i < count; ++i) {
    uint8_t *r = b + 8 + i * 40;
    float bstar = 1.0e-4f;
    put32(r, 25544 + i); put32(r + 4, 1780000000u + seed + i); put16(r + 8, 500);
    r[10] = i == 1 ? 0 : 1;
    put32(r + 12, 0x0E38E38E); put32(r + 16, 0x30000000); put32(r + 20, 0x50000000);
    put32(r + 24, 0x90000000u); put32(r + 28, 700000); put32(r + 32, 1549835282u);
    memcpy(r + 36, &bstar, sizeof(bstar));
  }
  blob->length = 8 + count * 40u;
  blob->checksum = catalog_checksum(CATALOG_CHECKSUM_START, b, blob->length);
}

static void install_pack(void) {
  Blob blob;
  make_blob(&blob, 0, 3);
  memcpy(s_pack, "ASCP", 4);
  s_pack[4] = 3; s_pack[5] = 1;
  put32(s_pack + 8, 20); put32(s_pack + 12, blob.length);
  s_pack[16] = 0; s_pack[17] = 0; put16(s_pack + 18, MESSIER);
  memcpy(s_pack + 20, blob.bytes, blob.length);
  s_pack_size = 20 + blob.length;
}

typedef struct { uint16_t id; uint8_t provider; const Blob *blob; const Blob *extra;
                 const char *title; } Spec;

static uint8_t s_message[1 + CATALOG_DIR_MAX * sizeof(CatalogDirEntry)];

static size_t make_directory(const Spec *specs, uint8_t count) {
  s_message[0] = count;
  for (uint8_t i = 0; i < count; ++i) {
    CatalogDirEntry e;
    memset(&e, 0, sizeof(e));
    e.id = specs[i].id;
    e.provider = specs[i].provider;
    e.length[0] = specs[i].blob->length;
    e.checksum[0] = specs[i].blob->checksum;
    if (specs[i].extra) {
      e.length[1] = specs[i].extra->length;
      e.checksum[1] = specs[i].extra->checksum;
    }
    snprintf(e.short_title, sizeof(e.short_title), "%s", specs[i].title);
    memcpy(s_message + 1 + i * sizeof(e), &e, sizeof(e));
  }
  return 1 + count * sizeof(CatalogDirEntry);
}

static void restart(void) {
  check(catalog_init(), "catalog_init");
}

/* Delivers a blob the way the phone does, 128 B at a time. */
static CatalogStatus transfer(uint16_t id, uint8_t blob_index, const Blob *blob, int stop_after) {
  CatalogStatus status = catalog_cache_begin(id, blob_index, blob->length, blob->checksum);
  uint16_t chunks = (blob->length + 127) / 128;
  for (uint16_t i = 0; status == CATALOG_OK && i < chunks; ++i) {
    if (stop_after >= 0 && i == stop_after) return CATALOG_OK;  // the transfer is cut off here
    uint32_t size = blob->length - i * 128u < 128 ? blob->length - i * 128u : 128;
    status = catalog_cache_chunk(i, blob->bytes + i * 128, size);
  }
  return status == CATALOG_OK ? catalog_cache_end(id, blob_index, chunks) : status;
}

static uint8_t index_of(uint16_t id) {
  uint8_t index = 255;
  catalog_find(id, &index);
  return index;
}

static bool decodes(uint16_t id, uint16_t count) {
  Catalog catalog;
  CatalogObject object;
  char expected[40];
  if (!catalog_open(index_of(id), &catalog) || catalog.count != count ||
      strcmp(catalog.short_title, "Phone") != 0 || strcmp(catalog.title, "Phone test list")) {
    return false;
  }
  for (uint16_t i = 0; i < count; ++i) {
    snprintf(expected, sizeof(expected), "Phone object number %u with a long name", i);
    if (!catalog_object(&catalog, i, &object) || strcmp(object.name, expected) ||
        object.type != 7 || object.magnitude_known != true ||
        !object.type_hidden) return false;  // type 7 is in the mask
  }
  return catalog_type_hidden(&catalog, 7) && catalog_type_hidden(&catalog, 10) &&
         !catalog_type_hidden(&catalog, 0);
}

static bool decodes_satellites(const Catalog *catalog) {
  CatalogObject object;
  char expected[8];
  for (uint16_t i = 0; i < 3; ++i) {
    snprintf(expected, sizeof(expected), "P%u", i);
    if (!catalog_object(catalog, i, &object) || strcmp(object.id, expected) ||
        object.element_index != i) return false;
  }
  return true;
}

static CacheState state_of(uint16_t id, uint8_t *wanted) {
  return catalog_availability(index_of(id), wanted);
}

#if !defined(CATALOG_PHONE)
// A platform without phone catalogs: the catalog list is the pack's, as before #101, and the
// directory is refused.
int main(void) {
  install_pack();
  restart();
  uint8_t index;
  Blob list;
  make_blob(&list, 0, OBJECTS);
  Spec a = {FIRST, 0, &list, NULL, "Phone"};
  size_t length = make_directory(&a, 1);
  check(!catalog_phone_supported(), "phone catalogs are off");
  check(catalog_count() == 1 && index_of(MESSIER) == 0, "the pack's catalogs only");
  check(catalog_dir_apply(s_message, length) < 0 && catalog_count() == 1,
        "a directory changes nothing");
  check(!catalog_find(FIRST, &index) && catalog_cache_writes() == 0, "no phone catalog, no writes");
  puts("Catalog cache tests passed (phone catalogs off)");
  return 0;
}
#else
extern uint32_t g_stub_reference;

// Reference records (flag bit 1) go to the Favorites reader in a list, and only there.
static void test_reference_records(void) {
  Blob mixed;
  Catalog catalog;
  CatalogObject object;
  make_blob(&mixed, 0, 3);
  for (int i = 1; i < 3; ++i) {
    uint8_t *r = mixed.bytes + 20 + i * 20;
    memset(r, 0, 20);
    put32(r, favorites_make_ref(0x26C5, (uint16_t)(i - 1)));
    r[15] = CATALOG_RECORD_REFERENCE;
  }
  mixed.checksum = catalog_checksum(CATALOG_CHECKSUM_START, mixed.bytes, mixed.length);
  Spec spec = {FIRST + 21, 0, &mixed, NULL, "Mixed"};
  size_t length = make_directory(&spec, 1);
  catalog_dir_apply(s_message, length);
  check(transfer(FIRST + 21, 0, &mixed, -1) == CATALOG_OK &&
        catalog_open(index_of(FIRST + 21), &catalog) && catalog_is_list(&catalog), "a mixed list");
  g_stub_reference = 0;
  check(catalog_object(&catalog, 0, &object) && object.source_id == FIRST + 21 && !g_stub_reference,
        "a normal record of a mixed list");
  check(catalog_object(&catalog, 1, &object) && object.source_id == 0x26C5 &&
        g_stub_reference == 0x26C5, "a reference record names its source");
  check(!catalog_object(&catalog, 2, &object) && g_stub_reference == (0x26C5 | 0x8000),
        "a reference that cannot be read fails");
  // Nor do the app's own phone catalogs (NGC/IC), which are not custom lists.
  catalog.id = 0xFFF1;
  check(!catalog_is_list(&catalog), "NGC/IC is not a custom list");
  // The pack never holds references: the flag means nothing there.
  s_pack[20 + 20 + 15] |= CATALOG_RECORD_REFERENCE;
  g_stub_reference = 0;
  check(catalog_open(0, &catalog) && !catalog_is_list(&catalog) &&
        catalog_object(&catalog, 0, &object) && !g_stub_reference, "ignored in a built-in catalog");
}

int main(void) {
  Blob list, other, elements, elements2, big, bad, solar, sat;
  uint8_t wanted;
  make_blob(&list, 0, OBJECTS);
  make_blob(&other, 0, 4);
  make_blob(&solar, 1, 5);
  make_blob(&sat, 2, 3);
  memset(&elements, 0, sizeof(elements));
  for (int i = 0; i < 300; ++i) elements.bytes[i % 1024] = (uint8_t)(i * 7);
  elements.length = 300;
  elements.checksum = catalog_checksum(CATALOG_CHECKSUM_START, elements.bytes, 300);
  elements2 = elements;
  elements2.bytes[299] ^= 0x55;
  elements2.checksum = catalog_checksum(CATALOG_CHECKSUM_START, elements2.bytes, 300);
  memset(&big, 0, sizeof(big));
  big.length = CATALOG_CACHE_CHUNKS * CATALOG_CHUNK_BYTES + 1;
  big.checksum = 1;
  bad = list;
  put16(bad.bytes, 5000);  // more records than the blob holds
  bad.checksum = catalog_checksum(CATALOG_CHECKSUM_START, bad.bytes, bad.length);

  install_pack();
  restart();
  check(catalog_count() == 1 && index_of(MESSIER) == 0,
        "built-in catalogs come first");
  // The records of 'list' cross a chunk boundary, and so do its strings.
  bool straddles = false;
  for (uint32_t at = 20 + 20 * OBJECTS, start = at; at < list.length; ++at) {
    if (list.bytes[at] == 0) {
      straddles = straddles || start / 128 != at / 128;
      start = at + 1;
    }
  }
  check(list.length > 256 && 20 + 20 * 5 < 128 && 20 + 20 * 6 > 128 && straddles,
        "a record and a string span two chunks");

  // The directory: invalid messages change nothing.
  Spec a = {FIRST, 0, &list, NULL, "Phone"};
  Spec b = {FIRST + 1, 0, &other, NULL, "Other"};
  size_t length = make_directory(&a, 1);
  check(catalog_dir_apply(s_message, length) > 0 && catalog_count() == 2 &&
        index_of(FIRST) == 1, "a directory adds a phone catalog");
  uint32_t writes = catalog_cache_writes();
  check(catalog_dir_apply(s_message, length) == 0 && catalog_cache_writes() == writes,
        "an unchanged directory writes nothing");
  Spec collide = {MESSIER, 0, &list, NULL, "Clash"};
  length = make_directory(&collide, 1);
  check(catalog_dir_apply(s_message, length) < 0 && catalog_count() == 2 && index_of(MESSIER) == 0,
        "an ID that collides with a built-in catalog is refused");
  Spec low = {0x7fff, 0, &list, NULL, "Low"};
  length = make_directory(&low, 1);
  check(catalog_dir_apply(s_message, length) < 0, "an ID below 0x8000 is refused");
  Spec twice[2] = {a, a};
  length = make_directory(twice, 2);
  check(catalog_dir_apply(s_message, length) < 0, "a duplicate ID is refused");
  length = make_directory(&a, 1);
  check(catalog_dir_apply(s_message, length - 1) < 0 && catalog_dir_apply(s_message, 0) < 0,
        "a short directory is refused");
  memset(s_message + 1 + offsetof(CatalogDirEntry, short_title), 'x', CATALOG_TITLE_BYTES);
  check(catalog_dir_apply(s_message, length) > 0 && catalog_count() == 2 &&
        index_of(FIRST) == 1, "an unterminated title is accepted");
  length = make_directory(&a, 1);
  catalog_dir_apply(s_message, length);
  s_message[1 + offsetof(CatalogDirEntry, provider)] = 3;
  check(catalog_dir_apply(s_message, length) < 0, "an unknown provider is refused");
  s_message[1 + offsetof(CatalogDirEntry, provider)] = 2;
  check((catalog_dir_apply(s_message, length) < 0) == !astro_satellites_supported(),
        "satellites are accepted only where supported");
  check(catalog_count() == 2 && index_of(FIRST) == 1, "refused directories left the saved one");

  // Opening before the catalog is cached: missing, then fetched.
  length = make_directory(&a, 1);
  check(catalog_dir_apply(s_message, length) >= 0, "directory back to normal");
  check(state_of(FIRST, &wanted) == CACHE_MISSING && wanted == 1, "an uncached catalog is missing");
  Catalog catalog;
  check(!catalog_open(1, &catalog), "a missing catalog does not open");
  writes = catalog_cache_writes();
  check(transfer(FIRST, 0, &list, -1) == CATALOG_OK, "the transfer completes");
  check(catalog_cache_writes() - writes == 1 + (list.length + 127) / 128 + 1,
        "writes: header, one per chunk, complete mark");
  check(state_of(FIRST, &wanted) == CACHE_FRESH && wanted == 0, "then it is fresh");
  check(decodes(FIRST, OBJECTS), "every record and string reads back across chunks");
  writes = catalog_cache_writes();
  for (int i = 0; i < 5; ++i) check(decodes(FIRST, OBJECTS), "reopen");
  check(catalog_cache_writes() == writes, "opening and reading write nothing");
  check(catalog_find(FIRST, &(uint8_t){0}) && !catalog_find(0x8fff, &(uint8_t){0}),
        "find by ID");
  CatalogObject object;
  check(!catalog_object(&catalog, OBJECTS, &object), "an index past the end fails");

  // It survives a restart (every slot is verified once at init).
  restart();
  check(state_of(FIRST, &wanted) == CACHE_FRESH && decodes(FIRST, OBJECTS), "survives a restart");

  // A changed directory makes the copy stale; the old copy still opens.
  Spec newer = {FIRST, 0, &other, NULL, "Phone"};
  length = make_directory(&newer, 1);
  check(catalog_dir_apply(s_message, length) > 0, "the phone has a new version");
  check(state_of(FIRST, &wanted) == CACHE_STALE && wanted == 1 && catalog_open(1, &catalog),
        "stale, but still usable");
  length = make_directory(&a, 1);
  catalog_dir_apply(s_message, length);

  // Too large: refused before anything is written or deleted.
  Spec huge = {FIRST + 3, 0, &big, NULL, "Huge"};
  Spec both[2] = {a, huge};
  length = make_directory(both, 2);
  check(catalog_dir_apply(s_message, length) > 0, "a directory may list a catalog that is too big");
  writes = catalog_cache_writes();
  int stored = 0;
  for (int i = 0; i < KEYS; ++i) stored += s_store[i].used;
  check(catalog_cache_begin(FIRST + 3, 0, big.length, big.checksum) == CATALOG_ERR_TOO_LARGE &&
        catalog_cache_writes() == writes, "a catalog that does not fit is refused");
  int after = 0;
  for (int i = 0; i < KEYS; ++i) after += s_store[i].used;
  check(after == stored && decodes(FIRST, OBJECTS), "and nothing was deleted");
  check(catalog_cache_chunk(0, big.bytes, 128) == CATALOG_ERR_NOT_REQUESTED,
        "chunks of a refused catalog are not accepted");

  // Wrong data is refused: a begin that disagrees with the directory, a bad sequence, a size.
  length = make_directory(&a, 1);
  catalog_dir_apply(s_message, length);
  check(catalog_cache_begin(FIRST, 0, list.length, list.checksum ^ 1) == CATALOG_ERR_BAD_DATA &&
        catalog_cache_begin(FIRST + 7, 0, list.length, list.checksum) == CATALOG_ERR_BAD_DATA &&
        catalog_cache_begin(FIRST, 2, list.length, list.checksum) == CATALOG_ERR_BAD_DATA,
        "a begin must match the directory");
  length = make_directory(&b, 1);
  catalog_dir_apply(s_message, length);
  check(catalog_cache_begin(FIRST + 1, 0, other.length, other.checksum) == CATALOG_OK &&
        catalog_cache_begin(FIRST + 1, 0, other.length, other.checksum) == CATALOG_OK,
        "a repeated begin is answered again");
  check(catalog_cache_chunk(1, other.bytes + 128, 128) == CATALOG_ERR_SEQUENCE &&
        catalog_cache_chunk(0, other.bytes, 100) == CATALOG_ERR_BAD_DATA &&
        catalog_cache_chunk(0, other.bytes, 128) == CATALOG_OK &&
        catalog_cache_chunk(0, other.bytes, 128) == CATALOG_OK,
        "chunks arrive in order, at full size; a repeat is accepted");
  check(catalog_cache_end(FIRST + 1, 0, 1) == CATALOG_ERR_SEQUENCE,
        "an end before all chunks is refused");
  catalog_cache_abort();
  check(state_of(FIRST + 1, &wanted) == CACHE_MISSING, "an aborted transfer is never used");

  // A copy that arrives damaged fails the read-back and stays unused.
  Blob corrupt = other;
  corrupt.checksum ^= 0x100;
  Spec bad_sum = {FIRST + 1, 0, &corrupt, NULL, "Other"};
  length = make_directory(&bad_sum, 1);
  catalog_dir_apply(s_message, length);
  check(transfer(FIRST + 1, 0, &corrupt, -1) == CATALOG_ERR_CHECKSUM &&
        state_of(FIRST + 1, &wanted) == CACHE_MISSING, "a wrong checksum is not marked complete");

  // A write cut off part-way, in every position: nothing partial is ever used.
  length = make_directory(&b, 1);
  catalog_dir_apply(s_message, length);
  for (int cut = 0; cut < 5; ++cut) {  // header, three chunks, complete mark
    s_fail_after = cut;  // power loss as a failed write: header, chunks, complete mark
    CatalogStatus status = transfer(FIRST + 1, 0, &other, -1);
    s_fail_after = -1;
    check(status == CATALOG_ERR_WRITE, "a failed write is reported");
    restart();
    check(state_of(FIRST + 1, &wanted) == CACHE_MISSING && !catalog_open(index_of(FIRST + 1), &catalog),
          "a cut-off copy is not used after a restart");
  }
  // Cut off between the chunks and the complete mark, without any failure being reported.
  check(transfer(FIRST + 1, 0, &other, 2) == CATALOG_OK, "stop before the end");
  restart();
  check(state_of(FIRST + 1, &wanted) == CACHE_MISSING, "chunks without a complete mark are unused");
  check(transfer(FIRST + 1, 0, &other, -1) == CATALOG_OK && decodes(FIRST + 1, 4),
        "a later transfer completes it");

  // Damage in storage is found at the next launch and the slot is not used.
  check(state_of(FIRST + 1, &wanted) == CACHE_FRESH, "filled");
  for (int i = 0; i < KEYS; ++i) {
    if (s_store[i].used && s_store[i].size == CATALOG_CHUNK_BYTES) s_store[i].data[5] ^= 1;
  }
  restart();
  check(state_of(FIRST + 1, &wanted) == CACHE_MISSING && !catalog_open(index_of(FIRST + 1), &catalog),
        "a flipped bit in a chunk drops the slot at launch");
  // A missing chunk (truncated storage) too.
  check(transfer(FIRST + 1, 0, &other, -1) == CATALOG_OK && state_of(FIRST + 1, &wanted) == CACHE_FRESH,
        "refilled");
  for (uint32_t slot = 0; slot < CATALOG_CACHE_SLOTS; ++slot) persist_delete(0x20100 + slot * 0x400 + 2);
  restart();
  check(state_of(FIRST + 1, &wanted) == CACHE_MISSING && !catalog_open(index_of(FIRST + 1), &catalog),
        "a missing chunk drops the slot at launch");

  // A blob that is complete and checksummed but malformed does not open.
  Spec bads = {FIRST + 1, 0, &bad, NULL, "Phone"};
  length = make_directory(&bads, 1);
  catalog_dir_apply(s_message, length);
  check(transfer(FIRST + 1, 0, &bad, -1) == CATALOG_OK && !catalog_open(index_of(FIRST + 1), &catalog),
        "a header that claims too many records is rejected");

  // Slots: the least recently used goes first (one slot: the previous catalog).
  Spec three[3] = {{FIRST, 0, &list, NULL, "Phone"}, {FIRST + 1, 0, &other, NULL, "Other"},
                   {FIRST + 2, 0, &solar, NULL, "Solar"}};
  length = make_directory(three, 3);
  check(catalog_dir_apply(s_message, length) >= 0, "three catalogs");
  for (int i = 0; i < KEYS; ++i) {
    if (s_store[i].key >= 0x20100) s_store[i].used = false;  // empty the cache, keep the directory
  }
  restart();
  check(transfer(FIRST, 0, &list, -1) == CATALOG_OK, "first");
  check(transfer(FIRST + 1, 0, &other, -1) == CATALOG_OK, "second");
#if CATALOG_CACHE_SLOTS == 1
  check(state_of(FIRST, &wanted) == CACHE_MISSING && state_of(FIRST + 1, &wanted) == CACHE_FRESH,
        "one slot: the new catalog replaces the old one");
#else
  check(transfer(FIRST + 2, 0, &solar, -1) == CATALOG_OK, "third");
  check(state_of(FIRST, &wanted) == CACHE_FRESH && state_of(FIRST + 1, &wanted) == CACHE_FRESH &&
        state_of(FIRST + 2, &wanted) == CACHE_FRESH, "several slots keep several catalogs");
  CatalogCacheInfo info;
  check(catalog_cache_info(FIRST, &info) && info.provider == 0, "open the first catalog");
  Spec four[4] = {three[0], three[1], three[2], {FIRST + 3, 0, &list, NULL, "Four"}};
  Spec five[5] = {three[0], three[1], three[2], four[3], {FIRST + 4, 0, &other, NULL, "Five"}};
  Spec all[7] = {five[0], five[1], five[2], five[3], five[4], {FIRST + 20, 0, &list, NULL, "Filler"},
                 {FIRST + 22, 0, &list, NULL, "Filler 2"}};
  length = make_directory(all, 7);
  catalog_dir_apply(s_message, length);
  check(transfer(FIRST + 3, 0, &list, -1) == CATALOG_OK, "fourth");
  check(transfer(FIRST + 20, 0, &list, -1) == CATALOG_OK &&
        transfer(FIRST + 22, 0, &list, -1) == CATALOG_OK &&
        state_of(FIRST + 1, &wanted) == CACHE_FRESH, "six slots hold six catalogs");
  check(catalog_cache_info(FIRST + 2, &info), "use the third catalog");
  check(transfer(FIRST + 4, 0, &other, -1) == CATALOG_OK, "fifth");
  check(state_of(FIRST + 1, &wanted) == CACHE_MISSING && state_of(FIRST, &wanted) == CACHE_FRESH &&
        state_of(FIRST + 2, &wanted) == CACHE_FRESH && state_of(FIRST + 4, &wanted) == CACHE_FRESH,
        "the least recently used slot is replaced");
  Spec six = {FIRST + 5, 0, &solar, NULL, "Six"};
  Spec set[5] = {five[1], five[2], five[3], five[4], six};
  length = make_directory(set, 5);
  catalog_dir_apply(s_message, length);  // FIRST is dropped from the directory
  check(transfer(FIRST + 5, 0, &solar, -1) == CATALOG_OK && state_of(FIRST + 5, &wanted) == CACHE_FRESH,
        "sixth");
  // Restarts keep the order the slots were filled in.
  restart();
  check(state_of(FIRST + 5, &wanted) == CACHE_FRESH, "slots survive a restart");
  // Deleting frees a slot and its keys.
  catalog_cache_delete(FIRST + 5);
  check(state_of(FIRST + 5, &wanted) == CACHE_MISSING, "a deleted catalog is gone");
#endif

  // The second blob: cached and checked on its own.
  Spec with_extra = {FIRST + 6, 1, &solar, &elements, "Extra"};
  length = make_directory(&with_extra, 1);
  catalog_dir_apply(s_message, length);
  check(state_of(FIRST + 6, &wanted) == CACHE_MISSING && wanted == 1, "only blob 0 is wanted to open");
  check(!catalog_elements_due(index_of(FIRST + 6)), "blob 1 is not due before the catalog is cached");
  check(transfer(FIRST + 6, 0, &solar, -1) == CATALOG_OK, "the catalog blob");
  check(state_of(FIRST + 6, &wanted) == CACHE_FRESH && wanted == 0 &&
        catalog_elements_due(index_of(FIRST + 6)), "the catalog is fresh; its elements are due");
  check(catalog_open(index_of(FIRST + 6), &catalog) && catalog.extra_length == 0,
        "no second blob yet");
  check(transfer(FIRST + 6, 1, &elements, -1) == CATALOG_OK, "the second blob");
  check(state_of(FIRST + 6, &wanted) == CACHE_FRESH, "both complete");
  uint8_t back[300];
  check(catalog_open(index_of(FIRST + 6), &catalog) && catalog.extra_length == 300 &&
        catalog_extra_read(&catalog, 0, back, 300) && !memcmp(back, elements.bytes, 300) &&
        catalog_extra_read(&catalog, 250, back, 50) && !memcmp(back, elements.bytes + 250, 50) &&
        !catalog_extra_read(&catalog, 251, back, 50), "the second blob reads across chunks");
  restart();
  check(state_of(FIRST + 6, &wanted) == CACHE_FRESH, "and survives a restart");
  Spec newer_extra = {FIRST + 6, 1, &solar, &elements2, "Extra"};
  length = make_directory(&newer_extra, 1);
  catalog_dir_apply(s_message, length);
  check(state_of(FIRST + 6, &wanted) == CACHE_FRESH && wanted == 0 &&
        catalog_elements_due(index_of(FIRST + 6)), "newer elements do not make the catalog stale");
  writes = catalog_cache_writes();
  check(transfer(FIRST + 6, 1, &elements2, -1) == CATALOG_OK, "refresh the elements");
  check(catalog_cache_writes() - writes == 1 + 3 + 1 && state_of(FIRST + 6, &wanted) == CACHE_FRESH,
        "only the elements were written");
  check(catalog_open(index_of(FIRST + 6), &catalog) && catalog.provider == CATALOG_SOLAR_SYSTEM &&
        catalog.count == 5 && catalog_object(&catalog, 1, &object) && object.type == 10, "the catalog still opens");

  // Satellites: records and elements (DESIGN §8.3), accepted only where supported.
  Spec satellites = {FIRST + 7, 2, &sat, NULL, "Sats"};
  length = make_directory(&satellites, 1);
  if (astro_satellites_supported()) {
    Blob el1, el2, el3, no_magic, no_version, wrong_size, no_records;
    make_elements(&el1, 7, 0);
    make_elements(&el2, 7, 9);
    make_elements(&el3, 7, 21);
    make_elements(&no_magic, 7, 0); no_magic.bytes[0] = 'T';
    make_elements(&no_version, 7, 0); no_version.bytes[1] = 2;
    make_elements(&wrong_size, 7, 0); wrong_size.bytes[2] = 44;
    make_elements(&no_records, 7, 0); put16(no_records.bytes + 4, 0);
    Blob *fixups[] = {&no_magic, &no_version, &wrong_size, &no_records};
    for (unsigned k = 0; k < 4; ++k) {
      fixups[k]->checksum = catalog_checksum(CATALOG_CHECKSUM_START, fixups[k]->bytes,
                                             fixups[k]->length);
    }
    AstroSatElements elements;

    check(catalog_dir_apply(s_message, length) > 0 && transfer(FIRST + 7, 0, &sat, -1) == CATALOG_OK,
          "satellites are accepted where supported");
    check(catalog_open(index_of(FIRST + 7), &catalog) && catalog.provider == CATALOG_SATELLITE &&
          catalog.record_size == 8 && catalog.count == 3, "a satellite catalog opens");
    check(catalog_object(&catalog, 0, &object) && !strcmp(object.id, "P0") &&
          !strcmp(object.name, "Phone object number 0 with a long name") &&
          object.type == CATALOG_OBJECT_TYPE_SATELLITE && object.element_index == 0 &&
          !object.magnitude_known && !object.type_hidden, "a satellite record decodes");
    check(catalog_object(&catalog, 1, &object) && !strcmp(object.id, "P1") && object.name[0] == 0 &&
          object.element_index == 1, "name_str 0 is no name");
    check(catalog_object(&catalog, 2, &object) && object.element_index == 2 &&
          !catalog_object(&catalog, 3, &object), "the last record, and the end");
    check(!catalog_type_hidden(&catalog, CATALOG_OBJECT_TYPE_SATELLITE),
          "the satellite type is never hidden");
    check(!catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements), "no elements before blob 1");

    // Blob 1 joins the directory: the catalog stays fresh and opens; only blob 1 is due.
    Spec with_elements = {FIRST + 7, 2, &sat, &el1, "Sats"};
    length = make_directory(&with_elements, 1);
    check(catalog_dir_apply(s_message, length) > 0, "the directory adds blob 1");
    check(state_of(FIRST + 7, &wanted) == CACHE_FRESH && wanted == 0 &&
          catalog_elements_due(index_of(FIRST + 7)) && catalog_open(index_of(FIRST + 7), &catalog),
          "blob 1 alone never makes the catalog stale");
    uint32_t sat_writes = catalog_cache_writes();
    check(transfer(FIRST + 7, 1, &el1, -1) == CATALOG_OK &&
          catalog_cache_writes() - sat_writes == 1 + (el1.length + 127) / 128 + 1,
          "blob 1 into the existing slot: header, chunks, complete mark");
    check(!catalog_elements_due(index_of(FIRST + 7)) &&
          state_of(FIRST + 7, &wanted) == CACHE_FRESH && wanted == 0, "then nothing is due");
    // The same Catalog copy, opened before blob 1 arrived, reads it.
    check(catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements) &&
          fabs(elements.eccentricity - 0.0007) < 1e-12 &&
          fabs(elements.epoch_jd_utc - (2440587.5 + 1780000000.5 / 86400.0)) < 1e-9 &&
          fabs(elements.inclination - 0x0E38E38Eu * 2.0 * ASTRO_PI / 4294967296.0) < 1e-12 &&
          fabs(elements.mean_motion - 15.49835282 * 2.0 * ASTRO_PI / 1440.0) < 1e-12 &&
          fabs(elements.bstar - 1.0e-4) < 1e-9, "elements decode");
    check(!catalog_satellite_elements(&catalog, 1, 25544 + 1, &elements), "a record without VALID is refused");
    check(catalog_satellite_elements(&catalog, 6, 25544 + 6, &elements), "a record across a chunk boundary");
    check(!catalog_satellite_elements(&catalog, 7, 25544 + 7, &elements), "an index past the count is refused");
    check(!catalog_satellite_elements(&catalog, 0, 25545, &elements),
          "a record for another NORAD number (a list change) is refused");
    check(catalog_open(index_of(FIRST + 7), &catalog) && decodes_satellites(&catalog),
          "blob 0 is intact");

    // Nothing changes, nothing is written.
    sat_writes = catalog_cache_writes();
    check(catalog_dir_apply(s_message, length) == 0 && !catalog_elements_due(index_of(FIRST + 7)) &&
          catalog_cache_writes() == sat_writes, "unchanged blob 1 writes nothing");
    restart();
    check(!catalog_elements_due(index_of(FIRST + 7)) && catalog_open(index_of(FIRST + 7), &catalog) &&
          catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements), "blob 1 survives a restart");

    // New elements: the old ones still read, blob 0 stays fresh and is not rewritten.
    Spec newer_elements = {FIRST + 7, 2, &sat, &el2, "Sats"};
    length = make_directory(&newer_elements, 1);
    check(catalog_dir_apply(s_message, length) > 0, "the phone has new elements");
    check(state_of(FIRST + 7, &wanted) == CACHE_FRESH && wanted == 0 &&
          catalog_elements_due(index_of(FIRST + 7)) &&
          catalog_open(index_of(FIRST + 7), &catalog) && decodes_satellites(&catalog) &&
          catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements) &&
          elements.epoch_jd_utc < 2440587.5 + 1780000010.0 / 86400.0, "changed blob 1: still fresh");
    sat_writes = catalog_cache_writes();
    check(transfer(FIRST + 7, 1, &el2, -1) == CATALOG_OK &&
          catalog_cache_writes() - sat_writes == 1 + (el2.length + 127) / 128 + 1 &&
          !catalog_elements_due(index_of(FIRST + 7)) && decodes_satellites(&catalog) &&
          catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements) &&
          elements.epoch_jd_utc > 2440587.5 + 1780000008.0 / 86400.0, "only blob 1 was written");

    // A blob-1 transfer cut off: blob 0 stays usable, the incomplete blob 1 is not read.
    Spec third = {FIRST + 7, 2, &sat, &el3, "Sats"};
    length = make_directory(&third, 1);
    catalog_dir_apply(s_message, length);
    check(transfer(FIRST + 7, 1, &el3, 1) == CATALOG_OK, "stop in the middle of blob 1");
    restart();
    check(state_of(FIRST + 7, &wanted) == CACHE_FRESH && wanted == 0 &&
          catalog_open(index_of(FIRST + 7), &catalog) && decodes_satellites(&catalog) &&
          !catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements) &&
          catalog_elements_due(index_of(FIRST + 7)), "cut off: blob 0 usable, blob 1 due again");
    for (int cut = 0; cut < 4; ++cut) {  // header, two chunks, complete mark
      s_fail_after = cut;
      check(transfer(FIRST + 7, 1, &el3, -1) == CATALOG_ERR_WRITE, "a failed blob 1 write");
      s_fail_after = -1;
      restart();
      check(state_of(FIRST + 7, &wanted) == CACHE_FRESH && catalog_open(index_of(FIRST + 7), &catalog) &&
            decodes_satellites(&catalog) && !catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements),
            "a failed write leaves blob 0 usable and blob 1 unused");
    }
    check(transfer(FIRST + 7, 1, &el3, -1) == CATALOG_OK && !catalog_elements_due(index_of(FIRST + 7)) &&
          catalog_open(index_of(FIRST + 7), &catalog) && catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements),
          "a later transfer completes blob 1");

    // Headers that do not match the format are refused.
    const Blob *malformed[] = {&no_magic, &no_version, &wrong_size, &no_records};
    for (unsigned k = 0; k < 4; ++k) {
      Spec bad_elements = {FIRST + 7, 2, &sat, malformed[k], "Sats"};
      length = make_directory(&bad_elements, 1);
      catalog_dir_apply(s_message, length);
      check(transfer(FIRST + 7, 1, malformed[k], -1) == CATALOG_OK &&
            catalog_open(index_of(FIRST + 7), &catalog) &&
            !catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements),
            "a blob 1 with a bad header gives no elements");
    }
    // Element state and position from the cached record (#107): age, the age limit and the
    // propagator. Records 2 and 4 are 0.7.x flag-only deep-space records (DEEP_SPACE set, VALID
    // clear); record 3 is a deep-space record with full elements (VALID and DEEP_SPACE).
    {
      Blob deep;
      make_elements(&deep, 7, 0);
      uint8_t *r2 = deep.bytes + 8 + 2 * 40, *r3 = deep.bytes + 8 + 3 * 40, *r4 = deep.bytes + 8 + 4 * 40;
      r2[10] = 2; put32(r2 + 28, 300000); put32(r2 + 32, 100270000);  // 1.0027 rev/day, e 0.0003
      memcpy(r3, deep.bytes + 8, 40);
      put32(r3, 25544 + 3); r3[10] = 3; put32(r3 + 28, 300000); put32(r3 + 32, 100270000);
      r4[10] = 2; put32(r4 + 28, 200000000); put32(r4 + 32, 100000000);  // e 0.2 at 1 rev/day
      deep.checksum = catalog_checksum(CATALOG_CHECKSUM_START, deep.bytes, deep.length);
      Spec deep_spec = {FIRST + 7, 2, &sat, &deep, "Sats"};
      length = make_directory(&deep_spec, 1);
      catalog_dir_apply(s_message, length);
      check(catalog_elements_due(index_of(FIRST + 7)), "a blob 1 with deep-space records is due once");
      check(transfer(FIRST + 7, 1, &deep, -1) == CATALOG_OK && !catalog_elements_due(index_of(FIRST + 7)) &&
            catalog_open(index_of(FIRST + 7), &catalog), "deep-space blob 1 arrives; then nothing is due");
      check(!catalog_satellite_elements(&catalog, 2, 25544 + 2, &elements) &&
            !catalog_satellite_elements(&catalog, 4, 25544 + 4, &elements),
            "a flag-only DEEP_SPACE record has no elements");
      check(catalog_satellite_elements(&catalog, 3, 25544 + 3, &elements) &&
            fabs(elements.mean_motion * 1440.0 / (2 * ASTRO_PI) - 1.0027) < 1e-9,
            "a VALID deep-space record decodes");
      CatalogObject sat_object;
      double jd0 = 2440587.5 + 1780000000.5 / 86400.0, age = 99;
      AstroBodyPosition position;
      check(catalog_object(&catalog, 0, &sat_object), "satellite object");
      sat_object.norad = 25544;
      check(catalog_satellite_state(&catalog, &sat_object, jd0 + 1.0, &age) == CATALOG_SAT_OK &&
            fabs(age - 1.0) < 1e-9, "one day after the epoch: usable, age 1 d");
      check(catalog_apparent(&catalog, &sat_object, NULL, astro_julian_tt(jd0 + 1.0), &position) &&
            fabs(position.element_age_days - 1.0) < 1e-9 && position.equatorial.distance_au > 0 &&
            !position.magnitude_known, "a position, with the element age");
      check(catalog_satellite_state(&catalog, &sat_object, jd0 - 2.9, &age) == CATALOG_SAT_OK &&
            catalog_satellite_state(&catalog, &sat_object, jd0 + 3.1, &age) == CATALOG_SAT_OK,
            "within the limit on either side of the epoch (about 3.2 d)");
      check(catalog_satellite_state(&catalog, &sat_object, jd0 + 3.3, &age) == CATALOG_SAT_TOO_OLD &&
            fabs(age - 3.3) < 1e-9 &&
            catalog_satellite_state(&catalog, &sat_object, jd0 - 3.3, NULL) == CATALOG_SAT_TOO_OLD,
            "past the age limit: too old, either side");
      check(!catalog_apparent(&catalog, &sat_object, NULL, astro_julian_tt(jd0 + 10.0), &position),
            "no position when too old");
      sat_object.element_index = 1; sat_object.norad = 25544 + 1;
      check(catalog_satellite_state(&catalog, &sat_object, jd0, NULL) == CATALOG_SAT_NO_ELEMENTS &&
            !catalog_apparent(&catalog, &sat_object, NULL, astro_julian_tt(jd0), &position),
            "a record with VALID clear has no elements");
      sat_object.element_index = 2; sat_object.norad = 25544 + 2;
      check(catalog_satellite_state(&catalog, &sat_object, jd0, NULL) == CATALOG_SAT_NO_ELEMENTS &&
            !catalog_apparent(&catalog, &sat_object, NULL, astro_julian_tt(jd0), &position),
            "a 0.7.x flag-only deep-space record: no elements, the phone is asked again");
      sat_object.element_index = 4; sat_object.norad = 25544 + 4;
      check(catalog_satellite_state(&catalog, &sat_object, jd0, NULL) == CATALOG_SAT_NO_ELEMENTS,
            "the DEEP_SPACE bit without VALID: no elements, whatever the numbers");
      sat_object.element_index = 3; sat_object.norad = 25544 + 3;
      check(catalog_satellite_state(&catalog, &sat_object, jd0 + 1.0, &age) == CATALOG_SAT_OK &&
            catalog_satellite_is_deep() && fabs(age - 1.0) < 1e-9 &&
            catalog_apparent(&catalog, &sat_object, NULL, astro_julian_tt(jd0 + 1.0), &position) &&
            position.equatorial.distance_au * ASTRO_AU_KM > 30000 &&
            position.equatorial.distance_au * ASTRO_AU_KM < 60000,
            "a geosynchronous record with VALID and DEEP_SPACE has a position");
      check(catalog_satellite_state(&catalog, &sat_object, jd0 + 13.5, &age) == CATALOG_SAT_OK &&
            catalog_satellite_state(&catalog, &sat_object, jd0 - 13.5, &age) == CATALOG_SAT_OK &&
            catalog_satellite_state(&catalog, &sat_object, jd0 + 14.5, &age) == CATALOG_SAT_TOO_OLD &&
            catalog_satellite_state(&catalog, &sat_object, jd0 - 14.5, &age) == CATALOG_SAT_TOO_OLD,
            "the deep-space age limit is the 14 day cap");
      sat_object.element_index = 0; sat_object.norad = 25544;
      check(catalog_satellite_state(&catalog, &sat_object, jd0, &age) == CATALOG_SAT_OK &&
            !catalog_satellite_is_deep(), "the low-orbit record is not deep space");
      sat_object.element_index = 0; sat_object.norad = 25544 + 1;
      check(catalog_satellite_state(&catalog, &sat_object, jd0, NULL) == CATALOG_SAT_NO_ELEMENTS,
            "another NORAD number at the index (a list change): no elements");
    }
    // Catalogs that are not satellite catalogs have none.
    // (With one slot the catalog is no longer cached; then there is nothing to read either.)
    check(!catalog_open(index_of(FIRST + 6), &catalog) ||
          !catalog_satellite_elements(&catalog, 0, 25544 + 0, &elements), "only a satellite catalog has elements");
  } else {
    check(catalog_dir_apply(s_message, length) < 0, "satellites are refused here");
  }

  {
    // default_object (DESIGN §8.3, §8.7): the opening index, and the saved index of a catalog
    // forgotten when its blob 0 changes.
    const uint16_t id = FIRST + 9;
    Blob mine = list, changed = other, bad_default = list, none = list;
    Catalog catalog;
    int32_t saved;
    put16(mine.bytes + 18, 4);  // object index 3
    mine.checksum = catalog_checksum(CATALOG_CHECKSUM_START, mine.bytes, mine.length);
    put16(bad_default.bytes + 18, OBJECTS + 1);  // one past the last object
    bad_default.checksum = catalog_checksum(CATALOG_CHECKSUM_START, bad_default.bytes,
                                            bad_default.length);
    none.checksum = catalog_checksum(CATALOG_CHECKSUM_START, none.bytes, none.length);
    Spec spec = {id, 0, &mine, NULL, "Phone"};
    catalog_dir_apply(s_message, make_directory(&spec, 1));
    check(transfer(id, 0, &mine, -1) == CATALOG_OK && catalog_open(index_of(id), &catalog) &&
          catalog.default_index == 3, "default_object 4 opens at index 3");
    spec.blob = &bad_default;
    catalog_dir_apply(s_message, make_directory(&spec, 1));
    check(transfer(id, 0, &bad_default, -1) == CATALOG_OK && catalog_open(index_of(id), &catalog) &&
          catalog.default_index == 0, "an out-of-range default_object is ignored");
    spec.blob = &none;
    catalog_dir_apply(s_message, make_directory(&spec, 1));
    check(transfer(id, 0, &none, -1) == CATALOG_OK && catalog_open(index_of(id), &catalog) &&
          catalog.default_index == 0, "default_object 0 means none");

    selection_object(id, &saved);  // opened again: a forgotten catalog may save
    selection_save(id, 7);
    check(transfer(id, 0, &none, -1) == CATALOG_OK && selection_object(id, &saved) && saved == 7,
          "a repeated, identical blob 0 keeps the saved selection");
    catalog_dir_apply(s_message, make_directory(&spec, 1));
    check(catalog_dir_apply(s_message, make_directory(&spec, 1)) == 0 &&
          selection_object(id, &saved) && saved == 7, "an unchanged directory keeps it");
    spec.blob = &changed;
    catalog_dir_apply(s_message, make_directory(&spec, 1));
    check(selection_object(id, &saved) && saved == 7, "a new directory alone forgets nothing yet");
    check(transfer(id, 0, &changed, 0) == CATALOG_OK && !selection_object(id, &saved),
          "a changed blob 0 forgets the saved selection");
    check(transfer(id, 0, &changed, -1) == CATALOG_OK, "the transfer completes");
    selection_object(id, &saved);
    selection_save(id, 2);
    check(transfer(id, 0, &changed, -1) == CATALOG_OK && selection_object(id, &saved) && saved == 2,
          "and the next identical one keeps the new selection");
  }

  test_reference_records();

  (void)s_unused;
  if (s_failures) return EXIT_FAILURE;
  printf("Catalog cache tests passed (%u slots, %u chunks)\n", CATALOG_CACHE_SLOTS,
         CATALOG_CACHE_CHUNKS);
  return EXIT_SUCCESS;
}
#endif
