#include "favorites.h"

#include "../services/persist_keys.h"

#include <string.h>

#define LIST_KEY FAVORITES_LIST_KEY
#define PENDING_KEY FAVORITES_PENDING_KEY
// One persist value holds at most 256 B; 50 references of 3 B fit one key.
#define REFS_PER_KEY 50u
#define LIST_KEYS (FAVORITES_LIMIT / REFS_PER_KEY)
#define MAX_ENTRIES (FAVORITES_LIMIT + FAVORITES_SLACK)
#define FNV_BASIS 2166136261u
// Entry flags: the entry was changed on the watch and no stored phone list reflects it yet; the
// entry is a removed favorite; the phone confirmed the change (it is not sent again this session).
#define CHANGED 0x01
#define REMOVED 0x02
#define SENT 0x04

/* Entries of 4 bytes: the reference (3 bytes, little-endian) and the flags. */
static uint8_t s_entries[MAX_ENTRIES * 4];
static uint8_t s_count;
// The oldest unconfirmed change was sent and its result is awaited (stop and wait).
static bool s_awaiting;
static bool s_request_wanted;
static bool s_full_refused;
static uint32_t s_writes;
// What keys 14/15 (the list) and 16 (the changes) hold: FNV-1a checksum and length, so that a
// value is written only when it differs, with no read-back buffer on the 2 KB stack. A count of
// 0xFF after a failed write never matches.
static uint32_t s_list_hash, s_changes_hash;
static uint8_t s_list_count, s_changes_bytes;
// The changes as [ref(3), state(1)] x n, for key 16 and while a received list replaces the entries.
static uint8_t s_changes[FAVORITES_MAX_PENDING * 4];
// The source catalog of the last object read; built-in catalogs do not change while running.
static Catalog s_source;

static uint8_t *entry(uint8_t position) { return s_entries + position * 4; }

static uint32_t ref_at(const uint8_t *e) {
  return (uint32_t)e[0] | ((uint32_t)e[1] << 8) | ((uint32_t)e[2] << 16);
}

static uint32_t fnv(const uint8_t *data, uint16_t length) {
  uint32_t hash = FNV_BASIS;
  while (length--) hash = (hash ^ *data++) * 16777619u;
  return hash;
}

uint32_t favorites_writes(void) {
  return s_writes;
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

static uint8_t changed_count(void) {
  uint8_t count = 0;
  for (uint8_t i = 0; i < s_count; ++i) count += entry(i)[3] & CHANGED;
  return count;
}

// Applies a change to the list, not sent yet: the state is 1 to add or 0 to remove.
static void apply_change(uint32_t ref, uint8_t state) {
  uint16_t position;
  uint8_t *e = favorites_find(ref, &position) ? entry((uint8_t)position) :
               state ? add_entry(ref, 0) : NULL;
  if (e) e[3] = (uint8_t)(CHANGED | (state ? 0 : REMOVED));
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
  s_list_count = s_count;
  s_list_hash = fnv(s_entries, s_count * 3u);
  // Spread the 3-byte references to entries, from the end.
  for (int i = s_count - 1; i >= 0; --i) {
    memmove(entry((uint8_t)i), s_entries + i * 3, 3);
    entry((uint8_t)i)[3] = 0;
  }
  int read = persist_exists(PENDING_KEY) ?
             persist_read_data(PENDING_KEY, s_changes, sizeof(s_changes)) : 0;
  s_changes_bytes = read > 0 ? (uint8_t)read : 0;
  s_changes_hash = fnv(s_changes, s_changes_bytes);
  for (int i = 0; i + 4 <= read; i += 4) {
    uint32_t ref = ref_at(s_changes + i);
    if (favorites_ref_catalog(ref) && s_changes[i + 3] <= 1) apply_change(ref, s_changes[i + 3]);
  }
}

// Stores the list in keys 14 and 15 if it differs from what they hold (DESIGN §10.3).
static void store_list(const uint8_t *data, uint8_t count) {
  uint32_t hash = fnv(data, count * 3u);
  if (hash == s_list_hash && count == s_list_count) return;
  bool ok = true;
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
    } else {
      bool written = persist_write_data(key, data + offset, bytes) == (int)bytes;
      ok = ok && written;
      s_writes += written;
    }
  }
  s_list_hash = hash;
  s_list_count = ok ? count : 0xFF;
}

/* Exit: the changes no stored list reflects yet (confirmed by the phone or not) go to key 16, if
 * they differ from it. The list (keys 14 and 15) is written only from a received list. */
void favorites_deinit(void) {
  uint8_t bytes = 0;
  for (uint8_t i = 0; i < s_count; ++i) {
    const uint8_t *e = entry(i);
    if (e[3] & CHANGED) {
      memcpy(s_changes + bytes, e, 3);
      s_changes[bytes + 3] = !(e[3] & REMOVED);
      bytes += 4;
    }
  }
  if (bytes) {
    if ((bytes != s_changes_bytes || fnv(s_changes, bytes) != s_changes_hash) &&
        persist_write_data(PENDING_KEY, s_changes, bytes) == bytes) {
      ++s_writes;
    }
  } else if (persist_exists(PENDING_KEY)) {
    persist_delete(PENDING_KEY);
    ++s_writes;
  }
}

bool favorites_object(uint16_t position, CatalogObject *object) {
  return position < s_count && favorites_reference_object(ref_at(entry((uint8_t)position)), object);
}

bool favorites_reference_object(uint32_t ref, CatalogObject *object) {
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

// Sends the oldest change the phone has not confirmed, then the list request.
static void send_next(void) {
  DictionaryIterator *iterator;
  uint8_t data[4];
  uint8_t i = 0;
  while (i < s_count && (entry(i)[3] & (CHANGED | SENT)) != CHANGED) ++i;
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
  if (!(exists && (e[3] & CHANGED)) && changed_count() >= FAVORITES_MAX_PENDING) {
    return FAVORITES_PHONE_NEEDED;
  }
  if (!exists) e = add_entry(ref, 0);
  if (!e) return FAVORITES_PHONE_NEEDED;
  e[3] = (uint8_t)(CHANGED | (shown ? REMOVED : 0));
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

/* The phone's list replaces the entries. The changes it cannot reflect yet (not confirmed by the
 * phone) are applied again; a confirmed one is in the list, which follows its FAV_RESULT. */
static bool process_list(const uint8_t *data, uint16_t length) {
  uint8_t count = length ? data[0] : 0;
  if (!length || length < 1 + count * 3u) return false;
  if (count > FAVORITES_LIMIT) count = FAVORITES_LIMIT;
  uint8_t bytes = 0;
  for (uint8_t i = 0; i < s_count; ++i) {
    if ((entry(i)[3] & (CHANGED | SENT)) == CHANGED) {
      memcpy(s_changes + bytes, entry(i), 4);
      bytes += 4;
    }
  }
  store_list(data + 1, count);
  s_count = 0;
  for (uint8_t i = 0; i < count; ++i) add_entry(ref_at(data + 1 + i * 3), 0);
  for (uint8_t i = 0; i < bytes; i += 4) {
    apply_change(ref_at(s_changes + i), !(s_changes[i + 3] & REMOVED));
  }
  return true;
}

static bool process_result(const uint8_t *data) {
  uint16_t position;
  uint8_t status = data[3];
  s_awaiting = false;
  if (!favorites_find(ref_at(data), &position) || !(entry((uint8_t)position)[3] & CHANGED) ||
      status > 3) {
    return false;
  }
  uint8_t *e = entry((uint8_t)position);
  uint8_t wanted = !(e[3] & REMOVED);
  // A result for an earlier change of the same object while a later one waits: not this one's.
  // Status 2 and 3 (full, invalid reference) always end the change, also a removal.
  if (status <= 1 && status != wanted) return false;
  if (status <= 1) {
    // Kept as a change (for key 16) until a received list reflects it. When confirmed changes
    // pile up, ask for the list so they fold into keys 14/15 (one write) before the change
    // limit refuses an add.
    e[3] |= SENT;
    if (changed_count() >= FAVORITES_MAX_PENDING - 4) s_request_wanted = true;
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
  return changed;
}
