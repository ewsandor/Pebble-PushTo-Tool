#pragma once
/* Minimal host stand-in for the Pebble SDK, for the tests that compile app code
 * (test_selection.c, test_catalog_cache.c, test_favorites.c): the persist API, logging, the
 * resource and app timer calls that the catalog code makes, and the AppMessage types and calls of
 * favorites.c. Each test provides the functions it uses. */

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

/* AppMessage, as far as favorites.c uses it. A test that links favorites.c defines
 * struct DictionaryIterator and these functions. */
typedef struct DictionaryIterator DictionaryIterator;
typedef enum { APP_MSG_OK = 0, APP_MSG_BUSY = 64 } AppMessageResult;
typedef enum { TUPLE_BYTE_ARRAY = 0, TUPLE_CSTRING = 1, TUPLE_UINT = 2, TUPLE_INT = 3 } TupleType;
typedef union { uint8_t data[512]; int32_t int32; uint32_t uint32; } TupleValue;
typedef struct { uint32_t key; TupleType type; uint16_t length; TupleValue *value; } Tuple;
enum {
  MESSAGE_KEY_FAV_SET = 1,
  MESSAGE_KEY_FAV_RESULT,
  MESSAGE_KEY_FAV_REQUEST,
  MESSAGE_KEY_FAV_LIST,
};
Tuple *dict_find(const DictionaryIterator *iterator, uint32_t key);
int dict_write_data(DictionaryIterator *iterator, uint32_t key, const uint8_t *data,
                    uint16_t length);
int dict_write_uint8(DictionaryIterator *iterator, uint32_t key, uint8_t value);
AppMessageResult app_message_outbox_begin(DictionaryIterator **iterator);
AppMessageResult app_message_outbox_send(void);
