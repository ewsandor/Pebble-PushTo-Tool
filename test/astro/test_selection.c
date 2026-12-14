/* Selection memory keyed by catalog ID, and migration from position-keyed storage. */
#include "../../src/c/services/selection.h"

#include <stdio.h>
#include <stdlib.h>

#define SLOTS 32
#define MESSIER 0x26c5
#define SOL_SYSTEM 0x7db1
#define CONSTELLATIONS 0x3391

static struct { uint32_t key; int32_t value; bool used; } s_store[SLOTS];
static bool s_fail_writes;
static int s_failures;
static int s_writes;

bool persist_exists(uint32_t key) {
  for (int i = 0; i < SLOTS; ++i) if (s_store[i].used && s_store[i].key == key) return true;
  return false;
}

int32_t persist_read_int(uint32_t key) {
  for (int i = 0; i < SLOTS; ++i) {
    if (s_store[i].used && s_store[i].key == key) return s_store[i].value;
  }
  return 0;
}

status_t persist_write_int(uint32_t key, int32_t value) {
  if (s_fail_writes) return -1;
  ++s_writes;
  int free_slot = -1;
  for (int i = 0; i < SLOTS; ++i) {
    if (s_store[i].used && s_store[i].key == key) free_slot = i;
    else if (!s_store[i].used && free_slot < 0) free_slot = i;
  }
  if (free_slot < 0) return -1;
  s_store[free_slot].key = key;
  s_store[free_slot].value = value;
  s_store[free_slot].used = true;
  return 4;
}

status_t persist_delete(uint32_t key) {
  for (int i = 0; i < SLOTS; ++i) if (s_store[i].used && s_store[i].key == key) s_store[i].used = false;
  return 0;
}

static int stored(void) {
  int count = 0;
  for (int i = 0; i < SLOTS; ++i) count += s_store[i].used;
  return count;
}

static void reset(void) {
  for (int i = 0; i < SLOTS; ++i) s_store[i].used = false;
  s_fail_writes = false;
}

static void check(bool condition, const char *message) {
  if (!condition) {
    printf("FAIL: %s\n", message);
    ++s_failures;
  }
}

static bool object_is(uint16_t catalog_id, int32_t expected) {
  int32_t index = -1;
  return selection_object(catalog_id, &index) && index == expected;
}

static bool active_is(uint16_t expected) {
  uint16_t id = 0;
  return selection_active(&id) && id == expected;
}

int main(void) {
  uint16_t id;
  int32_t index;

  // A new install has nothing to migrate or restore.
  reset();
  selection_migrate();
  check(!selection_active(&id) && !selection_object(MESSIER, &index) && !stored(),
        "fresh install has no selection");

  // Upgrade from pack format 1: Messier was active (position 2) and three catalogs had
  // selections. They move to their catalog IDs and the old keys are removed.
  reset();
  persist_write_int(10, 2);
  persist_write_int(100, 3);
  persist_write_int(102, 40);
  persist_write_int(104, 7);
  selection_migrate();
  check(active_is(MESSIER), "active catalog migrates by legacy position");
  check(object_is(SOL_SYSTEM, 3) && object_is(MESSIER, 40) && object_is(CONSTELLATIONS, 7),
        "object selections migrate to catalog IDs");
  check(!persist_exists(10) && !persist_exists(100) && !persist_exists(102) &&
        !persist_exists(104) && stored() == 4, "legacy keys are removed");
  selection_migrate();
  check(active_is(MESSIER) && object_is(MESSIER, 40) && stored() == 4,
        "migration runs once");

  // Selections are keyed by ID, so they survive any reordering of the pack.
  check(selection_save(CONSTELLATIONS, 12), "save succeeds");
  check(active_is(CONSTELLATIONS) && object_is(CONSTELLATIONS, 12) && object_is(MESSIER, 40),
        "save updates the active catalog and its object only");

  // A save writes only what changed (DESIGN §10.3).
  s_writes = 0;
  check(selection_save(CONSTELLATIONS, 12) && s_writes == 0, "saving an unchanged selection writes nothing");
  check(selection_save(CONSTELLATIONS, 13) && s_writes == 1 && object_is(CONSTELLATIONS, 13),
        "a new object index writes only that key");
  s_writes = 0;
  check(selection_save(MESSIER, 40) && s_writes == 1 && active_is(MESSIER),
        "switching catalog writes only the active ID when the object index is stored");
  check(selection_save(MESSIER, 40) && s_writes == 1, "saving it again writes nothing");
  check(selection_save(MESSIER, 41) && s_writes == 2 && object_is(MESSIER, 41),
        "a changed index in the new catalog is written");
  s_fail_writes = true;
  check(!selection_save(MESSIER, 42) && object_is(MESSIER, 41), "a failed write is reported");
  s_fail_writes = false;
  check(selection_save(MESSIER, 42) && object_is(MESSIER, 42), "and retried by the next save");

  // A catalog whose list changed forgets its object; only that key is deleted, and nothing is
  // written when there was none.
  s_writes = 0;
  selection_forget(MESSIER);
  check(!selection_object(MESSIER, &index) && active_is(MESSIER) && s_writes == 0,
        "forgetting deletes the object key and keeps the active catalog");
  selection_forget(MESSIER);
  check(s_writes == 0 && object_is(CONSTELLATIONS, 13), "forgetting nothing writes nothing");
  check(selection_save(CONSTELLATIONS, 13) && active_is(CONSTELLATIONS), "another catalog active");
  check(selection_save(MESSIER, 5) && !object_is(MESSIER, 5) && active_is(MESSIER),
        "the open forgotten catalog is saved as active but does not write its old index back");
  check(!selection_object(MESSIER, &index) &&
        selection_save(MESSIER, 5) && object_is(MESSIER, 5),
        "reopening it (nothing saved) lets it save again");
  selection_forget(MESSIER);
  selection_resume(MESSIER);
  check(selection_save(MESSIER, 6) && object_is(MESSIER, 6), "a move in it lets it save again");

  // A selection already saved by ID wins over a stale legacy key.
  reset();
  persist_write_int(0x10000 + MESSIER, 5);
  persist_write_int(102, 40);
  selection_migrate();
  check(object_is(MESSIER, 5) && !persist_exists(102), "existing ID selection is kept");

  // If storage is full, legacy keys stay until a later launch can move them.
  reset();
  persist_write_int(10, 1);
  persist_write_int(101, 9);
  s_fail_writes = true;
  selection_migrate();
  check(persist_exists(10) && persist_exists(101) && !selection_active(&id),
        "failed migration keeps legacy keys");
  s_fail_writes = false;
  selection_migrate();
  check(active_is(0x6431) && object_is(0x6431, 9) && stored() == 2,
        "migration retries at next launch");

  // A position outside the old pack is dropped rather than mapped to a wrong catalog.
  reset();
  persist_write_int(10, 9);
  selection_migrate();
  check(!persist_exists(10) && !selection_active(&id), "unknown legacy position is ignored");

  // An upgrade keeps only the v0.6.1 catalogs shown (visibility_load); any other catalog,
  // such as one added later, follows its header default.
  check(selection_is_legacy(SOL_SYSTEM) && selection_is_legacy(MESSIER) &&
        selection_is_legacy(0x6431) && selection_is_legacy(0x2a1b) &&
        selection_is_legacy(CONSTELLATIONS), "the five v0.6.1 catalogs are legacy");
  check(!selection_is_legacy(0) && !selection_is_legacy(0x1234) && !selection_is_legacy(0xffff),
        "other catalogs are not legacy");

  if (s_failures) return EXIT_FAILURE;
  printf("Selection tests passed\n");
  return EXIT_SUCCESS;
}
