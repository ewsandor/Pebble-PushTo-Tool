/* An empty Favorites catalog for the tests that link catalog.c but not favorites.c. */
#include "../../../src/c/catalog/favorites.h"

uint8_t favorites_count(void) { return 0; }
// The reference last asked for; index 0 of any catalog reads as an object, others fail.
uint32_t g_stub_reference;
bool favorites_reference_object(uint32_t ref, CatalogObject *object) {
  g_stub_reference = ref;
  object->source_id = favorites_ref_catalog(ref);
  return favorites_ref_index(ref) == 0;
}
bool favorites_object(uint16_t position, CatalogObject *object) {
  (void)position; (void)object;
  return false;
}
