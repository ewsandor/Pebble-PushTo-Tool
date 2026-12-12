#pragma once
/* File-backed AstroResourceRead for the host tests: the context is a FILE * opened with "rb"
 * on an ephemeris resource (resources/generated/ephemeris.bin or a variant). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static inline bool read_file(void *context, uint32_t offset, void *destination, size_t length) {
  FILE *file = context;
  return fseek(file, (long)offset, SEEK_SET) == 0 &&
         fread(destination, 1, length, file) == length;
}
