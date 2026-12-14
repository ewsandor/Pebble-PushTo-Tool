#include "selection.h"

#include "persist_keys.h"


/* Catalog IDs in the order of catalogs/catalogs.json in pack format 1 (v0.6.1 and earlier).
 * Fixed forever: they are the slugs' IDs (tools/build_catalogs.py catalog_id()), checked by
 * test/tools/test_build_catalogs.py. */
static const uint16_t s_legacy_ids[] = {
  0x7db1,  // sol_system
  0x6431,  // brightest_stars
  0x26c5,  // messier
  0x2a1b,  // rasc_finest_ngc
  0x3391,  // constellations
};

bool selection_is_legacy(uint16_t catalog_id) {
  for (uint32_t i = 0; i < ARRAY_LENGTH(s_legacy_ids); ++i) {
    if (s_legacy_ids[i] == catalog_id) return true;
  }
  return false;
}

// A key that cannot be written now stays in place, and the move is tried again at next launch.
static void move_key(uint32_t from, uint32_t to, int32_t value) {
  if (persist_exists(from) && (persist_exists(to) || persist_write_int(to, value) >= 0)) {
    persist_delete(from);
  }
}

void selection_migrate(void) {
  for (uint32_t i = 0; i < ARRAY_LENGTH(s_legacy_ids); ++i) {
    move_key(LEGACY_SELECTION_KEY + i, SELECTION_KEY + s_legacy_ids[i],
             persist_read_int(LEGACY_SELECTION_KEY + i));
  }
  // An unknown position becomes ID 0, which selection_active() ignores.
  uint32_t position = (uint32_t)persist_read_int(LEGACY_ACTIVE_KEY);
  move_key(LEGACY_ACTIVE_KEY, ACTIVE_ID_KEY,
           position < ARRAY_LENGTH(s_legacy_ids) ? s_legacy_ids[position] : 0);
}

bool selection_active(uint16_t *catalog_id) {
  if (!persist_exists(ACTIVE_ID_KEY)) return false;
  int32_t id = persist_read_int(ACTIVE_ID_KEY);
  if (id <= 0 || id > UINT16_MAX) return false;
  *catalog_id = (uint16_t)id;
  return true;
}

/* Catalogs forgotten since they were last opened (RAM, most recent four). The open catalog keeps
 * showing its object, but its index belongs to the old list: saving it would undo the forget. */
static uint16_t s_stale[4];
static uint8_t s_stale_next;

static bool is_stale(uint16_t catalog_id) {
  for (uint32_t i = 0; i < ARRAY_LENGTH(s_stale); ++i) {
    if (s_stale[i] == catalog_id) return true;
  }
  return false;
}

void selection_resume(uint16_t catalog_id) {
  for (uint32_t i = 0; i < ARRAY_LENGTH(s_stale); ++i) {
    if (s_stale[i] == catalog_id) s_stale[i] = 0;
  }
}

void selection_forget(uint16_t catalog_id) {
  uint32_t key = SELECTION_KEY + catalog_id;
  if (persist_exists(key)) persist_delete(key);
  if (!is_stale(catalog_id)) {
    s_stale[s_stale_next] = catalog_id;
    s_stale_next = (uint8_t)((s_stale_next + 1) % ARRAY_LENGTH(s_stale));
  }
}

bool selection_object(uint16_t catalog_id, int32_t *object_index) {
  uint32_t key = SELECTION_KEY + catalog_id;
  if (!persist_exists(key)) {
    selection_resume(catalog_id);  // opened again: it starts from the default
    return false;
  }
  *object_index = persist_read_int(key);
  return true;
}

// Persist storage is written only when a value changes (DESIGN §10.3).
static bool save_changed(uint32_t key, int32_t value) {
  return (persist_exists(key) && persist_read_int(key) == value) ||
         persist_write_int(key, value) >= 0;
}

bool selection_save(uint16_t catalog_id, uint16_t object_index) {
  // A forgotten catalog is still the active one; only its old index is not written back.
  return save_changed(ACTIVE_ID_KEY, catalog_id) &&
         (is_stale(catalog_id) || save_changed(SELECTION_KEY + catalog_id, object_index));
}
