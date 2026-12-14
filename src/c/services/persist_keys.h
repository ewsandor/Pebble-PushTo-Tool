#pragma once

// Every persist storage key of the app, in one place so that a new feature picks a free one
// (DESIGN §10.3 describes the content of each). Values are saved on watches: never change or
// reuse one.
//
// Free ranges: 3-9, 17-99, 105-0xFFFF (100-104 are the pack format 1 selection
// keys), 0x10000-0x1FFFF (selection per catalog ID), 0x20000-0x210FF (phone catalog
// cache) and 0x21100 upward is free.

#define SETTINGS_KEY 1
#define LOCATION_KEY 2
// Pack format 1 selection keys (v0.6.1 and earlier): the active catalog's position, and per
// position 100 + position. Moved to the keys below and deleted at launch.
#define LEGACY_ACTIVE_KEY 10
#define LEGACY_SELECTION_KEY 100
#define FILTER_NOTICE_ACK_KEY 11
#define ACTIVE_ID_KEY 12
#define HIDDEN_CATALOGS_KEY 13
// Favorites (#7): the confirmed list (3 B per reference; 14 and, on emery and gabbro, 15),
// then the changes no received list reflects yet (written at exit).
#define FAVORITES_LIST_KEY 14
#define FAVORITES_PENDING_KEY 16
// Catalog IDs are 16-bit, so this range overlaps no other key.
#define SELECTION_KEY 0x10000
// Phone catalog cache: directory count and entries, then per slot a header and chunk keys.
#define DIR_KEY 0x20000u
#define SLOT_KEYS 0x20100u
#define SLOT_STRIDE 0x400u
#define BLOB_STRIDE 0x200u
