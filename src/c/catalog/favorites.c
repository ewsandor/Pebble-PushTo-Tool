#include "favorites.h"

#include "../services/persist_keys.h"

#include <string.h>

#define LIST_KEY FAVORITES_LIST_KEY
#define PENDING_KEY FAVORITES_PENDING_KEY
// One persist value holds at most 256 B; 50 references of 3 B fit one key.
#define REFS_PER_KEY 50u
#define LIST_KEYS (FAVORITES_LIMIT / REFS_PER_KEY)
#define MAX_ENTRIES (FAVORITES_LIMIT + FAVORITES_SLACK)
// Entry flags: the change is not confirmed by the phone yet; the entry is a removed favorite.
#define PENDING 0x01
#define REMOVED 0x02

/* Entries of 4 bytes: the reference (3 bytes, little-endian) and the flags. */
static uint8_t s_entries[MAX_ENTRIES * 4];
static uint8_t s_count;
// The oldest unconfirmed change was sent and its result is awaited (stop and wait).
static bool s_awaiting;
static bool s_request_wanted;
static bool s_pending_dirty;    // unconfirmed changes differ from key 16
static bool s_confirmed_dirty;  // the confirmed list differs from keys 14 and 15
static bool s_full_refused;
static uint32_t s_writes;
// The source catalog of the last object read; built-in catalogs do not change while running.
static Catalog s_source;

static uint8_t *entry(uint8_t position) { return s_entries + position * 4; }

static uint32_t ref_at(const uint8_t *e) {
  return (uint32_t)e[0] | ((uint32_t)e[1] << 8) | ((uint32_t)e[2] << 16);
}

uint8_t favorites_count(void) {
  return s_count;
}

uint8_t favorites_shown(void) {
  uint8_t shown = 0;
  for (uint8_t i = 0; i < s_count; ++i) shown += !(entry(i)[3] & REMOVED);
  return shown;
}

bool favorites_find(uint32_t ref, uint16_t *position) {
  for (uint8_t i = 0; i < s_count; ++i) {
    if (ref_at(entry(i)) == ref) {
      if (position) *position = i;
      return true;
    }
  }
  return false;
}

bool favorites_removed(uint16_t position) {
  return position < s_count && (entry((uint8_t)position)[3] & REMOVED);
}

static uint8_t *add_entry(uint32_t ref, uint8_t flags) {
  if (s_count >= MAX_ENTRIES) return NULL;
  uint8_t *e = entry(s_count++);
  e[0] = (uint8_t)ref;
  e[1] = (uint8_t)(ref >> 8);
  e[2] = (uint8_t)(ref >> 16);
  e[3] = flags;
  return e;
}

static void remove_entry(uint8_t position) {
  memmove(entry(position), entry(position + 1), (s_count - position - 1) * 4u);
  --s_count;
}

static uint8_t pending_count(void) {
  uint8_t count = 0;
  for (uint8_t i = 0; i < s_count; ++i) count += entry(i)[3] & PENDING;
  return count;
}

// Applies an unconfirmed change to the list: the state is 1 to add or 0 to remove.
static void apply_change(uint32_t ref, uint8_t state) {
  uint16_t position;
  uint8_t *e = favorites_find(ref, &position) ? entry((uint8_t)position) :
               state ? add_entry(ref, 0) : NULL;
  if (e) e[3] = (uint8_t)(PENDING | (state ? 0 : REMOVED));
}


void favorites_init(void) {
  s_count = 0;
  for (uint8_t k = 0; k < LIST_KEYS && persist_exists(LIST_KEY + k); ++k) {
    // A second key continues a full first one.
    if (s_count != k * REFS_PER_KEY) break;
    int read = persist_read_data(LIST_KEY + k, s_entries + k * REFS_PER_KEY * 3,
                                 REFS_PER_KEY * 3);
    if (read > 0) s_count = (uint8_t)(s_count + (uint8_t)read / 3);
  }
  // Spread the 3-byte references to entries, from the end.
  for (int i = s_count - 1; i >= 0; --i) {
    memmove(entry((uint8_t)i), s_entries + i * 3, 3);
    entry((uint8_t)i)[3] = 0;
  }
  uint8_t pending[FAVORITES_MAX_PENDING * 4];
  int read = persist_exists(PENDING_KEY) ?
             persist_read_data(PENDING_KEY, pending, sizeof(pending)) : 0;
  for (int i = 0; i + 4 <= read; i += 4) {
    uint32_t ref = ref_at(pending + i);
    if (favorites_ref_catalog(ref) && pending[i + 3] <= 1) apply_change(ref, pending[i + 3]);
  }
}

// Writes a stored value only if it differs (DESIGN §10.3).
static __attribute__((noinline)) void store_list(const uint8_t *data, uint8_t count) {
  uint8_t stored[REFS_PER_KEY * 3];
  for (uint8_t k = 0; k < LIST_KEYS; ++k) {
    uint32_t key = LIST_KEY + k;
    uint32_t offset = k * REFS_PER_KEY * 3, bytes = 0;
    if (count * 3u > offset) {
      bytes = count * 3u - offset;
      if (bytes > REFS_PER_KEY * 3) bytes = REFS_PER_KEY * 3;
    }
    if (!bytes) {
      if (persist_exists(key)) {
        persist_delete(key);
        ++s_writes;
      }
    } else if (!(persist_exists(key) && persist_get_size(key) == (int)bytes &&
                 persist_read_data(key, stored, bytes) == (int)bytes &&
                 memcmp(stored, data + offset, bytes) == 0)) {
      if (persist_write_data(key, data + offset, bytes) == (int)bytes) ++s_writes;
    }
  }
}

void favorites_deinit(void) {
  uint8_t pending[FAVORITES_MAX_PENDING * 4];
  uint8_t bytes = 0, confirmed = 0;
  for (uint8_t i = 0; i < s_count; ++i) {
    const uint8_t *e = entry(i);
    if (e[3] & PENDING) {
      memcpy(pending + bytes, e, 3);
      pending[bytes + 3] = !(e[3] & REMOVED);
      bytes += 4;
    }
    // Compacted in place: the entries are not used again.
    if (!(e[3] & PENDING) || (e[3] & REMOVED)) {
      memmove(s_entries + confirmed * 3, e, 3);
      ++confirmed;
    }
  }
  if (bytes) {
    if (s_pending_dirty && persist_write_data(PENDING_KEY, pending, bytes) == bytes) ++s_writes;
  } else if (persist_exists(PENDING_KEY)) {
    persist_delete(PENDING_KEY);
    ++s_writes;
  }
  // Confirmed changes the phone has not sent a list for yet.
  if (s_confirmed_dirty) store_list(s_entries, confirmed);
}

bool favorites_object(uint16_t position, CatalogObject *object) {
  if (position >= s_count) return false;
  uint32_t ref = ref_at(entry((uint8_t)position));
  uint16_t id = favorites_ref_catalog(ref);
  uint8_t index;
  if (s_source.id != id &&
      !(catalog_find(id, &index) && catalog_open(index, &s_source))) {
    s_source.id = 0;
    return false;
  }
  // A reference to Favorites itself would recurse.
  return s_source.provider != CATALOG_FAVORITES && favorites_ref_index(ref) < s_source.count &&
         catalog_object(&s_source, favorites_ref_index(ref), object);
}

// Sends the oldest unconfirmed change, then the list request.
static void send_next(void) {
  DictionaryIterator *iterator;
  uint8_t data[4];
  uint8_t i = 0;
  while (i < s_count && !(entry(i)[3] & PENDING)) ++i;
  bool change = i < s_count && !s_awaiting;
  if (!change && !s_request_wanted) return;
  if (app_message_outbox_begin(&iterator) != APP_MSG_OK || !iterator) return;
  if (change) {
    memcpy(data, entry(i), 3);
    data[3] = !(entry(i)[3] & REMOVED);
    dict_write_data(iterator, MESSAGE_KEY_FAV_SET, data, sizeof(data));
  } else {
    dict_write_uint8(iterator, MESSAGE_KEY_FAV_REQUEST, 1);
  }
  if (app_message_outbox_send() != APP_MSG_OK) return;
  if (change) s_awaiting = true;
  else s_request_wanted = false;
}

FavoritesChange favorites_toggle(uint32_t ref) {
  uint16_t position;
  bool exists = favorites_find(ref, &position);
  uint8_t *e = exists ? entry((uint8_t)position) : NULL;
  bool shown = exists && !(e[3] & REMOVED);
  if (!shown && favorites_shown() >= FAVORITES_LIMIT) return FAVORITES_FULL;
  if (!(exists && (e[3] & PENDING)) && pending_count() >= FAVORITES_MAX_PENDING) {
    return FAVORITES_PHONE_NEEDED;
  }
  if (!exists) e = add_entry(ref, 0);
  if (!e) return FAVORITES_PHONE_NEEDED;
  e[3] = (uint8_t)(PENDING | (shown ? REMOVED : 0));
  s_pending_dirty = true;
  send_next();
  return shown ? FAVORITES_REMOVED : FAVORITES_ADDED;
}

void favorites_resend(void) {
  s_awaiting = false;
  send_next();
}

void favorites_request(void) {
  s_request_wanted = true;
  send_next();
}

void favorites_outbox_sent(void) {
  send_next();
}

void favorites_outbox_failed(void) {
  s_awaiting = false;
}

bool favorites_full_refused(void) {
  bool refused = s_full_refused;
  s_full_refused = false;
  return refused;
}

// The phone's list replaces the confirmed entries; the unconfirmed changes are applied again.
static __attribute__((noinline)) bool process_list(const uint8_t *data, uint16_t length) {
  uint8_t count = length ? data[0] : 0;
  if (!length || length < 1 + count * 3u) return false;
  if (count > FAVORITES_LIMIT) count = FAVORITES_LIMIT;
  uint8_t pending[FAVORITES_MAX_PENDING * 4];
  uint8_t bytes = 0;
  for (uint8_t i = 0; i < s_count; ++i) {
    if (entry(i)[3] & PENDING) {
      memcpy(pending + bytes, entry(i), 4);
      bytes += 4;
    }
  }
  store_list(data + 1, count);
  s_count = 0;
  for (uint8_t i = 0; i < count; ++i) add_entry(ref_at(data + 1 + i * 3), 0);
  for (uint8_t i = 0; i < bytes; i += 4) {
    apply_change(ref_at(pending + i), !(pending[i + 3] & REMOVED));
  }
  s_confirmed_dirty = false;
  return true;
}

static bool process_result(const uint8_t *data) {
  uint16_t position;
  uint8_t status = data[3];
  s_awaiting = false;
  if (!favorites_find(ref_at(data), &position) || !(entry((uint8_t)position)[3] & PENDING) ||
      status > 3) {
    return false;
  }
  uint8_t *e = entry((uint8_t)position);
  uint8_t wanted = !(e[3] & REMOVED);
  // A result for an earlier change of the same object while a later one waits: not this one's.
  // Status 2 and 3 (full, invalid reference) always end the change, also a removal.
  if (status <= 1 && status != wanted) return false;
  s_pending_dirty = s_confirmed_dirty = true;
  if (status == 1) {
    e[3] &= (uint8_t)~PENDING;
    return false;
  }
  s_full_refused = status == 2 && wanted;
  remove_entry((uint8_t)position);
  return true;
}

bool favorites_process(DictionaryIterator *iterator) {
  bool changed = false;
  Tuple *tuple = dict_find(iterator, MESSAGE_KEY_FAV_RESULT);
  if (tuple && tuple->type == TUPLE_BYTE_ARRAY && tuple->length == 4) {
    changed = process_result(tuple->value->data);
    send_next();
  }
  tuple = dict_find(iterator, MESSAGE_KEY_FAV_LIST);
  if (tuple && tuple->type == TUPLE_BYTE_ARRAY) {
    changed = process_list(tuple->value->data, tuple->length) || changed;
  }
  tuple = dict_find(iterator, MESSAGE_KEY_JS_READY);
  if (tuple && tuple->value->int32) favorites_resend();
  tuple = dict_find(iterator, MESSAGE_KEY_TEST_CAPTURE);
  if (tuple && (tuple->type == TUPLE_INT || tuple->type == TUPLE_UINT) &&
      tuple->length == sizeof(tuple->value->uint32) && tuple->value->uint32) {
    APP_LOG(APP_LOG_LEVEL_INFO, "TEST_FAVORITES %lu %lu %u", (unsigned long)tuple->value->uint32,
            (unsigned long)s_writes, (unsigned)favorites_shown());
  }
  return changed;
}
