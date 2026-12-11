// Built without ASTRO_SATELLITES: sgp4.c must still compile (to nothing) and
// astro_satellites_supported() must be false.
#include "../../src/c/astro/astro.h"
#include "../../src/c/astro/sgp4.h"

#include <stdio.h>

int main(void) {
  if (astro_satellites_supported()) {
    printf("FAIL: astro_satellites_supported() is true without ASTRO_SATELLITES\n");
    return 1;
  }
  printf("test_sgp4_off passed\n");
  return 0;
}
