#pragma once
/* Minimal host stand-in for the Pebble SDK, for the tests that compile app code
 * (test_selection.c, test_catalog_cache.c): the persist API, logging, and the resource and
 * app timer calls that the catalog code makes. Each test provides the functions it uses. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARRAY_LENGTH(array) (sizeof(array) / sizeof((array)[0]))

typedef int32_t status_t;

bool persist_exists(uint32_t key);
int32_t persist_read_int(uint32_t key);
status_t persist_write_int(uint32_t key, int32_t value);
status_t persist_delete(uint32_t key);
int persist_read_data(uint32_t key, void *buffer, const size_t buffer_size);
int persist_write_data(uint32_t key, const void *data, const size_t size);

#define APP_LOG_LEVEL_ERROR 1
#define APP_LOG_LEVEL_WARNING 50
#define APP_LOG_LEVEL_INFO 100
#define APP_LOG_LEVEL_DEBUG 200
#define APP_LOG(level, ...) ((void)(level))

typedef void *ResHandle;
#define RESOURCE_ID_CATALOG_PACK 1
ResHandle resource_get_handle(uint32_t resource_id);
size_t resource_size(ResHandle handle);
size_t resource_load_byte_range(ResHandle handle, uint32_t start_offset, uint8_t *buffer,
                                size_t num_bytes);
