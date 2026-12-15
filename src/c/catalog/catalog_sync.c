#include "catalog_sync.h"

#include "../logging.h"
#include "catalog.h"
#include "../util/bytes.h"
#include "../util/timer.h"

// Silence from the phone for this long ends the transfer.
#define STEP_TIMEOUT_MS 5000

#if defined(CATALOG_PHONE)

// Message payloads, little-endian as on the wire (DESIGN §10.2).
typedef struct __attribute__((packed)) { uint16_t id; uint8_t mask; } Request;
typedef struct __attribute__((packed)) {
  uint16_t id;
  uint8_t blob;
  uint32_t length;
  uint32_t checksum;
} Begin;
typedef struct __attribute__((packed)) {
  uint16_t id;
  uint8_t blob;
  uint8_t status;  // 0, or why the phone gives up
  uint16_t chunks;
} End;
typedef struct __attribute__((packed)) {
  uint8_t status;
  uint16_t id;
  uint8_t blob;
  uint16_t next;  // the chunk expected next
} Ack;

static struct {
  CatalogSyncDone done;
  void (*directory_changed)(void);
  AppTimer *timer;
  uint16_t id;  // 0 when idle
  uint8_t mask;  // blobs still to come
  uint8_t blob;  // blob being written
} s;

static bool send(uint32_t key, const void *data, uint8_t length) {
  DictionaryIterator *iterator = NULL;
  return app_message_outbox_begin(&iterator) == APP_MSG_OK && iterator &&
         dict_write_data(iterator, key, data, length) == DICT_OK &&
         app_message_outbox_send() == APP_MSG_OK;
}

// The phone repeats a message we do not answer, so a reply that cannot be sent is dropped.
static void ack(CatalogStatus status, uint16_t id, uint8_t blob, uint16_t next) {
  const Ack reply = {status, id, blob, next};
  send(MESSAGE_KEY_CAT_ACK, &reply, sizeof(reply));
}

static void stop(void) {
  cancel_timer(&s.timer);
  s.id = 0;
  catalog_cache_abort();
}

static void finish(CatalogStatus status) {
  uint16_t id = s.id;
  stop();
  if (s.done) s.done(id, status);
}

static void timed_out(void *context) {
  (void)context;
  s.timer = NULL;
  finish(CATALOG_ERR_TIMEOUT);
}

static void arm(void) {
  cancel_timer(&s.timer);
  s.timer = app_timer_register(STEP_TIMEOUT_MS, timed_out, NULL);
}

void catalog_sync_init(CatalogSyncDone done, void (*directory_changed)(void)) {
  s.done = done;
  s.directory_changed = directory_changed;
}

void catalog_sync_cancel(void) {
  stop();
}

static bool request_blobs(uint8_t index, uint8_t mask) {
  uint16_t id;
  Request request = {0};
  if (!mask || !catalog_entry(index, &id, NULL)) return false;
  request.id = id;
  request.mask = mask;
  if (!send(MESSAGE_KEY_CAT_REQUEST, &request, sizeof(request))) return false;
  s.id = request.id;
  s.mask = request.mask;
  arm();
  return true;
}

bool catalog_sync_start(uint8_t index) {
  uint8_t mask = 0;
  stop();
  catalog_availability(index, &mask);
  return request_blobs(index, mask);
}

bool catalog_sync_elements(uint8_t index) {
  if (!catalog_elements_due(index)) return false;  // leaves a transfer in flight alone
  stop();
  return request_blobs(index, 0x02);
}

bool catalog_sync_refresh_elements(uint8_t index, bool all) {
  uint16_t id;
  Request request = {0};
  if (!catalog_entry(index, &id, NULL)) return false;
  request.id = id;
  // No blob: the phone fetches new elements (0x04: the stale ones; 0x08: all) (DESIGN §8.8)
  request.mask = all ? 0x0C : 0x04;
  return send(MESSAGE_KEY_CAT_REQUEST, &request, sizeof(request));
}

bool catalog_sync_active(void) {
  return s.id != 0;
}

// Each handler answers the phone, then ends the transfer if it cannot go on.
static void handle_begin(const Begin *begin) {
  CatalogStatus status = begin->id == s.id && begin->blob < CATALOG_BLOBS &&
                         ((s.mask >> begin->blob) & 1) ?
      catalog_cache_begin(begin->id, begin->blob, begin->length, begin->checksum) :
      CATALOG_ERR_NOT_REQUESTED;
  ack(status, begin->id, begin->blob, 0);
  s.blob = begin->blob;
  if (status != CATALOG_OK) {
    if (s.id) finish(status);
  } else {
    arm();
  }
}

static void handle_chunk(const uint8_t *data, uint16_t length) {
  uint16_t sequence = bytes_u16(data);
  CatalogStatus status = s.id ? catalog_cache_chunk(sequence, data + 2, length - 2u) :
                                CATALOG_ERR_NOT_REQUESTED;
  ack(status, s.id, s.blob, sequence + 1u);
  if (status != CATALOG_OK) {
    if (s.id) finish(status);
  } else {
    arm();
  }
}

static void handle_end(const End *end) {
  if (s.id && end->status) {  // the phone gives up: it does not have the catalog
    finish((CatalogStatus)end->status);
    return;
  }
  CatalogStatus status = s.id == end->id ? catalog_cache_end(end->id, end->blob, end->chunks) :
                                           CATALOG_ERR_NOT_REQUESTED;
  ack(status, end->id, end->blob, end->chunks);
  if (status != CATALOG_OK) {
    if (s.id) finish(status);
    return;
  }
  s.mask &= (uint8_t)~(1u << end->blob);
  if (!s.mask) finish(CATALOG_OK);
  else arm();
}

bool catalog_sync_process(DictionaryIterator *iterator) {
  const Tuple *directory = dict_find(iterator, MESSAGE_KEY_CAT_DIRECTORY);
  const Tuple *request_delete = dict_find(iterator, MESSAGE_KEY_CAT_DELETE);
  const Tuple *begin = dict_find(iterator, MESSAGE_KEY_CAT_BEGIN);
  const Tuple *chunk = dict_find(iterator, MESSAGE_KEY_CAT_CHUNK);
  const Tuple *end = dict_find(iterator, MESSAGE_KEY_CAT_END);
  if (directory) {
    int result = catalog_dir_apply(directory->value->data, directory->length);
    if (result < 0) ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid catalog directory");
    if (result > 0 && s.directory_changed) s.directory_changed();
  }
  if (request_delete && request_delete->length == sizeof(uint16_t)) {
    catalog_cache_delete(bytes_u16(request_delete->value->data));
  }
  if (begin && begin->length == sizeof(Begin)) handle_begin((const Begin *)begin->value->data);
  if (chunk && chunk->length > sizeof(uint16_t)) handle_chunk(chunk->value->data, chunk->length);
  if (end && end->length == sizeof(End)) handle_end((const End *)end->value->data);
  return directory || request_delete || begin || chunk || end;
}

#else  // !CATALOG_PHONE: the CAT_* messages are ignored (DESIGN §8.8).

void catalog_sync_init(CatalogSyncDone done, void (*directory_changed)(void)) {
  (void)done; (void)directory_changed;
}
bool catalog_sync_start(uint8_t index) { (void)index; return false; }
bool catalog_sync_elements(uint8_t index) { (void)index; return false; }
bool catalog_sync_refresh_elements(uint8_t index, bool all) { (void)index; (void)all; return false; }
bool catalog_sync_active(void) { return false; }
void catalog_sync_cancel(void) {}
bool catalog_sync_process(DictionaryIterator *iterator) { (void)iterator; return false; }

#endif  // CATALOG_PHONE
