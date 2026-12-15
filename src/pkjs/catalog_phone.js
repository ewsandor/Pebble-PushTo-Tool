/* Catalogs held on the phone and pushed to the watch's persist cache (DESIGN.md section 8.8).
 * The phone owns the catalogs in localStorage, tells the watch what it has (the directory) and
 * sends one when the watch asks, with stop-and-wait chunks and retries. */
'use strict';

var blob = require('./catalog_blob');

var STORE_KEY = 'pebble-pushto-tool.phoneCatalogs.v1';
var MIN_ID = 0x8000;
var MAX_ID = 0xFFFF;
var MAX_ENTRIES = 8;
var CHUNK_BYTES = 128;
var TITLE_BYTES = 24;
var ACK_TIMEOUT_MS = 3000;
var MAX_TRIES = 3;
var STATUS_UNAVAILABLE = 7;

function le(value, size) {
  var out = [];
  for (var i = 0; i < size; ++i) out.push(Math.floor(value / Math.pow(2, 8 * i)) & 0xFF);
  return out;
}

function fromHex(text) {
  var bytes = [];
  for (var i = 0; i < text.length; i += 2) bytes.push(parseInt(text.substr(i, 2), 16));
  return bytes;
}

function toHex(bytes) {
  return bytes.map(function(b) { return (b < 16 ? '0' : '') + b.toString(16); }).join('');
}

/* services: {storage: localStorage-like, send(message, done(ok)), log(text), later(fn, ms)
 * returning a cancel function, onElementsRequest(force) called when the watch asks for blob 1 of
 * the satellite catalog, or with force true for a refresh of stale elements (mask bit 2) or 'all' (bit 3) (optional)}. The satellite catalog is not stored here: satellites.js keeps
 * the elements and installs the catalog with setSatellite(). */
function createPhoneCatalogs(services) {
  var store = load();
  var transfers = [];
  var active = null;
  var lastError = null;
  var satellite = null;

  function load() {
    try {
      var saved = JSON.parse(services.storage.getItem(STORE_KEY) || 'null');
      if (saved && saved.items && Array.isArray(saved.order)) return saved;
    } catch (error) {
      services.log('Invalid saved phone catalogs: ' + error.message);
    }
    return {order: [], items: {}};
  }

  function save() { services.storage.setItem(STORE_KEY, JSON.stringify(store)); }

  function validId(id) { return typeof id === 'number' && id >= MIN_ID && id <= MAX_ID && id % 1 === 0; }

  /* What the directory and the transfers need to know about a catalog, whichever kind:
   * {provider, flags, shortTitle, length: [blob 0, blob 1], checksum: [..], bytes(index)}. */
  function describe(id) {
    if (satellite && satellite.id === id) return satellite;
    var item = store.items[id];
    if (!item) return null;
    return {provider: item.provider, flags: item.flags, shortTitle: item.shortTitle,
            length: [item.length, 0], checksum: [item.checksum, 0],
            bytes: function(index) { return index === 0 ? fromHex(item.hex) : null; }};
  }

  /* Adds or replaces a catalog from its CSV text. Returns an error text, or '' if stored. */
  function add(id, csv) {
    if (!validId(id)) return 'catalog id must be 0x8000 to 0xFFFF';
    if (satellite && satellite.id === id) return 'catalog id is reserved';
    var made;
    try {
      made = blob.encodeCatalog(csv);
    } catch (error) {
      return error.message;
    }
    if (store.order.indexOf(id) === -1) {
      if (store.order.length >= MAX_ENTRIES) return 'too many catalogs';
      store.order.push(id);
    }
    store.items[id] = {provider: made.provider, flags: made.flags, shortTitle: made.shortTitle,
                       length: made.blob.length, checksum: made.checksum, hex: toHex(made.blob)};
    save();
    return '';
  }

  function remove(id) {
    store.order = store.order.filter(function(other) { return other !== id; });
    delete store.items[id];
    save();
  }

  function clear() {
    store = {order: [], items: {}};
    save();
  }

  /* The directory holds at most MAX_ENTRIES (the watch drops a longer one whole): the satellite
   * catalog always has a place (last), so only the first MAX_ENTRIES - 1 stored catalogs are
   * listed while satellites are on. */
  function directoryIds() {
    var room = MAX_ENTRIES - (satellite ? 1 : 0);
    return store.order.slice(0, room).concat(satellite ? [satellite.id] : []);
  }

  function directoryBytes() {
    var list = directoryIds();
    var out = [list.length];
    list.forEach(function(id) {
      var item = describe(id);
      var title = blob.utf8(item.shortTitle).slice(0, TITLE_BYTES - 1);
      while (title.length < TITLE_BYTES) title.push(0);
      out = out.concat(le(id, 2), [item.provider, item.flags], le(item.length[0], 4),
                       le(item.length[1], 4), le(item.checksum[0], 4), le(item.checksum[1], 4), title);
    });
    return out;
  }

  /* Installs or replaces the satellite catalog. entry: {id, provider, flags, shortTitle,
   * blobs: [blob 0 bytes, blob 1 bytes or null]}. The directory is sent only when the catalog
   * appears or a checksum changes, and not at all when `quiet`. */
  function setSatellite(entry, quiet) {
    var checksum = entry.blobs.map(function(bytes) { return bytes ? blob.fnv1a(bytes) : 0; });
    var changed = !satellite || satellite.checksum[0] !== checksum[0] ||
      satellite.checksum[1] !== checksum[1] || satellite.shortTitle !== entry.shortTitle;
    if (store.items[entry.id]) remove(entry.id);
    satellite = {
      id: entry.id, provider: entry.provider, flags: entry.flags, shortTitle: entry.shortTitle,
      length: entry.blobs.map(function(bytes) { return bytes ? bytes.length : 0; }),
      checksum: checksum,
      bytes: function(index) { return entry.blobs[index]; }
    };
    if (changed && !quiet) sendDirectory();
  }

  /* Takes the satellite catalog out of the directory and drops its pending transfers. */
  function removeSatellite(quiet) {
    if (!satellite) return;
    var id = satellite.id;
    satellite = null;
    transfers = transfers.filter(function(item) { return item.id !== id; });
    if (active && active.id === id) finish('catalog removed');
    if (!quiet) sendDirectory();
  }

  function sendDirectory() {
    services.send({CAT_DIRECTORY: directoryBytes()}, function() {});
  }

  /* The messages of one blob: BEGIN, every CHUNK, END; each is acked with `next`. */
  function steps(id, index) {
    var item = describe(id);
    var data = item.bytes(index);
    var list = [{message: {CAT_BEGIN: [].concat(le(id, 2), [index], le(data.length, 4),
                                              le(item.checksum[index], 4))}, next: 0}];
    var chunks = Math.ceil(data.length / CHUNK_BYTES);
    for (var seq = 0; seq < chunks; ++seq) {
      list.push({message: {CAT_CHUNK: le(seq, 2).concat(data.slice(seq * CHUNK_BYTES,
                                                                  (seq + 1) * CHUNK_BYTES))},
                 next: seq + 1});
    }
    list.push({message: {CAT_END: [].concat(le(id, 2), [index, 0], le(chunks, 2))}, next: chunks});
    return list;
  }

  function finish(error) {
    if (active && active.cancel) active.cancel();
    if (error) {
      lastError = error;
      services.log('Catalog transfer failed: ' + error);
    }
    active = null;
    run();
  }

  function transmit() {
    var step = active.steps[active.at];
    active.tries += 1;
    if (active.tries > MAX_TRIES) return finish('no answer from the watch');
    services.send(step.message, function() {});
    active.cancel = services.later(transmit, ACK_TIMEOUT_MS);
  }

  function run() {
    if (active || !transfers.length) return;
    var next = transfers.shift();
    active = {id: next.id, blob: next.blob, steps: next.steps, at: 0, tries: 0, cancel: null};
    transmit();
  }

  function unavailable(id, index) {
    services.send({CAT_END: [].concat(le(id, 2), [index, STATUS_UNAVAILABLE], le(0, 2))}, function() {});
  }

  function queued(id, index) {
    return (active && active.id === id && active.blob === index) ||
      transfers.some(function(item) { return item.id === id && item.blob === index; });
  }

  /* CAT_REQUEST: [id lo, id hi, blob mask]. Bit 0 asks for blob 0, bit 1 for blob 1; both may be
   * set. A blob the phone does not have is answered with END status 7. Bit 2 asks the phone to
   * fetch new satellite elements now (#131), bit 3 to fetch even healthy ones: it is not a blob and gets no answer; the directory
   * sent after the fetch tells the watch. */
  function onRequest(bytes) {
    if (!bytes || bytes.length < 3) return;
    var id = bytes[0] | (bytes[1] << 8), mask = bytes[2];
    var item = describe(id);
    var isSatellite = !!satellite && satellite.id === id;
    if (isSatellite && (mask & 8) && services.onElementsRequest) services.onElementsRequest('all');
    else if (isSatellite && (mask & 4) && services.onElementsRequest) services.onElementsRequest(true);
    else if (isSatellite && (mask & 2) && services.onElementsRequest) services.onElementsRequest(false);
    if (!(mask & 3)) return;
    if (!item) {
      unavailable(id, (mask & 1) ? 0 : 1);
      return;
    }
    [0, 1].forEach(function(index) {
      if (!(mask & (1 << index)) || queued(id, index)) return;
      if (!item.length[index]) {
        unavailable(id, index);
        return;
      }
      transfers.push({id: id, blob: index, steps: steps(id, index)});
    });
    run();
  }

  /* CAT_ACK: [status, id lo, id hi, blob, next lo, next hi]. */
  function onAck(bytes) {
    if (!bytes || bytes.length < 6 || !active) return;
    var id = bytes[1] | (bytes[2] << 8), next = bytes[4] | (bytes[5] << 8);
    if (id !== active.id || bytes[3] !== active.blob) return;
    if (bytes[0] !== 0) return finish('watch refused catalog ' + id + ' with status ' + bytes[0]);
    if (next !== active.steps[active.at].next) return;
    if (active.cancel) active.cancel();
    active.at += 1;
    active.tries = 0;
    if (active.at >= active.steps.length) return finish('');
    transmit();
  }

  return {add: add, remove: remove, clear: clear, sendDirectory: sendDirectory, onRequest: onRequest,
          onAck: onAck, directoryBytes: directoryBytes, error: function() { return lastError; },
          count: function() { return directoryIds().length; }, setSatellite: setSatellite,
          removeSatellite: removeSatellite};
}

module.exports = {createPhoneCatalogs: createPhoneCatalogs};
