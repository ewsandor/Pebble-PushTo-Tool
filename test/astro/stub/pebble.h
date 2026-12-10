#pragma once
/* Minimal host stand-in for the Pebble SDK persist API, for test_selection.c. */

#include <stdbool.h>
#include <stdint.h>

#define ARRAY_LENGTH(array) (sizeof(array) / sizeof((array)[0]))

typedef int32_t status_t;

bool persist_exists(uint32_t key);
int32_t persist_read_int(uint32_t key);
status_t persist_write_int(uint32_t key, int32_t value);
status_t persist_delete(uint32_t key);
