#include "visibility.h"

#include "../catalog/catalog.h"
#include "../logging.h"
#include "selection.h"

#include <string.h>

#define HIDDEN_CATALOGS_KEY 13

// Saved as [count, ids...] at a fixed size.
static uint16_t s_hidden[VISIBILITY_MAX_HIDDEN];
static uint8_t s_hidden_count;

static bool hides_all(const uint16_t *ids, uint8_t count) {
  for (uint8_t i = 0; i < catalog_count(); ++i) {
    uint16_t id;
    bool listed = false;
    if (!catalog_entry(i, &id, NULL)) return false;
    for (uint8_t j = 0; j < count; ++j) listed = listed || ids[j] == id;
    if (!listed) return false;
  }
  return catalog_count() > 0;
}

static void save(void) {
  uint16_t record[1 + VISIBILITY_MAX_HIDDEN] = {s_hidden_count};
  memcpy(record + 1, s_hidden, sizeof(s_hidden));
  int written = persist_write_data(HIDDEN_CATALOGS_KEY, record, sizeof(record));
  if (written != (int)sizeof(record)) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not persist hidden catalogs: %d", written);
  }
}

void visibility_load(bool settings_existed) {
  s_hidden_count = 0;
  uint16_t record[1 + VISIBILITY_MAX_HIDDEN];
  if (persist_exists(HIDDEN_CATALOGS_KEY)) {
    int read = persist_read_data(HIDDEN_CATALOGS_KEY, record, sizeof(record));
    if (read == (int)sizeof(record) && record[0] <= VISIBILITY_MAX_HIDDEN &&
        !hides_all(record + 1, (uint8_t)record[0])) {
      s_hidden_count = (uint8_t)record[0];
      memcpy(s_hidden, record + 1, sizeof(s_hidden));
      return;
    }
    ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Invalid saved hidden catalogs; showing all");
  } else {
    for (uint8_t i = 0; i < catalog_count() && s_hidden_count < VISIBILITY_MAX_HIDDEN; ++i) {
      uint16_t id;
      uint8_t flags;
      if (catalog_entry(i, &id, &flags) && (flags & CATALOG_FLAG_HIDDEN_BY_DEFAULT) &&
          !(settings_existed && selection_is_legacy(id))) {
        s_hidden[s_hidden_count++] = id;
      }
    }
    if (hides_all(s_hidden, s_hidden_count)) s_hidden_count = 0;
  }
  save();
}

bool visibility_apply(DictionaryIterator *iterator) {
  Tuple *tuple = dict_find(iterator, MESSAGE_KEY_CFG_HIDDEN_CATALOGS);
  if (!tuple) return false;
  if (tuple->type != TUPLE_BYTE_ARRAY || (tuple->length & 1) ||
      tuple->length > sizeof(s_hidden)) {
    ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid hidden catalog list");
    return false;
  }
  uint16_t ids[VISIBILITY_MAX_HIDDEN];
  uint8_t count = 0;
  const uint8_t *bytes = (const uint8_t *)tuple->value;
  // ID 0 is invalid; the phone sends it alone when nothing is hidden.
  for (uint8_t i = 0; i < tuple->length / 2; ++i) {
    uint16_t id = (uint16_t)(bytes[2 * i] | (bytes[2 * i + 1] << 8));
    if (id) ids[count++] = id;
  }
  if (hides_all(ids, count)) {
    ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Hidden catalog list covers every catalog; ignoring it");
    count = 0;
  }
  if (count == s_hidden_count && memcmp(ids, s_hidden, count * sizeof(ids[0])) == 0) {
    return false;
  }
  memset(s_hidden, 0, sizeof(s_hidden));
  memcpy(s_hidden, ids, count * sizeof(ids[0]));
  s_hidden_count = count;
  save();
  return true;
}

bool visibility_shown(uint16_t catalog_id) {
  for (uint8_t i = 0; i < s_hidden_count; ++i) {
    if (s_hidden[i] == catalog_id) return false;
  }
  return true;
}

uint8_t visibility_step(uint8_t from, int direction) {
  uint8_t count = catalog_count();
  for (uint8_t step = 1; step < count; ++step) {
    uint8_t index = (uint8_t)((from + count + direction * (int)step + count * 2) % count);
    uint16_t id;
    if (catalog_entry(index, &id, NULL) && visibility_shown(id)) return index;
  }
  return from;
}
