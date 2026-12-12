/* The Favorites catalog (favorites.c, DESIGN §8.9) against a RAM persist store, a pack with a fixed
 * and a Solar System catalog, and a fake AppMessage outbox: references, toggling, the phone's
 * results and lists, what is written to persist storage and when, launch and exit, the limit,
 * and the objects read through their source catalog. Built for the limit of 50 (the 64 KB
 * platforms) and of 100. */
#include "../../src/c/catalog/favorites.h"
#include "../../src/c/services/persist_keys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIXED 0x0101
#define SOLAR 0x0202
#define FAVS 0x0303
#define LIST_KEY FAVORITES_LIST_KEY
#define PENDING_KEY FAVORITES_PENDING_KEY
#define KEYS 40

static int s_failures;

static void check(bool condition, const char *message) {
  if (!condition) {
    printf("FAIL: %s\n", message);
    ++s_failures;
  }
}

/* Persist storage. */
static struct { uint32_t key; size_t size; uint8_t data[256]; bool used; } s_store[KEYS];
static int s_store_writes;

static int find_key(uint32_t key) {
  for (int i = 0; i < KEYS; ++i) if (s_store[i].used && s_store[i].key == key) return i;
  return -1;
}
bool persist_exists(uint32_t key) { return find_key(key) >= 0; }
int persist_read_data(uint32_t key, void *buffer, const size_t size) {
  int i = find_key(key);
  if (i < 0) return -1;
  size_t count = s_store[i].size < size ? s_store[i].size : size;
  memcpy(buffer, s_store[i].data, count);
  return (int)count;
}
int32_t persist_read_int(uint32_t key) { (void)key; return 0; }
int persist_write_data(uint32_t key, const void *data, const size_t size) {
  if (size > 256) return -1;
  int i = find_key(key);
  for (int j = 0; i < 0 && j < KEYS; ++j) if (!s_store[j].used) i = j;
  if (i < 0) return -1;
  s_store[i].used = true;
  s_store[i].key = key;
  s_store[i].size = size;
  memcpy(s_store[i].data, data, size);
  ++s_store_writes;
  return (int)size;
}
status_t persist_write_int(uint32_t key, int32_t value) {
  return persist_write_data(key, &value, sizeof(value)) == (int)sizeof(value) ? 4 : -1;
}
status_t persist_delete(uint32_t key) {
  int i = find_key(key);
  if (i >= 0) {
    s_store[i].used = false;
    ++s_store_writes;
  }
  return 0;
}
static int stored_size(uint32_t key) {
  int i = find_key(key);
  return i < 0 ? -1 : (int)s_store[i].size;
}
static void store_refs(uint32_t key, const uint32_t *refs, int count) {
  uint8_t bytes[256];
  for (int i = 0; i < count; ++i) {
    bytes[i * 3] = (uint8_t)refs[i];
    bytes[i * 3 + 1] = (uint8_t)(refs[i] >> 8);
    bytes[i * 3 + 2] = (uint8_t)(refs[i] >> 16);
  }
  persist_write_data(key, bytes, count * 3u);
}

/* The AppMessage fake: an inbox message and the outbox. */
struct DictionaryIterator {
  Tuple tuples[2];
  TupleValue values[2];
  int count;
};
typedef struct { uint32_t key; uint32_t ref; uint8_t state; } Sent;
static Sent s_sent[64];
static int s_sent_count;
static bool s_connected, s_outbox_busy;
static DictionaryIterator s_outbox;

Tuple *dict_find(const DictionaryIterator *iterator, uint32_t key) {
  for (int i = 0; i < iterator->count; ++i) {
    if (iterator->tuples[i].key == key) return (Tuple *)&iterator->tuples[i];
  }
  return NULL;
}
int dict_write_data(DictionaryIterator *iterator, uint32_t key, const uint8_t *data,
                    uint16_t length) {
  Tuple *t = &iterator->tuples[iterator->count];
  t->key = key;
  t->type = TUPLE_BYTE_ARRAY;
  t->length = length;
  t->value = &iterator->values[iterator->count++];
  memcpy(t->value->data, data, length);
  return 0;
}
int dict_write_uint8(DictionaryIterator *iterator, uint32_t key, uint8_t value) {
  uint8_t data[1] = {value};
  dict_write_data(iterator, key, data, 1);
  iterator->tuples[iterator->count - 1].type = TUPLE_UINT;
  return 0;
}
AppMessageResult app_message_outbox_begin(DictionaryIterator **iterator) {
  if (s_outbox_busy) return APP_MSG_BUSY;
  memset(&s_outbox, 0, sizeof(s_outbox));
  *iterator = &s_outbox;
  return APP_MSG_OK;
}
AppMessageResult app_message_outbox_send(void) {
  if (!s_connected) return APP_MSG_BUSY;
  Sent *sent = &s_sent[s_sent_count++];
  const Tuple *set = dict_find(&s_outbox, MESSAGE_KEY_FAV_SET);
  sent->key = set ? MESSAGE_KEY_FAV_SET : MESSAGE_KEY_FAV_REQUEST;
  if (set) {
    const uint8_t *d = set->value->data;
    sent->ref = (uint32_t)d[0] | ((uint32_t)d[1] << 8) | ((uint32_t)d[2] << 16);
    sent->state = d[3];
  }
  s_outbox_busy = true;
  return APP_MSG_OK;
}
// The phone received the message: the outbox is free again.
static void delivered(void) {
  s_outbox_busy = false;
  favorites_outbox_sent();
}

/* The resource pack: a fixed catalog (3 objects), the Solar System (5) and Favorites. */
static uint8_t s_pack[1500];
static size_t s_pack_size;
ResHandle resource_get_handle(uint32_t id) { (void)id; return s_pack; }
size_t resource_size(ResHandle handle) { (void)handle; return s_pack_size; }
size_t resource_load_byte_range(ResHandle handle, uint32_t start, uint8_t *buffer, size_t count) {
  (void)handle;
  memcpy(buffer, s_pack + start, count);
  return count;
}
static void put16(uint8_t *p, uint16_t v) { p[0] = v & 0xFF; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFF); put16(p + 2, v >> 16); }

// A blob: 20 B header, records, strings. Strings are "<title>\0<short>\0<id>\0<name>\0...".
static size_t make_blob(uint8_t *b, uint8_t provider, uint16_t count, const char *title) {
  uint16_t record_size = provider == 0 ? 20 : provider == 1 ? 16 : 0;
  uint8_t strings[400] = {0};
  uint16_t at = 1, title_at = at, short_at;
  memset(b, 0, 20);
  at += sprintf((char *)strings + at, "%s", title) + 1;
  short_at = at;
  at += sprintf((char *)strings + at, "Short") + 1;
  uint32_t records = 20, strings_at = records + (uint32_t)count * record_size;
  for (uint16_t i = 0; i < count; ++i) {
    uint8_t *r = b + records + i * record_size;
    uint16_t id = at;
    at += sprintf((char *)strings + at, "%c%u", provider ? 'S' : 'F', i) + 1;
    uint16_t name = at;
    at += sprintf((char *)strings + at, "Object %c%u", provider ? 'S' : 'F', i) + 1;
    if (provider == 0) {
      put32(r, (uint32_t)(i * 3600000)); put32(r + 4, (uint32_t)(int32_t)(-(int)i * 360000));
      put16(r + 12, (uint16_t)(500 + i));
      r[14] = i == 2 ? 3 : 7;              // type 7 is hidden by the catalog's mask
      r[15] = i == 2 ? 1 : 0;              // record flag: type hidden (object 2 only)
      put16(r + 16, id); put16(r + 18, name);
    } else {
      r[0] = 2; r[1] = (uint8_t)i; put16(r + 2, id); put16(r + 4, name);
      r[6] = i == 4 ? 3 : 10;              // planet (10) is hidden by the mask, type 3 is not
    }
  }
  put16(b, count); put16(b + 2, record_size); put32(b + 4, records); put32(b + 8, strings_at);
  put16(b + 12, title_at); put16(b + 14, short_at);
  put16(b + 16, 0x0480);                   // hidden types: 7 and 10
  memcpy(b + strings_at, strings, at);
  return strings_at + at;
}

static void install_pack(void) {
  static const struct { uint8_t provider; uint16_t count, id; uint8_t flags; const char *title; }
  catalogs[3] = {{0, 3, FIXED, 0, "Fixed"}, {1, 5, SOLAR, 0, "Solar"}, {3, 0, FAVS, 1, "Favorites"}};
  memcpy(s_pack, "ASCP", 4);
  s_pack[4] = 3; s_pack[5] = 3;
  size_t at = 8 + 3 * 12;
  for (int i = 0; i < 3; ++i) {
    size_t length = make_blob(s_pack + at, catalogs[i].provider, catalogs[i].count,
                              catalogs[i].title);
    put32(s_pack + 8 + i * 12, (uint32_t)at); put32(s_pack + 12 + i * 12, (uint32_t)length);
    s_pack[16 + i * 12] = catalogs[i].provider; s_pack[17 + i * 12] = catalogs[i].flags;
    put16(s_pack + 18 + i * 12, catalogs[i].id);
    at += length;
  }
  s_pack_size = at;
}

/* Test helpers. */
static uint32_t ref(uint16_t index) { return favorites_make_ref(FIXED, index); }

// A new process: empty or kept persist storage, the stored values read at launch.
static void launch(bool keep_store) {
  if (!keep_store) memset(s_store, 0, sizeof(s_store));
  s_sent_count = 0;
  s_connected = true;
  s_outbox_busy = false;
  favorites_outbox_failed();
  favorites_init();
}

static void send_message(DictionaryIterator *message) {
  favorites_process(message);
}

static bool result(uint32_t r, uint8_t status) {
  DictionaryIterator message;
  uint8_t data[4] = {(uint8_t)r, (uint8_t)(r >> 8), (uint8_t)(r >> 16), status};
  memset(&message, 0, sizeof(message));
  dict_write_data(&message, MESSAGE_KEY_FAV_RESULT, data, 4);
  bool changed = favorites_process(&message);
  return changed;
}

static bool list(const uint32_t *refs, int count) {
  DictionaryIterator message;
  uint8_t data[512];
  data[0] = (uint8_t)count;
  for (int i = 0; i < count; ++i) {
    data[1 + i * 3] = (uint8_t)refs[i];
    data[2 + i * 3] = (uint8_t)(refs[i] >> 8);
    data[3 + i * 3] = (uint8_t)(refs[i] >> 16);
  }
  memset(&message, 0, sizeof(message));
  dict_write_data(&message, MESSAGE_KEY_FAV_LIST, data, (uint16_t)(1 + count * 3));
  return favorites_process(&message);
}

static uint32_t writes(void) { return favorites_writes(); }

// The phone confirms the last message (as the real phone does) and the outbox frees.
static void answer(uint8_t status) {
  const Sent *sent = &s_sent[s_sent_count - 1];
  delivered();
  result(sent->ref, status);
}

static bool entry_is(uint16_t position, uint32_t r, bool removed) {
  uint16_t found;
  return favorites_find(r, &found) && found == position && favorites_removed(position) == removed;
}

static uint32_t distinct(int i) {  // distinct references for limit tests
  return favorites_make_ref((uint16_t)(0x1000 + i / 400), (uint16_t)(i % 400));
}

static void test_references(void) {
  uint32_t r = favorites_make_ref(0x7FFF, 511);
  check(r == 0xFFFFFFu, "largest reference is 24 bits");
  check(favorites_ref_catalog(r) == 0x7FFF && favorites_ref_index(r) == 511, "decode largest");
  r = favorites_make_ref(0x26C5, 109);
  check(favorites_ref_catalog(r) == 0x26C5 && favorites_ref_index(r) == 109, "round trip");
  check((r & 0xFF) == 0xC5 && ((r >> 8) & 0xFF) == (0x26 | ((109 & 1) << 7)) &&
        (r >> 16) == (109 >> 1), "bits: catalog 0-14, index 15-23");
  check(favorites_can_reference(1, 0) && favorites_can_reference(0x7FFF, 511) &&
        !favorites_can_reference(0, 0) && !favorites_can_reference(0x8000, 0) &&
        !favorites_can_reference(0x8001, 5) && !favorites_can_reference(1, 512),
        "which objects can be referenced");
}

static void test_toggle(void) {
  launch(false);
  check(favorites_count() == 0 && favorites_shown() == 0, "starts empty");
  check(favorites_toggle(ref(0)) == FAVORITES_ADDED, "add");
  check(favorites_shown() == 1 && s_sent_count == 1 && s_sent[0].key == MESSAGE_KEY_FAV_SET &&
        s_sent[0].ref == ref(0) && s_sent[0].state == 1, "add sends FAV_SET [ref, 1]");
  check(favorites_toggle(ref(1)) == FAVORITES_ADDED && s_sent_count == 1,
        "one change is sent at a time");
  answer(1);
  check(s_sent_count == 2 && s_sent[1].ref == ref(1) && s_sent[1].state == 1,
        "the next change follows the result");
  check(favorites_toggle(ref(0)) == FAVORITES_REMOVED, "toggle again removes");
  check(favorites_shown() == 1 && favorites_count() == 2 && favorites_removed(0) &&
        !favorites_removed(1), "a removed favorite stays as an entry");
  answer(1);  // result for ref(1)
  check(s_sent_count == 3 && s_sent[2].ref == ref(0) && s_sent[2].state == 0,
        "removal sent (FAV_SET state 0)");
  answer(0);
  check(entry_is(0, ref(0), true), "confirmed removal stays until a list reflects it");
  check(favorites_toggle(ref(0)) == FAVORITES_ADDED && !favorites_removed(0),
        "adding it again");

  // Not connected: nothing is sent, the changes are kept for later.
  launch(false);
  s_connected = false;
  check(favorites_toggle(ref(5)) == FAVORITES_ADDED && s_sent_count == 0, "no phone, no message");
  s_connected = true;
  favorites_resend();
  check(s_sent_count == 1 && s_sent[0].ref == ref(5), "resent when the phone is back");

  // 16 distinct changes; the 17th needs the phone.
  launch(false);
  s_connected = false;
  for (int i = 0; i < FAVORITES_MAX_PENDING; ++i) {
    check(favorites_toggle(ref(i)) == FAVORITES_ADDED, "16 changes");
  }
  check(favorites_toggle(ref(100)) == FAVORITES_PHONE_NEEDED && favorites_shown() == 16,
        "17th distinct change: phone needed, no change");
  check(favorites_toggle(ref(3)) == FAVORITES_REMOVED, "a pending object can change again");
  s_connected = true;
  favorites_resend();
  for (int i = 0; i < FAVORITES_MAX_PENDING; ++i) answer(i == 3 ? 0 : 1);
  bool requested = false;
  for (int i = 0; i < s_sent_count; ++i) requested |= s_sent[i].key == MESSAGE_KEY_FAV_REQUEST;
  check(requested, "12 or more confirmed changes ask for the list");
  check(favorites_toggle(ref(100)) == FAVORITES_PHONE_NEEDED,
        "confirmed changes still count until a list reflects them");
  check(list(NULL, 0) && favorites_toggle(ref(100)) == FAVORITES_ADDED, "a list frees them");

  // The list at the limit.
  launch(false);
  uint32_t refs[FAVORITES_LIMIT + 10];
  for (int i = 0; i < FAVORITES_LIMIT + 10; ++i) refs[i] = distinct(i);
  list(refs, FAVORITES_LIMIT + 10);
  check(favorites_count() == FAVORITES_LIMIT && favorites_shown() == FAVORITES_LIMIT,
        "a longer list is cut to the limit");
  check(favorites_toggle(ref(1)) == FAVORITES_FULL && favorites_count() == FAVORITES_LIMIT &&
        s_sent_count == 0, "adding at the limit: full, nothing changes or is sent");
  check(favorites_toggle(distinct(0)) == FAVORITES_REMOVED, "removing at the limit works");
  answer(0);
  check(favorites_toggle(ref(1)) == FAVORITES_ADDED && favorites_count() == FAVORITES_LIMIT + 1,
        "then there is room again");
  // The slack: removals that no list reflects yet keep their entries.
  launch(false);
  list(refs, FAVORITES_LIMIT);
  for (int i = 1; i < FAVORITES_MAX_PENDING; ++i) favorites_toggle(distinct(i));
  check(favorites_toggle(ref(1)) == FAVORITES_ADDED && favorites_count() == FAVORITES_LIMIT + 1 &&
        favorites_shown() == FAVORITES_LIMIT - 14, "15 removals and an add");
  check(favorites_toggle(ref(2)) == FAVORITES_PHONE_NEEDED, "16 changes at most");
}

static void test_results(void) {
  launch(false);
  favorites_toggle(ref(0));
  check(!result(ref(0), 1) && entry_is(0, ref(0), false) && favorites_shown() == 1,
        "status 1: a favorite, kept");
  check(!result(ref(0), 1), "the same result again changes nothing");
  check(!result(ref(9), 1) && !result(ref(0), 4), "unknown reference and status are ignored");

  launch(false);
  favorites_toggle(ref(0));
  check(result(ref(0), 2) && favorites_count() == 0 && favorites_full_refused() &&
        !favorites_full_refused(), "status 2: not added, 'full' reported once");
  favorites_toggle(ref(0));
  check(result(ref(0), 3) && favorites_count() == 0 && !favorites_full_refused(),
        "status 3: invalid reference, dropped, no 'full'");

  uint32_t one[1] = {ref(1)};
  launch(false);
  list(one, 1);
  favorites_toggle(ref(1));
  check(!result(ref(1), 0) && entry_is(0, ref(1), true), "status 0 for a removal");
  launch(false);
  list(one, 1);
  favorites_toggle(ref(1));
  check(result(ref(1), 3) && favorites_count() == 0 && !favorites_full_refused(),
        "status 3 ends a removal and drops the reference");
  launch(false);
  list(one, 1);
  favorites_toggle(ref(1));
  check(result(ref(1), 2) && favorites_count() == 0 && !favorites_full_refused(),
        "status 2 ends a removal too");

  // A stale result: add, remove again while the add is in flight.
  launch(false);
  favorites_toggle(ref(0));
  favorites_toggle(ref(0));
  check(entry_is(0, ref(0), true) && s_sent_count == 1, "removed while the add is in flight");
  delivered();
  check(!result(ref(0), 1) && s_sent_count == 2 && s_sent[1].ref == ref(0) &&
        s_sent[1].state == 0, "the add's result is stale: the removal is sent");
  check(!result(ref(0), 0) && entry_is(0, ref(0), true), "and its own result applies");
  // A removal answered with 1 (the phone still lists it) is stale too, never applied.
  launch(false);
  list(one, 1);
  favorites_toggle(ref(1));
  check(!result(ref(1), 1) && entry_is(0, ref(1), true), "a result for another state is ignored");
}

static void test_list(void) {
  uint32_t abc[3] = {ref(0), ref(1), ref(2)};
  launch(false);
  uint32_t before = writes();
  check(list(abc, 3) && favorites_count() == 3 && favorites_shown() == 3, "list replaces");
  check(writes() == before + 1 && stored_size(LIST_KEY) == 9, "one write of key 14");
  check(list(abc, 3) && writes() == before + 1, "the same list writes nothing");
  uint32_t cba[3] = {ref(2), ref(1), ref(0)};
  list(cba, 3);
  check(writes() == before + 2, "a different order is a different list");
  check(entry_is(0, ref(2), false) && entry_is(2, ref(0), false), "RAM follows the list order");

  // Unconfirmed changes survive a list; confirmed ones are in it.
  launch(false);
  list(abc, 3);
  s_connected = false;
  favorites_toggle(ref(7));    // add, not sent
  favorites_toggle(ref(1));    // remove, not sent
  s_connected = true;
  uint32_t abe[4] = {ref(0), ref(1), ref(2), ref(8)};
  check(list(abe, 4), "list with unconfirmed changes");
  check(favorites_count() == 5 && entry_is(1, ref(1), true) && entry_is(4, ref(7), false) &&
        favorites_shown() == 4, "unconfirmed add and removal re-applied on the new list");
  s_connected = true;
  favorites_resend();
  check(s_sent_count == 1 && s_sent[0].ref == ref(1) && s_sent[0].state == 0, "and still sent");
  answer(0);
  check(s_sent_count == 2 && s_sent[1].ref == ref(7) && s_sent[1].state == 1, "in entry order");
  answer(1);
  check(entry_is(1, ref(1), true) && entry_is(4, ref(7), false), "confirmed: still changes");
  uint32_t after = writes();
  uint32_t abg[3] = {ref(0), ref(2), ref(7)};
  list(abg, 3);
  check(favorites_count() == 3 && favorites_shown() == 3 && !favorites_removed(1) &&
        writes() == after + 1, "a list that reflects them replaces them");
  // An unconfirmed removal of an object the new list lacks needs nothing.
  s_connected = false;
  favorites_toggle(ref(0));
  s_connected = true;
  list(abe + 1, 3);
  check(favorites_count() == 3 && favorites_shown() == 3, "removal of an absent object is dropped");
  check(!list(abe, 0) || favorites_count() == 0, "count 0 list");
  DictionaryIterator bad;
  uint8_t data[2] = {5, 1};
  memset(&bad, 0, sizeof(bad));
  dict_write_data(&bad, MESSAGE_KEY_FAV_LIST, data, 2);
  check(!favorites_process(&bad), "a list shorter than its count is ignored");
}

static void test_writes(void) {
  launch(false);
  uint32_t start = writes();
  s_store_writes = 0;
  for (int i = 0; i < 5; ++i) {
    favorites_toggle(ref(i));
    answer(1);
  }
  favorites_toggle(ref(0));
  answer(0);
  check(writes() == start && s_store_writes == 0, "adds with results write nothing");
  uint32_t refs[2] = {ref(1), ref(2)};
  list(refs, 2);
  check(writes() == start + 1, "FAV_LIST writes once");
  list(refs, 2);
  check(writes() == start + 1, "the same FAV_LIST writes nothing");
  check(stored_size(PENDING_KEY) < 0, "key 16 is not written while running");

  // Exit: changes no list reflects (here ref 3 and 4 are not in the list: re-applied?). The list
  // above dropped confirmed changes, so add two more.
  launch(false);
  list(refs, 2);
  favorites_toggle(ref(5));
  answer(1);
  favorites_toggle(ref(1));
  s_connected = false;
  favorites_toggle(ref(6));
  uint32_t before = writes();
  favorites_deinit();
  check(writes() == before + 1 && stored_size(PENDING_KEY) == 12, "exit writes key 16 once");
  check(stored_size(LIST_KEY) == 6, "and not the list");
  // The same changes at the next exit: nothing differs.
  launch(true);
  s_connected = false;
  before = writes();
  check(favorites_shown() == 3 && favorites_count() == 4, "launch: list plus key 16");
  favorites_deinit();
  check(writes() == before && stored_size(PENDING_KEY) == 12, "same changes: nothing written");
  // They are sent again, then reflected by a list: exit deletes key 16.
  launch(true);
  favorites_resend();
  check(s_sent_count == 1 && s_sent[0].ref == ref(1), "launch: changes re-sent");
  answer(0);
  answer(1);
  answer(1);
  uint32_t now[2] = {ref(2), ref(5)};
  list(now, 2);
  s_connected = false;
  before = writes();
  favorites_deinit();
  check(writes() == before + 1 && stored_size(PENDING_KEY) < 0, "no changes: key 16 deleted");
  launch(true);
  before = writes();
  favorites_deinit();
  check(writes() == before && stored_size(PENDING_KEY) < 0, "no changes, no key 16: nothing");
  // An unchanged list received at a later launch is not written either.
  launch(true);
  before = writes();
  list(now, 2);
  check(writes() == before, "the stored list is the cache");
}

static void test_launch(void) {
  uint32_t stored[3] = {ref(0), ref(1), ref(2)};
  uint32_t changes[2] = {ref(5), ref(1)};
  launch(false);
  store_refs(LIST_KEY, stored, 3);
  // [ref(3) bytes, state]: add 5, remove 1
  uint8_t bytes[8] = {0};
  for (int i = 0; i < 2; ++i) {
    bytes[i * 4] = (uint8_t)changes[i];
    bytes[i * 4 + 1] = (uint8_t)(changes[i] >> 8);
    bytes[i * 4 + 2] = (uint8_t)(changes[i] >> 16);
  }
  bytes[3] = 1;
  bytes[7] = 0;
  persist_write_data(PENDING_KEY, bytes, 8);
  s_store_writes = 0;
  launch(true);
  check(favorites_count() == 4 && favorites_shown() == 3, "stored list + changes");
  check(entry_is(0, ref(0), false) && entry_is(1, ref(1), true) && entry_is(3, ref(5), false),
        "changes applied to the list");
  favorites_resend();
  check(s_sent_count == 1 && s_sent[0].ref == ref(1) && s_sent[0].state == 0, "oldest first");
  answer(0);
  check(s_sent_count == 2 && s_sent[1].ref == ref(5) && s_sent[1].state == 1, "then the next");
  answer(1);
  favorites_request();
  check(s_sent_count == 3 && s_sent[2].key == MESSAGE_KEY_FAV_REQUEST, "then the list request");
  check(s_store_writes == 0, "launch and results write nothing");
  // Invalid stored changes (state 2, catalog 0) are ignored.
  bytes[3] = 2;
  bytes[4] = bytes[5] = bytes[6] = 0;
  persist_write_data(PENDING_KEY, bytes, 8);
  launch(true);
  check(favorites_count() == 3, "invalid changes ignored");
  // No stored list, no changes.
  launch(false);
  check(favorites_count() == 0, "nothing stored");
}

static void test_limit_keys(void) {
  launch(false);
  uint32_t refs[FAVORITES_LIMIT];
  for (int i = 0; i < FAVORITES_LIMIT; ++i) refs[i] = distinct(i);
  list(refs, FAVORITES_LIMIT);
  check(stored_size(LIST_KEY) == 150, "key 14 holds the first 50");
#if FAVORITES_LIMIT == 100
  check(stored_size(LIST_KEY + 1) == 150, "key 15 holds refs 51 to 100");
  uint32_t before = writes();
  list(refs, FAVORITES_LIMIT);
  check(writes() == before, "100 unchanged: nothing written");
  list(refs, 60);
  check(stored_size(LIST_KEY + 1) == 30, "key 15 holds the rest");
  launch(true);
  check(favorites_count() == 60 && entry_is(59, refs[59], false), "launch reads both keys");
  list(refs, 10);
  check(stored_size(LIST_KEY + 1) < 0 && stored_size(LIST_KEY) == 30, "key 15 deleted");
  launch(false);
  persist_write_data(LIST_KEY + 1, refs, 30);  // key 15 without a full key 14 is not used
  persist_write_data(LIST_KEY, refs, 30);
  launch(true);
  check(favorites_count() == 10, "key 15 only continues a full key 14");
#else
  check(stored_size(LIST_KEY + 1) < 0, "no key 15 with a limit of 50");
  list(refs, 5);
  check(stored_size(LIST_KEY) == 15, "shorter list");
  launch(true);
  check(favorites_count() == 5, "launch reads it");
#endif
  // The list is cut at the limit also when the phone sends more.
  uint32_t many[FAVORITES_LIMIT + 20];
  for (int i = 0; i < FAVORITES_LIMIT + 20; ++i) many[i] = distinct(i);
  launch(false);
  list(many, FAVORITES_LIMIT + 20);
  check(favorites_count() == FAVORITES_LIMIT, "cut to the limit");
}

static void test_objects(void) {
  CatalogObject object;
  launch(false);
  uint32_t refs[6] = {ref(0), ref(2), favorites_make_ref(SOLAR, 1), favorites_make_ref(SOLAR, 4),
                      favorites_make_ref(FAVS, 0), favorites_make_ref(0x0999, 0)};
  list(refs, 6);
  check(favorites_object(0, &object) && object.provider == 0 && object.source_id == FIXED &&
        object.source_index == 0 && strcmp(object.id, "F0") == 0 &&
        strcmp(object.name, "Object F0") == 0 && object.type == 7 && object.type_hidden &&
        object.magnitude_known, "fixed object; type hidden by the source catalog's mask");
  check(favorites_object(1, &object) && object.source_index == 2 && object.type == 3 &&
        object.type_hidden, "type hidden by the record's flag");
  check(favorites_object(2, &object) && object.provider == 1 && object.source_id == SOLAR &&
        object.source_index == 1 && object.body_index == 1 && object.type == 10 &&
        object.type_hidden && strcmp(object.id, "S1") == 0, "Solar System object");
  check(favorites_object(3, &object) && object.type == 3 && !object.type_hidden,
        "visible type of a Solar System object");
  check(!favorites_object(4, &object), "a reference to Favorites itself is refused");
  check(!favorites_object(5, &object), "unknown catalog");
  check(!favorites_object(6, &object), "position beyond the list");
  uint32_t out[1] = {favorites_make_ref(FIXED, 3)};
  list(out, 1);
  check(!favorites_object(0, &object), "index beyond the source catalog");

  // Through the Favorites catalog itself.
  uint8_t index;
  Catalog catalog;
  list(refs, 4);
  check(catalog_find(FAVS, &index) && catalog_open(index, &catalog) &&
        catalog.provider == CATALOG_FAVORITES && catalog.count == 4 && catalog.record_size == 0,
        "Favorites opens with the list's count");
  check(catalog_object(&catalog, 2, &object) && object.provider == 1 &&
        object.source_id == SOLAR && strcmp(object.name, "Object S1") == 0 && object.type_hidden,
        "catalog_object reads through the source");
  list(refs, 0);
  check(catalog_open(index, &catalog) && catalog.count == 0, "empty Favorites opens");
}

int main(void) {
  install_pack();
  check(catalog_init(), "catalog_init");
  test_references();
  test_toggle();
  test_results();
  test_list();
  test_writes();
  test_launch();
  test_limit_keys();
  test_objects();
  (void)send_message;
  if (s_failures) {
    printf("%d favorites check(s) failed\n", s_failures);
    return 1;
  }
  printf("Favorites tests passed (limit %d)\n", FAVORITES_LIMIT);
  return 0;
}
