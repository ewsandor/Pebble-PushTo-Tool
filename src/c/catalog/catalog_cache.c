#include "catalog_cache.h"

#include "../astro/astro.h"
#include "../logging.h"
#include "../services/persist_keys.h"
#include "../services/selection.h"

#include <string.h>

// Persist keys in 0x20000..0x210FF, apart from every other key (services/persist_keys.h).
#define NO_SLOT 0xFFu
#define HEADER_MAGIC 0xC5u
#define HEADER_VERSION 1u
#define MAX_BLOB_BYTES (CATALOG_CACHE_CHUNKS * CATALOG_CHUNK_BYTES)
#define SATELLITE_PROVIDER 2u

uint32_t catalog_checksum(uint32_t state, const uint8_t *data, size_t length) {
  for (size_t i = 0; i < length; ++i) state = (state ^ data[i]) * 0x01000193u;
  return state;
}

#if defined(CATALOG_PHONE)

typedef struct __attribute__((packed)) {
  uint8_t magic;
  uint8_t version;
  uint16_t id;
  uint8_t provider;
  uint8_t flags;
  uint8_t complete;  // bit per blob: written, read back and checksummed
  uint8_t reserved;
  uint32_t stamp;    // fill order, for replacing the least recently used slot after a restart
  uint32_t length[CATALOG_BLOBS];
  uint32_t checksum[CATALOG_BLOBS];
} SlotHeader;

/* All state in one struct, so each function addresses it from one base. */
static struct {
  /* A slot's header key, read once at launch; id 0 marks a free slot. In RAM, `complete` is the
   * bitmap of verified blobs (checked at launch and after each write) and `stamp` is bumped on
   * each use. */
  SlotHeader slot[CATALOG_CACHE_SLOTS];
  /* The only buffer persist data is read into: one chunk at a time, never on the stack, which
   * firmware calls share (DESIGN §12.2). A directory entry being worked on is read into it too,
   * which drops the cached chunk. */
  union {
    uint8_t chunk[CATALOG_CHUNK_BYTES];
    CatalogDirEntry entry;
  };
  uint32_t clock;
  uint32_t writes;
  uint16_t chunk_index;
  uint8_t dir_count;
  uint8_t chunk_slot;  // NO_SLOT when the buffer holds no chunk
  uint8_t chunk_blob;
  uint8_t chunk_size;
  struct {
    uint16_t id;
    uint16_t next;
    uint16_t total;
    uint8_t slot;
    uint8_t blob;
    bool active;
  } write;
} s = {.chunk_slot = NO_SLOT};

uint32_t catalog_cache_writes(void) {
  return s.writes;
}

static uint16_t chunks_of(uint32_t length) {
  return (uint16_t)((length + CATALOG_CHUNK_BYTES - 1) / CATALOG_CHUNK_BYTES);
}

static uint32_t slot_key(uint8_t slot) {
  return SLOT_KEYS + slot * SLOT_STRIDE;
}

static uint32_t chunk_key(uint8_t slot, uint8_t blob, uint16_t index) {
  return slot_key(slot) + 1 + blob * BLOB_STRIDE + index;
}

// Every persist write of this module, so they are counted and logged in one place.
static bool put(uint32_t key, const void *data, size_t size) {
  ++s.writes;
  ASTRO_LOG(APP_LOG_LEVEL_DEBUG, "Cache write key %lx, %u B", (unsigned long)key,
            (unsigned)size);
  return persist_write_data(key, data, size) == (int)size;
}

static bool provider_ok(uint8_t provider) {
  return provider < SATELLITE_PROVIDER ||
         (provider == SATELLITE_PROVIDER && astro_satellites_supported());
}

static bool entry_valid(const CatalogDirEntry *entry) {
  return entry->id >= CATALOG_PHONE_ID_MIN && provider_ok(entry->provider) && entry->length[0];
}

static const uint8_t *load_chunk(uint8_t slot, uint8_t blob, uint16_t index, size_t *size) {
  if (s.chunk_slot != slot || s.chunk_blob != blob || s.chunk_index != index) {
    s.chunk_slot = NO_SLOT;
    int bytes = persist_read_data(chunk_key(slot, blob, index), s.chunk, sizeof(s.chunk));
    if (bytes <= 0) return NULL;
    s.chunk_slot = slot;
    s.chunk_blob = blob;
    s.chunk_index = index;
    s.chunk_size = (uint8_t)bytes;
  }
  *size = s.chunk_size;
  return s.chunk;
}

// Reads a blob back and compares it with the length and checksum in the slot's header.
static bool verify(uint8_t slot, uint8_t blob) {
  uint32_t length = s.slot[slot].length[blob], sum = CATALOG_CHECKSUM_START;
  for (uint16_t i = 0; length; ++i) {
    size_t size, expected = length < CATALOG_CHUNK_BYTES ? length : CATALOG_CHUNK_BYTES;
    const uint8_t *chunk = load_chunk(slot, blob, i, &size);
    if (!chunk || size != expected) return false;
    sum = catalog_checksum(sum, chunk, size);
    length -= size;
  }
  return sum == s.slot[slot].checksum[blob];
}

static uint8_t find_slot(uint16_t id) {
  for (uint8_t i = 0; id && i < CATALOG_CACHE_SLOTS; ++i) {
    if (s.slot[i].id == id) return i;
  }
  return NO_SLOT;
}

// Reads entry `index` into s.entry.
static bool dir_read(uint8_t index) {
  s.chunk_slot = NO_SLOT;
  return persist_read_data(DIR_KEY + 1 + index, &s.entry, sizeof(s.entry)) ==
         (int)sizeof(s.entry);
}

void catalog_cache_init(void) {
  // The saved directory is valid up to its first bad entry.
  int32_t count = persist_exists(DIR_KEY) ? persist_read_int(DIR_KEY) : 0;
  for (s.dir_count = 0; s.dir_count < count && s.dir_count < CATALOG_DIR_MAX; ++s.dir_count) {
    if (!dir_read(s.dir_count) || !entry_valid(&s.entry)) break;
  }
  // Each blob is checked once here; later opens trust the bitmap.
  for (uint8_t i = 0; i < CATALOG_CACHE_SLOTS; ++i) {
    SlotHeader *h = &s.slot[i];
    if (persist_read_data(slot_key(i), h, sizeof(*h)) != (int)sizeof(*h) ||
        h->magic != HEADER_MAGIC || h->version != HEADER_VERSION ||
        h->id < CATALOG_PHONE_ID_MIN || h->length[0] > MAX_BLOB_BYTES ||
        h->length[1] > MAX_BLOB_BYTES) {
      memset(h, 0, sizeof(*h));
      continue;
    }
    if (h->stamp > s.clock) s.clock = h->stamp;
    for (uint8_t blob = 0; blob < CATALOG_BLOBS; ++blob) {
      if (((h->complete >> blob) & 1) && !verify(i, blob)) {
        h->complete &= (uint8_t)~(1u << blob);
      }
    }
  }
}

uint8_t catalog_dir_count(void) {
  return s.dir_count;
}

bool catalog_dir_get(uint8_t index, uint16_t *id, uint8_t *flags) {
  if (index >= s.dir_count || !dir_read(index)) return false;
  if (id) *id = s.entry.id;
  if (flags) *flags = s.entry.flags;
  return true;
}

int catalog_dir_apply(const uint8_t *data, size_t length) {
  uint8_t count = length ? data[0] : CATALOG_DIR_MAX + 1;
  const CatalogDirEntry *entries = (const CatalogDirEntry *)(data + 1);
  if (count > CATALOG_DIR_MAX || length != 1 + count * sizeof(CatalogDirEntry)) return -1;
  for (uint8_t i = 0; i < count; ++i) {
    for (uint8_t j = 0; j < i; ++j) {
      if (entries[j].id == entries[i].id) return -1;
    }
    if (!entry_valid(&entries[i])) return -1;
  }
  int changed = count != s.dir_count;
  s.chunk_slot = NO_SLOT;  // the chunk buffer holds the saved entries below
  for (uint8_t i = 0; i < count; ++i) {
    if (persist_read_data(DIR_KEY + 1 + i, s.chunk, sizeof(entries[i])) !=
            (int)sizeof(entries[i]) || memcmp(s.chunk, &entries[i], sizeof(entries[i])) != 0) {
      if (!put(DIR_KEY + 1 + i, &entries[i], sizeof(entries[i]))) return -1;
      changed = 1;
    }
  }
  if (count != s.dir_count) {
    ++s.writes;
    if (persist_write_int(DIR_KEY, count) < 0) return -1;
    s.dir_count = count;
  }
  return changed;
}

/* A blob is current when it is complete and its length and checksum match the directory entry
 * (read into s.entry by the caller). */
static bool blob_current(const SlotHeader *h, uint8_t blob) {
  return ((h->complete >> blob) & 1) && h->length[blob] == s.entry.length[blob] &&
         h->checksum[blob] == s.entry.checksum[blob];
}

// Freshness is judged on blob 0 alone: the second blob never makes an openable catalog stale.
CacheState catalog_dir_state(uint8_t index, uint8_t *wanted) {
  static const SlotHeader none;
  uint8_t want = 0;
  const SlotHeader *h = &none;
  if (index < s.dir_count && dir_read(index)) {
    uint8_t slot = find_slot(s.entry.id);
    if (slot != NO_SLOT) h = &s.slot[slot];
    if (s.entry.length[0] && !blob_current(h, 0)) want = 1;
  }
  if (wanted) *wanted = want;
  return !(h->complete & 1) ? CACHE_MISSING : want ? CACHE_STALE : CACHE_FRESH;
}

bool catalog_dir_extra_due(uint8_t index) {
  if (index >= s.dir_count || !dir_read(index) || !s.entry.length[1]) return false;
  uint8_t slot = find_slot(s.entry.id);
  // Only into an existing, complete slot: a blob 1 alone never creates or replaces a slot.
  return slot != NO_SLOT && (s.slot[slot].complete & 1) && !blob_current(&s.slot[slot], 1);
}

bool catalog_cache_info(uint16_t id, CatalogCacheInfo *info) {
  uint8_t slot = find_slot(id);
  if (slot == NO_SLOT || !(s.slot[slot].complete & 1)) return false;
  SlotHeader *h = &s.slot[slot];
  h->stamp = ++s.clock;
  info->provider = h->provider;
  info->length[0] = h->length[0];
  info->length[1] = (s.slot[slot].complete & 2) ? h->length[1] : 0;
  return true;
}

bool catalog_cache_read(uint16_t id, uint8_t blob, uint32_t offset, void *destination,
                        size_t length) {
  uint8_t slot = find_slot(id), *out = destination;
  if (blob >= CATALOG_BLOBS || slot == NO_SLOT || !((s.slot[slot].complete >> blob) & 1)) {
    return false;
  }
  while (length) {
    size_t size, within = offset % CATALOG_CHUNK_BYTES;
    const uint8_t *chunk = load_chunk(slot, blob, (uint16_t)(offset / CATALOG_CHUNK_BYTES), &size);
    if (!chunk || within >= size) return false;
    size_t take = size - within < length ? size - within : length;
    memcpy(out, chunk + within, take);
    out += take;
    offset += take;
    length -= take;
  }
  return true;
}

// Chunk keys of a blob from `keep` on; leftovers would use up the 4 KB platforms' persist space.
static void trim(uint8_t slot, uint8_t blob, uint16_t keep) {
  for (uint16_t i = keep; i < CATALOG_CACHE_CHUNKS; ++i) {
    if (persist_exists(chunk_key(slot, blob, i))) persist_delete(chunk_key(slot, blob, i));
  }
}

// Frees a slot and its keys.
static void wipe(uint8_t slot) {
  s.chunk_slot = NO_SLOT;
  if (s.write.active && s.write.slot == slot) s.write.active = false;
  trim(slot, 0, 0);
  trim(slot, 1, 0);
  persist_delete(slot_key(slot));
  memset(&s.slot[slot], 0, sizeof(s.slot[slot]));
}

void catalog_cache_abort(void) {
  s.write.active = false;
}

CatalogStatus catalog_cache_begin(uint16_t id, uint8_t blob, uint32_t length,
                                  uint32_t checksum) {
  uint8_t index = 0, slot = find_slot(id);
  s.write.active = false;
  while (index < s.dir_count && (!dir_read(index) || s.entry.id != id)) ++index;
  if (blob >= CATALOG_BLOBS || index == s.dir_count || length != s.entry.length[blob] ||
      checksum != s.entry.checksum[blob]) {
    return CATALOG_ERR_BAD_DATA;
  }
  // Refused before anything is written or deleted.
  if (s.entry.length[0] > MAX_BLOB_BYTES || s.entry.length[1] > MAX_BLOB_BYTES ||
      chunks_of(s.entry.length[0]) + chunks_of(s.entry.length[1]) > CATALOG_CACHE_CHUNKS) {
    return CATALOG_ERR_TOO_LARGE;
  }
  // A complete blob 0 about to be replaced by different data: the saved object index may not fit.
  bool list_changed = slot != NO_SLOT && blob == 0 && (s.slot[slot].complete & 1u) &&
                      s.slot[slot].checksum[0] != checksum;
  if (slot == NO_SLOT) {
    // A free slot, else the least recently used.
    slot = 0;
    for (uint8_t i = 0; i < CATALOG_CACHE_SLOTS; ++i) {
      if (s.slot[i].stamp < s.slot[slot].stamp) slot = i;
      if (!s.slot[i].id) {
        slot = i;
        break;
      }
    }
    wipe(slot);
  } else {
    trim(slot, blob, chunks_of(length));
  }
  SlotHeader *h = &s.slot[slot];
  h->magic = HEADER_MAGIC;
  h->version = HEADER_VERSION;
  h->id = id;
  h->provider = s.entry.provider;
  h->flags = s.entry.flags;
  h->complete &= (uint8_t)~(1u << blob);
  h->length[blob] = length;
  h->checksum[blob] = checksum;
  h->stamp = ++s.clock;
  s.chunk_slot = NO_SLOT;
  if (!put(slot_key(slot), h, sizeof(*h))) {
    memset(&s.slot[slot], 0, sizeof(s.slot[slot]));
    return CATALOG_ERR_WRITE;
  }
  // The old list is gone from here on, even if this transfer is cut off.
  if (list_changed) selection_forget(id);
  s.write.active = true;
  s.write.id = id;
  s.write.slot = slot;
  s.write.blob = blob;
  s.write.total = chunks_of(length);
  s.write.next = 0;
  return CATALOG_OK;
}

CatalogStatus catalog_cache_chunk(uint16_t sequence, const uint8_t *data, size_t length) {
  if (!s.write.active) return CATALOG_ERR_NOT_REQUESTED;
  if (s.write.next && sequence == s.write.next - 1) return CATALOG_OK;  // repeated
  if (sequence != s.write.next || sequence >= s.write.total) return CATALOG_ERR_SEQUENCE;
  size_t expected = s.slot[s.write.slot].length[s.write.blob] - sequence * CATALOG_CHUNK_BYTES;
  if (expected > CATALOG_CHUNK_BYTES) expected = CATALOG_CHUNK_BYTES;
  if (length != expected) return CATALOG_ERR_BAD_DATA;
  s.chunk_slot = NO_SLOT;
  if (!put(chunk_key(s.write.slot, s.write.blob, sequence), data, length)) {
    s.write.active = false;
    return CATALOG_ERR_WRITE;
  }
  ++s.write.next;
  return CATALOG_OK;
}

CatalogStatus catalog_cache_end(uint16_t id, uint8_t blob, uint16_t chunks) {
  uint8_t slot = s.write.slot;
  if (!s.write.active) {
    // The phone repeats its end when it missed our reply.
    slot = find_slot(id);
    return slot != NO_SLOT && blob < CATALOG_BLOBS && ((s.slot[slot].complete >> blob) & 1) ?
           CATALOG_OK : CATALOG_ERR_NOT_REQUESTED;
  }
  if (id != s.write.id || blob != s.write.blob) return CATALOG_ERR_BAD_DATA;
  if (chunks != s.write.total || s.write.next != s.write.total) return CATALOG_ERR_SEQUENCE;
  s.write.active = false;
  // Read back what is stored, then mark it complete; a copy cut off before this is never used.
  if (!verify(slot, blob)) return CATALOG_ERR_CHECKSUM;
  s.slot[slot].complete |= (uint8_t)(1u << blob);
  if (put(slot_key(slot), &s.slot[slot], sizeof(SlotHeader))) return CATALOG_OK;
  s.slot[slot].complete &= (uint8_t)~(1u << blob);
  return CATALOG_ERR_WRITE;
}

void catalog_cache_delete(uint16_t id) {
  uint8_t slot = find_slot(id);
  if (slot != NO_SLOT) wipe(slot);
}

#else  // !CATALOG_PHONE: no phone catalogs on this platform (DESIGN §8.8); nothing is called.

void catalog_cache_init(void) {}
uint8_t catalog_dir_count(void) { return 0; }
bool catalog_dir_get(uint8_t index, uint16_t *id, uint8_t *flags) {
  (void)index; (void)id; (void)flags;
  return false;
}
int catalog_dir_apply(const uint8_t *data, size_t length) {
  (void)data; (void)length;
  return -1;
}
CacheState catalog_dir_state(uint8_t index, uint8_t *wanted) {
  (void)index; (void)wanted;
  return CACHE_MISSING;
}
bool catalog_dir_extra_due(uint8_t index) { (void)index; return false; }
bool catalog_cache_info(uint16_t id, CatalogCacheInfo *info) {
  (void)id; (void)info;
  return false;
}
bool catalog_cache_read(uint16_t id, uint8_t blob, uint32_t offset, void *destination,
                        size_t length) {
  (void)id; (void)blob; (void)offset; (void)destination; (void)length;
  return false;
}
CatalogStatus catalog_cache_begin(uint16_t id, uint8_t blob, uint32_t length, uint32_t checksum) {
  (void)id; (void)blob; (void)length; (void)checksum;
  return CATALOG_ERR_NOT_REQUESTED;
}
CatalogStatus catalog_cache_chunk(uint16_t sequence, const uint8_t *data, size_t length) {
  (void)sequence; (void)data; (void)length;
  return CATALOG_ERR_NOT_REQUESTED;
}
CatalogStatus catalog_cache_end(uint16_t id, uint8_t blob, uint16_t chunks) {
  (void)id; (void)blob; (void)chunks;
  return CATALOG_ERR_NOT_REQUESTED;
}
void catalog_cache_abort(void) {}
void catalog_cache_delete(uint16_t id) { (void)id; }
uint32_t catalog_cache_writes(void) { return 0; }

#endif  // CATALOG_PHONE
