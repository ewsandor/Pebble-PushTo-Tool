/* An empty Favorites catalog for the tests that link catalog.c but not favorites.c. */
#include "../../../src/c/catalog/favorites.h"

uint8_t favorites_count(void) { return 0; }
bool favorites_object(uint16_t position, CatalogObject *object) {
  (void)position; (void)object;
  return false;
}
