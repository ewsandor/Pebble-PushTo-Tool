/* The Favorites catalog's master list, kept on the phone (issue #7). The watch holds a cache of
 * the first LIMIT entries; the phone answers its changes (FAV_SET -> FAV_RESULT) and requests
 * (FAV_REQUEST -> FAV_LIST). An entry is {catalogId, index, objectId}: the watch refers to an
 * object by catalog ID and position (3 bytes), and the object ID keeps the entry valid when a
 * later release moves it. Built-in catalogs only, on every platform. */
'use strict';

var STORE_KEY = 'pebble-pushto-tool.favorites.v1';
var MAX_ENTRIES = 100;
var MAX_CHANGES = 8;
var MAX_BUILTIN_ID = 0x7FFF;
var MAX_INDEX = 511;
/* Platforms with room for the full list: the ones that do not define ASTRO_LOW_MEMORY in
 * wscript (checked in test/pkjs/companion.test.js). The others show 50. */
var FULL_LIST_PLATFORMS = ['emery', 'gabbro'];
var FULL_LIMIT = 100;
var SHORT_LIMIT = 50;

var STATUS_NOT_FAVORITE = 0;
var STATUS_FAVORITE = 1;
var STATUS_FULL = 2;
var STATUS_INVALID = 3;

/* The 3-byte reference: catalog ID in bits 0-14, object index in bits 15-23. */
function encodeRef(catalogId, index) {
  var value = catalogId + index * 0x8000;
  return [value & 0xFF, (value >> 8) & 0xFF, (value >> 16) & 0xFF];
}

function decodeRef(bytes, offset) {
  var value = bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16);
  return {catalogId: value & MAX_BUILTIN_ID, index: value >> 15};
}

function limitFor(platform) {
  return FULL_LIST_PLATFORMS.indexOf(platform) === -1 ? SHORT_LIMIT : FULL_LIMIT;
}

/* services: {storage: localStorage-like, index: catalog_index.json, send(message, done(ok)),
 * log(text)}. */
function createFavorites(services) {
  var catalogs = {};
  var list;
  var muted = false;

  services.index.catalogs.forEach(function(catalog) { catalogs[catalog.id] = catalog; });
  list = load();

  function load() {
    try {
      var saved = JSON.parse(services.storage.getItem(STORE_KEY) || 'null');
      if (Array.isArray(saved)) {
        return saved.filter(function(item) {
          return item && typeof item.catalogId === 'number' && typeof item.objectId === 'string' &&
            typeof item.index === 'number';
        }).slice(0, MAX_ENTRIES);
      }
    } catch (error) {
      services.log('Invalid saved favorites: ' + error.message);
    }
    return [];
  }

  function save() { services.storage.setItem(STORE_KEY, JSON.stringify(list)); }

  function objectAt(catalogId, index) {
    var catalog = catalogs[catalogId];
    if (!catalog || index < 0 || index >= catalog.objects.length || index > MAX_INDEX) return null;
    return catalog.objects[index];
  }

  function find(catalogId, objectId) {
    for (var i = 0; i < list.length; ++i) {
      if (list[i].catalogId === catalogId && list[i].objectId === objectId) return i;
    }
    return -1;
  }

  /* Position of an object ID in a catalog, or -1. */
  function indexOfObject(catalogId, objectId) {
    var catalog = catalogs[catalogId];
    if (!catalog) return -1;
    for (var i = 0; i < catalog.objects.length && i <= MAX_INDEX; ++i) {
      if (catalog.objects[i][0] === objectId) return i;
    }
    return -1;
  }

  /* Keeps each entry that is still at its index, follows one that moved, drops the rest. */
  function remap() {
    var changed = false;
    var kept = [];
    list.forEach(function(item) {
      var object = objectAt(item.catalogId, item.index);
      if (object && object[0] === item.objectId) {
        kept.push(item);
        return;
      }
      var index = indexOfObject(item.catalogId, item.objectId);
      changed = true;
      if (index === -1) {
        services.log('Favorite ' + item.objectId + ' is no longer in its catalog');
      } else {
        kept.push({catalogId: item.catalogId, index: index, objectId: item.objectId});
      }
    });
    if (changed) {
      list = kept;
      save();
    }
  }

  function reply(ref, status) {
    services.send({FAV_RESULT: ref.concat([status])}, function() {});
  }

  /* FAV_SET: n x [ref(3), state(1)], 1 <= n <= 8. Absolute: sets the state, never toggles. */
  function onSet(bytes, limit) {
    if (muted || !bytes) return;
    var count = Math.min(Math.floor(bytes.length / 4), MAX_CHANGES);
    var changed = false;
    for (var i = 0; i < count; ++i) {
      var ref = Array.prototype.slice.call(bytes, i * 4, i * 4 + 3);
      var state = bytes[i * 4 + 3];
      var where = decodeRef(bytes, i * 4);
      var object = objectAt(where.catalogId, where.index);
      if (!object || (state !== 0 && state !== 1)) {
        reply(ref, STATUS_INVALID);
        continue;
      }
      var at = find(where.catalogId, object[0]);
      if (state === 1) {
        if (at !== -1) {
          reply(ref, STATUS_FAVORITE);
        } else if (list.length >= limit) {
          reply(ref, STATUS_FULL);
        } else {
          list.push({catalogId: where.catalogId, index: where.index, objectId: object[0]});
          changed = true;
          reply(ref, STATUS_FAVORITE);
        }
      } else {
        if (at !== -1) {
          list.splice(at, 1);
          changed = true;
        }
        reply(ref, STATUS_NOT_FAVORITE);
      }
    }
    if (changed) save();
  }

  /* FAV_REQUEST: the first `limit` entries as [count][count x ref(3)]; [0] when empty. */
  function onRequest(limit) {
    if (muted) return;
    var shown = list.slice(0, limit);
    var bytes = [shown.length];
    shown.forEach(function(item) { bytes = bytes.concat(encodeRef(item.catalogId, item.index)); });
    services.send({FAV_LIST: bytes}, function() {});
  }

  /* The Clay page's boxes, one per entry in list order; unchecked entries are removed.
   * Returns false (and changes nothing) if the page's list is not this list. */
  function applyPage(shown) {
    if (!Array.isArray(shown) || shown.length !== list.length ||
        !shown.every(function(on) { return typeof on === 'boolean'; })) {
      return false;
    }
    var kept = list.filter(function(item, i) { return shown[i]; });
    if (kept.length !== list.length) {
      list = kept;
      save();
    }
    return true;
  }

  /* Replaces the list from the test hook: [{catalogId, objectId}], resolved to indexes. */
  function replace(items) {
    var next = [];
    (Array.isArray(items) ? items : []).forEach(function(item) {
      var index = item ? indexOfObject(item.catalogId, item.objectId) : -1;
      if (index === -1) {
        services.log('Favorite hook entry ignored: ' + JSON.stringify(item));
      } else if (next.length < MAX_ENTRIES) {
        next.push({catalogId: item.catalogId, index: index, objectId: item.objectId});
      }
    });
    list = next;
    save();
  }

  /* [{label, objectId, catalogId}] in list order, for the settings page. */
  function pageItems(shortTitles) {
    return list.map(function(item) {
      var object = objectAt(item.catalogId, item.index) || [item.objectId, ''];
      var title = shortTitles[item.catalogId] || catalogs[item.catalogId].title;
      return (item.objectId + (object[1] && object[1] !== item.objectId ? ' ' + object[1] : '') + ' (' + title + ')');
    });
  }

  return {remap: remap, onSet: onSet, onRequest: onRequest, applyPage: applyPage,
          replace: replace, pageItems: pageItems,
          mute: function(on) { muted = !!on; }, muted: function() { return muted; },
          count: function() { return list.length; },
          entries: function() { return list.slice(); }};
}

module.exports = {createFavorites: createFavorites, limitFor: limitFor, encodeRef: encodeRef,
                  decodeRef: decodeRef, FULL_LIST_PLATFORMS: FULL_LIST_PLATFORMS};
