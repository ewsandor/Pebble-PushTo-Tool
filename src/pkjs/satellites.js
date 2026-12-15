/* Satellite orbital elements from CelesTrak, kept on the phone and offered to the watch as the
 * satellite catalog (DESIGN.md sections 8.8 and 3.5). One OMM (GP) JSON request per satellite,
 * cached in localStorage, encoded as blob 0 (the catalog) and blob 1 (the elements) of catalog
 * 0xFFF0. Only the NORAD number leaves the phone. All services are injected so the tests can drive
 * it without a network or a clock. */
'use strict';

var blob = require('./catalog_blob');

var STORE_KEY = 'pebble-pushto-tool.satellites.v1';
var CATALOG_ID = 0xFFF0;
var CATALOG_PROVIDER = 2;                 /* CATALOG_SATELLITE */
var CATALOG_FLAGS = 7;                    /* BYPASS_FILTERS | FAST_MOVER | HIDDEN_BY_DEFAULT */
var CATALOG_TITLE = 'Satellites';
var CATALOG_HEADER_SIZE = 20;
var NAME_RECORD_SIZE = 8;
var ELEMENT_MAGIC = 0x53;
var ELEMENT_VERSION = 1;
var ELEMENT_HEADER_SIZE = 8;
var ELEMENT_RECORD_SIZE = 40;
var ELEMENT_VALID = 1;
var ELEMENT_DEEP_SPACE = 2;               /* flags bit 1: period of 225 minutes or more */
var URL_BASE = 'https://celestrak.org/NORAD/elements/gp.php?CATNR=';
var PERMISSION_NAME = 'Internet/celestrak.org';
var STALE_MS = 24 * 3600 * 1000;
var RETRY_MS = 2 * 3600 * 1000;
var NO_ANSWER_RETRY_MS = 60 * 1000;       /* a try that got no answer never reached CelesTrak's count */
var ERROR_PAUSE_MS = 2 * 3600 * 1000;     /* no query at all after an HTTP error, 4xx (CelesTrak policy) */
var SERVER_ERROR_PAUSE_MS = 15 * 60 * 1000;   /* and after a 5xx */
var SPACING_MS = 1000;
var TIMEOUT_MS = 15000;
var WATCHDOG_MS = TIMEOUT_MS + 2000;
var MAX_IDS = 32;
var MAX_NORAD = 999999999;
var DEEP_SPACE_MINUTES = 225;
var MAX_MEAN_MOTION = 40;                 /* rev/day; the encoding holds up to 42.9 */
var NAME_BYTES = 31;
var TWO32 = 4294967296;

var DEFAULT_SATELLITES = [
  [25544, 'ISS'], [48274, 'Tiangong'], [20580, 'Hubble'], [7530, 'AO-7'], [24278, 'FO-29'],
  [27607, 'SO-50'], [39444, 'AO-73'], [44909, 'RS-44'], [43017, 'AO-91'], [43013, 'NOAA 20'],
  [54234, 'NOAA 21'], [57166, 'Meteor-M2 3']
];

function defaultIds() {
  return DEFAULT_SATELLITES.map(function(pair) { return pair[0]; });
}

function defaultName(id) {
  for (var i = 0; i < DEFAULT_SATELLITES.length; ++i) {
    if (DEFAULT_SATELLITES[i][0] === id) return DEFAULT_SATELLITES[i][1];
  }
  return '';
}

function validNorad(id) {
  return typeof id === 'number' && id >= 1 && id <= MAX_NORAD && Math.floor(id) === id;
}

/* True for an array of 1 to MAX_IDS distinct valid NORAD numbers. */
function validIdList(list) {
  if (!Array.isArray(list) || list.length < 1 || list.length > MAX_IDS) return false;
  return list.every(function(id, i) { return validNorad(id) && list.indexOf(id) === i; });
}

/* NORAD numbers from the settings text ("25544, 20580"): entries that are not integers 1 to
 * 999999999 are ignored, repeats dropped, at most MAX_IDS kept. Nothing usable gives the default
 * list. */
function parseIdList(text) {
  var ids = [];
  String(text === undefined || text === null ? '' : text).split(/[\s,;]+/).forEach(function(part) {
    if (!/^[0-9]{1,9}$/.test(part)) return;
    var id = parseInt(part, 10);
    if (validNorad(id) && ids.indexOf(id) === -1 && ids.length < MAX_IDS) ids.push(id);
  });
  return ids.length ? ids : defaultIds();
}

function le(value, size) {
  var out = [];
  for (var i = 0; i < size; ++i) out.push(Math.floor(value / Math.pow(2, 8 * i)) & 0xFF);
  return out;
}

function roundHalfEven(value) {
  var floor = Math.floor(value);
  var diff = value - floor;
  if (diff < 0.5) return floor;
  if (diff > 0.5) return floor + 1;
  return floor % 2 === 0 ? floor : floor + 1;
}

/* An angle in degrees as turns * 2^32, rounded, modulo 2^32. */
function turns(degrees) {
  var wrapped = degrees % 360;
  if (wrapped < 0) wrapped += 360;
  return roundHalfEven(wrapped / 360 * TWO32) % TWO32;
}

/* IEEE 754 single precision as four little-endian bytes (no DataView: old JS engines lack it).
 * Rounds to nearest even; a magnitude below the smallest single becomes 0 or a subnormal. */
function float32Bytes(value) {
  var sign = value < 0 || (value === 0 && 1 / value < 0) ? 1 : 0;
  var magnitude = Math.abs(value);
  var bits;
  if (magnitude === 0) {
    bits = 0;
  } else {
    var exponent = Math.floor(Math.log(magnitude) / Math.LN2);
    if (Math.pow(2, exponent) > magnitude) exponent -= 1;
    if (Math.pow(2, exponent + 1) <= magnitude) exponent += 1;
    if (exponent < -126) {
      bits = roundHalfEven(magnitude / Math.pow(2, -149));   /* subnormal; 2^23 carries into 1.0 * 2^-126 */
    } else {
      var fraction = roundHalfEven((magnitude / Math.pow(2, exponent) - 1) * 8388608);
      if (fraction === 8388608) { fraction = 0; exponent += 1; }
      bits = (exponent + 127) * 8388608 + fraction;
    }
  }
  return le(bits + sign * 2147483648, 4);
}

/* "YYYY-MM-DDTHH:MM:SS[.ffffff]" with no zone, as UTC. Never goes through new Date(text), which
 * some engines read as local time. Returns {seconds, ms} (ms 0..999, rounded from the fraction)
 * or null. */
function parseEpoch(text) {
  var m = /^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})(?:\.(\d{1,9}))?Z?$/.exec(
    typeof text === 'string' ? text : '');
  if (!m) return null;
  var year = +m[1], month = +m[2], day = +m[3], hour = +m[4], minute = +m[5], second = +m[6];
  if (year < 1970 || month < 1 || month > 12 || day < 1 || hour > 23 || minute > 59 || second > 59) {
    return null;
  }
  var millis = Date.UTC(year, month - 1, day, hour, minute, second);
  var check = new Date(millis);
  if (check.getUTCDate() !== day || check.getUTCMonth() !== month - 1) return null;
  var seconds = millis / 1000;
  var ms = m[7] ? roundHalfEven(parseFloat('0.' + m[7]) * 1000) : 0;
  if (ms >= 1000) { ms -= 1000; seconds += 1; }
  if (seconds >= TWO32) return null;
  return {seconds: seconds, ms: ms};
}

function finite(value) { return typeof value === 'number' && isFinite(value); }

/* Cuts a name to NAME_BYTES of UTF-8 without splitting a character. */
function shortName(text) {
  var name = String(text || '').replace(/[\u0000-\u001F]/g, ' ').trim();
  while (name && blob.utf8(name).length > NAME_BYTES) name = name.slice(0, -1);
  return name.trim();
}

/* Checks one CelesTrak answer. Returns {status: 'ok', name, elements}, or {status, reason, name?}
 * with status 'not_found', 'deep_space' or 'invalid'. elements holds the OMM numbers
 * (degrees, rev/day), the epoch as {epoch: UTC seconds, epochMs}. A 'deep_space' answer also has
 * deepSpace: {meanMotion (rev/day), eccentricity}, which the watch uses to tell a geosynchronous
 * orbit from other deep-space ones. */
function parseResponse(httpStatus, text, norad) {
  var body = typeof text === 'string' ? text : '';
  if (httpStatus === 404 || /^\s*No GP data found/i.test(body)) {
    return {status: 'not_found', reason: 'no GP data'};
  }
  if (httpStatus !== 200) return {status: 'failed', reason: 'HTTP status ' + httpStatus};
  var parsed;
  try {
    parsed = JSON.parse(body);
  } catch (error) {
    return {status: 'invalid', reason: 'not JSON'};
  }
  if (!Array.isArray(parsed)) return {status: 'invalid', reason: 'not an array'};
  if (parsed.length === 0) return {status: 'not_found', reason: 'empty answer'};
  var omm = parsed[0];
  if (!omm || typeof omm !== 'object') return {status: 'invalid', reason: 'not an object'};
  if (omm.NORAD_CAT_ID !== norad) return {status: 'invalid', reason: 'wrong NORAD number'};
  var fields = ['MEAN_MOTION', 'ECCENTRICITY', 'INCLINATION', 'RA_OF_ASC_NODE', 'ARG_OF_PERICENTER',
                'MEAN_ANOMALY', 'BSTAR'];
  for (var i = 0; i < fields.length; ++i) {
    if (!finite(omm[fields[i]])) return {status: 'invalid', reason: fields[i] + ' is not a number'};
  }
  var epoch = parseEpoch(omm.EPOCH);
  if (!epoch) return {status: 'invalid', reason: 'bad EPOCH'};
  var name = shortName(omm.OBJECT_NAME);
  if (omm.ECCENTRICITY < 0 || omm.ECCENTRICITY >= 1) return {status: 'invalid', reason: 'eccentricity out of range'};
  if (omm.MEAN_MOTION <= 0) return {status: 'invalid', reason: 'mean motion out of range'};
  if (omm.INCLINATION < 0 || omm.INCLINATION > 180) return {status: 'invalid', reason: 'inclination out of range'};
  if (1440 / omm.MEAN_MOTION >= DEEP_SPACE_MINUTES) return {status: 'deep_space', reason: 'period of 225 minutes or more', name: name,
                                                              deepSpace: {meanMotion: omm.MEAN_MOTION, eccentricity: omm.ECCENTRICITY}};
  if (omm.MEAN_MOTION > MAX_MEAN_MOTION) return {status: 'invalid', reason: 'mean motion out of range'};
  if (Math.abs(omm.BSTAR) >= 3e38) return {status: 'invalid', reason: 'BSTAR out of range'};
  return {status: 'ok', name: name, elements: {
    epoch: epoch.seconds, epochMs: epoch.ms, inclination: omm.INCLINATION,
    raan: omm.RA_OF_ASC_NODE, argPerigee: omm.ARG_OF_PERICENTER, meanAnomaly: omm.MEAN_ANOMALY,
    eccentricity: omm.ECCENTRICITY, meanMotion: omm.MEAN_MOTION, bstar: omm.BSTAR
  }};
}

var ISS_ID = 25544;

/* Blob 0: the catalog (version 3 layout, DESIGN.md 8.3). rows: [{id, name}], name '' for none. */
function encodeCatalogBlob(rows) {
  var strings = [0], offsets = {'': 0};
  function intern(text) {
    if (!(text in offsets)) {
      offsets[text] = strings.length;
      strings = strings.concat(blob.utf8(text), [0]);
    }
    return offsets[text];
  }
  var title = intern(CATALOG_TITLE);
  var records = [];
  // Header default_object: the ISS's index + 1, so the catalog opens there (DESIGN 8.3); 0 = none.
  var defaultObject = 0;
  rows.forEach(function(row, index) {
    if (row.id === ISS_ID && !defaultObject) defaultObject = index + 1;
  });
  rows.forEach(function(row, index) {
    var idOffset = intern(String(row.id));
    var nameOffset = intern(row.name);
    records = records.concat(le(idOffset, 2), le(nameOffset, 2), le(index, 2), [0, 0]);
  });
  var header = [].concat(le(rows.length, 2), le(NAME_RECORD_SIZE, 2), le(CATALOG_HEADER_SIZE, 4),
                         le(CATALOG_HEADER_SIZE + records.length, 4), le(title, 2), le(title, 2),
                         le(0, 2), le(defaultObject, 2));
  return header.concat(records, strings);
}

/* The catalog order: by name, case-insensitive, then by NORAD number; rows without a name yet
 * (a satellite outside the defaults before its first fetch) go last, by NORAD number. Blob 0 and
 * blob 1 are encoded from the same sorted rows, so each record's element_index stays its row.
 * Plain code-unit comparison, not localeCompare, so every phone sorts the same way. */
function sortRows(rows) {
  function key(row) { return row.name ? row.name.toUpperCase() : ''; }
  return rows.slice().sort(function(a, b) {
    var ka = key(a), kb = key(b);
    if (!ka !== !kb) return ka ? -1 : 1;
    if (ka !== kb) return ka < kb ? -1 : 1;
    return a.id - b.id;
  });
}

/* Blob 1: the elements, one 40-byte record per row, or null when no row has any. rows:
 * [{id, elements|null, deepSpace|null}]. A deep-space row has flags bit 1 (DEEP_SPACE), VALID
 * clear and only the mean motion (rev/day * 1e8) and eccentricity (* 1e9) filled, so the watch
 * can tell it from "not fetched" and see whether it is geosynchronous (DESIGN.md 8.3). */
function encodeElementsBlob(rows) {
  if (!rows.some(function(row) { return row.elements || row.deepSpace; })) return null;
  var out = [ELEMENT_MAGIC, ELEMENT_VERSION, ELEMENT_RECORD_SIZE, 0].concat(le(rows.length, 2), le(0, 2));
  rows.forEach(function(row) {
    var e = row.elements;
    if (!e && row.deepSpace) {
      out = out.concat(le(row.id, 4), le(0, 4), le(0, 2), [ELEMENT_DEEP_SPACE, 0], le(0, 16),
                       le(roundHalfEven(row.deepSpace.eccentricity * 1e9), 4),
                       le(roundHalfEven(row.deepSpace.meanMotion * 1e8), 4), le(0, 4));
      return;
    }
    if (!e) {
      out = out.concat(le(row.id, 4), le(0, 36));
      return;
    }
    out = out.concat(le(row.id, 4), le(e.epoch, 4), le(e.epochMs, 2), [ELEMENT_VALID, 0],
                     le(turns(e.inclination), 4), le(turns(e.raan), 4),
                     le(turns(e.argPerigee), 4), le(turns(e.meanAnomaly), 4),
                     le(roundHalfEven(e.eccentricity * 1e9), 4),
                     le(roundHalfEven(e.meanMotion * 1e8), 4), float32Bytes(e.bstar));
  });
  return out;
}

function ageText(hours) {
  if (hours < 48) return Math.max(0, Math.round(hours)) + 'h old';
  return (Math.round(hours / 2.4) / 10) + 'd old';
}

/* services: {storage, request(url, timeoutMs, done(status, text)) (status 0 = no answer),
 * now() in ms, later(fn, ms) returning a cancel function, permission(name) returning a Promise of
 * 'granted' | 'prompt' | 'denied' (absent when the Pebble app has no such API), log(text),
 * catalogs: {setSatellite(entry, quiet), removeSatellite(quiet)}}. */
function createSatellites(services) {
  var store = load();
  var enabled = false;
  var ids = defaultIds();
  var running = false;
  var pending = false;
  var pendingAll = false;
  var lastRequestAt = null;

  function load() {
    try {
      var saved = JSON.parse(services.storage.getItem(STORE_KEY) || 'null');
      if (saved && saved.version === 1 && saved.items && typeof saved.items === 'object') return saved;
    } catch (error) {
      services.log('Invalid saved satellites: ' + error.message);
    }
    return {version: 1, permission: '', items: {}};
  }

  function save() { services.storage.setItem(STORE_KEY, JSON.stringify(store)); }

  function item(id) { return store.items[id] || null; }

  function nameOf(id) {
    var saved = item(id);
    return defaultName(id) || (saved && saved.name) || '';
  }

  function rows() {
    return sortRows(ids.map(function(id) {
      var saved = item(id);
      var deep = saved && saved.status === 'deep_space' && saved.deepSpace ? saved.deepSpace : null;
      return {id: id, name: nameOf(id), deepSpace: deep,
              elements: !deep && saved && saved.elements ? saved.elements : null};
    }));
  }

  /* The catalog entry for catalog_phone.js. */
  function entry() {
    var list = rows();
    return {id: CATALOG_ID, provider: CATALOG_PROVIDER, flags: CATALOG_FLAGS,
            shortTitle: CATALOG_TITLE, blobs: [encodeCatalogBlob(list), encodeElementsBlob(list)]};
  }

  function publish(quiet) {
    if (enabled) services.catalogs.setSatellite(entry(), quiet);
    else services.catalogs.removeSatellite(quiet);
  }

  /* Whether a satellite needs a fetch: none yet or older than STALE_MS (with `all`: older than
   * RETRY_MS, the 2 hours CelesTrak takes between data updates), and not tried recently. CelesTrak
   * allows one download per update and blocks an IP address that keeps asking: an attempt that
   * CelesTrak answered, with data or an error, waits RETRY_MS; one that got no answer (a timeout,
   * a closed Internet permission, a network error) never reached it and waits only
   * NO_ANSWER_RETRY_MS. The first fetch after enabling often gets no answer while the Internet
   * permission prompt is open, so the next trigger must be able to try again. */
  function isDue(id, all) {
    var saved = item(id);
    if (!saved) return true;
    var now = services.now();
    var retryMs = saved.attemptAnswered ? RETRY_MS : NO_ANSWER_RETRY_MS;
    if (saved.attemptAt && saved.attemptAt <= now && now - saved.attemptAt <= retryMs) return false;
    if (all && saved.fetchedAt) return now - saved.fetchedAt > RETRY_MS;
    if (saved.status === 'deep_space' && saved.deepSpace && saved.fetchedAt) {
      return now - saved.fetchedAt > STALE_MS;
    }
    return !saved.elements || !saved.fetchedAt || now - saved.fetchedAt > STALE_MS;
  }

  function queryPermission(done) {
    var query = services.permission;
    var answered = false;
    function answer(state) {
      if (answered) return;
      answered = true;
      done(state === 'denied' || state === 'granted' || state === 'prompt' ? state : 'unknown');
    }
    if (typeof query !== 'function') return answer('unknown');
    try {
      var result = query(PERMISSION_NAME);
      if (result && typeof result.then === 'function') {
        result.then(answer, function(error) {
          services.log('Internet permission query failed: ' + error);
          answer('unknown');
        });
      } else {
        answer(result);
      }
    } catch (error) {
      services.log('Internet permission query failed: ' + error.message);
      answer('unknown');
    }
  }

  /* Records one answer for a satellite; keeps the cached elements on any failure. */
  function apply(id, requestedAt, httpStatus, text) {
    // The list may have changed while the request was out: drop answers for removed satellites.
    if (ids.indexOf(id) === -1) return;
    var saved = item(id) || {};
    saved.attemptAt = requestedAt;
    saved.attemptAnswered = httpStatus !== 0;
    var result = httpStatus === 0 ? {status: 'failed', reason: 'no answer'}
                                  : parseResponse(httpStatus, text, id);
    saved.status = result.status === 'ok' ? 'ok' : result.status;
    if (result.name) saved.name = result.name;
    if (result.status === 'ok') {
      var cached = saved.elements;
      var older = cached && (result.elements.epoch < cached.epoch ||
        (result.elements.epoch === cached.epoch && result.elements.epochMs < cached.epochMs));
      if (older) services.log('Satellite ' + id + ': older epoch ignored');
      else saved.elements = result.elements;
      saved.fetchedAt = services.now();
      delete saved.deepSpace;
    } else if (result.status === 'deep_space') {
      saved.deepSpace = result.deepSpace;
      saved.fetchedAt = services.now();
      services.log('Satellite ' + id + ': ' + result.status + ' (' + result.reason + ')');
    } else {
      services.log('Satellite ' + id + ': ' + result.status + ' (' + result.reason + ')');
    }
    store.items[id] = saved;
    save();
  }

  function finishBatch() {
    running = false;
    publish(false);
    if (pending) {
      var all = pendingAll;
      pending = false;
      pendingAll = false;
      start(all);
    }
  }

  function fetchOne(list, at) {
    while (at < list.length && ids.indexOf(list[at]) === -1) at += 1;
    if (!enabled || at >= list.length) return finishBatch();
    var wait = lastRequestAt === null ? 0 : lastRequestAt + SPACING_MS - services.now();
    if (wait > 0) {
      services.later(function() { fetchOne(list, at); }, wait);
      return;
    }
    var id = list[at];
    var started = services.now();
    var finished = false;
    var cancel = null;
    lastRequestAt = started;
    function done(status, text) {
      if (finished) return;
      finished = true;
      if (cancel) cancel();
      apply(id, started, status, text);
      lastRequestAt = services.now();
      if (status !== 0 && status !== 200) {
        // CelesTrak: stop querying at the first HTTP error, or the address goes to its firewall.
        store.blockedUntil = lastRequestAt + (status >= 500 ? SERVER_ERROR_PAUSE_MS : ERROR_PAUSE_MS);
        save();
        services.log('CelesTrak answered HTTP ' + status + ': no more queries for ' +
                     Math.round((store.blockedUntil - lastRequestAt) / 60000) + ' minutes');
        return finishBatch();
      }
      fetchOne(list, at + 1);
    }
    cancel = services.later(function() { done(0, ''); }, WATCHDOG_MS);
    try {
      services.request(URL_BASE + id + '&FORMAT=JSON', TIMEOUT_MS, done);
    } catch (error) {
      services.log('Satellite request failed: ' + error.message);
      done(0, '');
    }
  }

  /* `all` (the hold-Down refresh) also fetches satellites whose elements are not stale yet. */
  function start(all) {
    if (!enabled) return;
    if (running) {
      pending = true;
      pendingAll = pendingAll || all === true;
      return;
    }
    if (store.blockedUntil && services.now() < store.blockedUntil) return;
    var due = ids.filter(function(id) { return isDue(id, all === true); });
    if (!due.length) return;
    running = true;
    queryPermission(function(state) {
      store.permission = state;
      if (state === 'denied') {
        services.log('Internet permission for celestrak.org is denied');
        save();
        finishBatch();
        return;
      }
      save();
      fetchOne(due, 0);
    });
  }

  /* Applies the settings. With `quiet` the directory is not sent (the caller sends it). Turning
   * on or changing the list publishes the catalog and starts a fetch; turning off removes the
   * catalog and fetches nothing more. */
  function configure(isEnabled, list, quiet) {
    var wasEnabled = enabled;
    var changedList = JSON.stringify(list) !== JSON.stringify(ids);
    enabled = !!isEnabled;
    ids = validIdList(list) ? list.slice() : defaultIds();
    if (changedList) {
      Object.keys(store.items).forEach(function(key) {
        if (ids.indexOf(parseInt(key, 10)) === -1) delete store.items[key];
      });
      save();
    }
    publish(quiet);
    if (enabled && (!wasEnabled || changedList)) start();
  }

  /* One line per satellite for the settings page. */
  function statusLines() {
    return ids.map(function(id) {
      var saved = item(id);
      var name = nameOf(id) || 'NORAD ' + id;
      var label = nameOf(id) ? name + ' (' + id + ')' : name;
      var text;
      if (saved && saved.elements) {
        text = ageText((services.now() / 1000 - saved.elements.epoch) / 3600);
      } else if (store.permission === 'denied') {
        text = 'internet access off in the Pebble app';
      } else if (saved && saved.status === 'not_found') {
        text = 'not found';
      } else if (saved && saved.status === 'deep_space') {
        text = 'deep space, not supported';
      } else {
        text = 'not fetched yet';
      }
      return label + ': ' + text;
    });
  }

  /* Test hook (index.js satellitesFromResponse): turns satellites on with exactly the satellites
   * of the given OMM objects, cached as if fetched now (a bare NORAD number is a satellite with no
   * elements yet). No network request is made. Returns the NORAD numbers that were accepted. */
  function seedForTest(omms) {
    var accepted = [];
    var items = {};
    (Array.isArray(omms) ? omms : []).forEach(function(omm) {
      var id = typeof omm === 'number' ? omm : omm && omm.NORAD_CAT_ID;
      if (!validNorad(id) || accepted.indexOf(id) !== -1) return;
      if (typeof omm === 'number') {
        accepted.push(id);
        items[id] = {status: 'failed', attemptAt: services.now(), attemptAnswered: true};
        return;
      }
      var result = parseResponse(200, JSON.stringify([omm]), id);
      if (result.status === 'deep_space') {
        accepted.push(id);
        items[id] = {name: result.name, status: 'deep_space', deepSpace: result.deepSpace,
                     fetchedAt: services.now(), attemptAt: services.now(), attemptAnswered: true};
        return;
      }
      if (result.status !== 'ok') {
        services.log('Satellite test seed ' + id + ' refused: ' + result.reason);
        return;
      }
      accepted.push(id);
      items[id] = {name: result.name, status: 'ok', elements: result.elements,
                   fetchedAt: services.now(), attemptAt: services.now(), attemptAnswered: true};
    });
    store.items = items;
    enabled = accepted.length > 0;
    ids = accepted.length ? accepted : defaultIds();
    save();
    publish(false);
    return accepted;
  }

  return {configure: configure, trigger: start, seedForTest: seedForTest, statusLines: statusLines, entry: entry,
          isEnabled: function() { return enabled; }, list: function() { return ids.slice(); }};
}

module.exports = {
  createSatellites: createSatellites, parseResponse: parseResponse, parseEpoch: parseEpoch,
  encodeCatalogBlob: encodeCatalogBlob, encodeElementsBlob: encodeElementsBlob, sortRows: sortRows,
  float32Bytes: float32Bytes, parseIdList: parseIdList, validIdList: validIdList,
  defaultIds: defaultIds, CATALOG_ID: CATALOG_ID, STORE_KEY: STORE_KEY,
  SPACING_MS: SPACING_MS, TIMEOUT_MS: TIMEOUT_MS, RETRY_MS: RETRY_MS, STALE_MS: STALE_MS,
  NO_ANSWER_RETRY_MS: NO_ANSWER_RETRY_MS, ERROR_PAUSE_MS: ERROR_PAUSE_MS,
  SERVER_ERROR_PAUSE_MS: SERVER_ERROR_PAUSE_MS
};
