/* The complete NGC/IC catalog (DESIGN.md section 8.8): the phone holds every object and offers
 * the watch only those the user lists in the settings, as phone catalog 0xFFF1. The data is
 * resources/generated/ngc.json (format: tools/build_ngc.py). */
'use strict';

var CATALOG_ID = 0xFFF1;
var MAX_OBJECTS = 100;
var TITLE = 'NGC/IC';
var RECORD_SIZE = 12;
var TYPE_HIDDEN_BIT = 16;
var MAGNITUDE_OFFSET = 1000;
var CANONICAL_ID = /^(NGC|IC) [1-9][0-9]{0,3}$/;

/* A stored list: canonical IDs, at most MAX_OBJECTS. */
function validIdList(value) {
  return Array.isArray(value) && value.length <= MAX_OBJECTS && value.every(function(id) {
    return typeof id === 'string' && CANONICAL_ID.test(id);
  });
}

function csvField(text) {
  return '"' + String(text).replace(/"/g, '""') + '"';
}

/* The record of NGC or IC `number` in ngc.json, or null. */
function record(data, prefix, number) {
  var text = data[prefix.toLowerCase()];
  if (number < 1 || number * RECORD_SIZE > text.length) return null;
  var found = text.substr((number - 1) * RECORD_SIZE, RECORD_SIZE);
  return found.charAt(0) === '-' ? null : found;
}

/* The object `prefix` ("NGC" or "IC") `number`: {id, name, ra, dec (degrees), mag (undefined if
 * unknown), type, hide ('1' to hide the type, else '')}, or null if there is none. */
function lookup(data, prefix, number) {
  var found = record(data, prefix, number);
  if (!found) return null;
  var value = function(at, size) { return parseInt(found.substr(at, size), 36); };
  var id = prefix + ' ' + number, kind = value(11, 1);
  return {id: id, name: data.names[id] || '', ra: value(0, 4) / 1000,
          dec: (value(4, 4) - 90000) / 1000,
          mag: found.substr(8, 3) === 'zzz' ? undefined : (value(8, 3) - MAGNITUDE_OFFSET) / 100,
          type: data.types[kind % TYPE_HIDDEN_BIT], hide: kind >= TYPE_HIDDEN_BIT ? '1' : ''};
}

/* services: {data: ngc.json, catalogs: createPhoneCatalogs(), log(text)} */
function createNgc(services) {
  var data = services.data;

  /* "ngc7331, IC 434, 891" to ["NGC 7331", "IC 434", "NGC 891"]: a bare number is NGC. Entries
   * that are invalid, unknown or repeated are dropped, and the first MAX_OBJECTS are kept. */
  function parseList(text) {
    var ids = [];
    String(text).split(/[,;\r\n]+/).forEach(function(part) {
      var match = /^\s*(ngc|ic)?\s*([0-9]+)\s*$/i.exec(part);
      if (!match || ids.length >= MAX_OBJECTS) return;
      var prefix = (match[1] || 'NGC').toUpperCase(), number = Number(match[2]);
      var id = prefix + ' ' + number;
      if (record(data, prefix, number) && ids.indexOf(id) === -1) ids.push(id);
    });
    return ids;
  }

  /* The catalog CSV of the listed objects that exist, or null if there are none. */
  function csv(ids) {
    var rows = [];
    ids.forEach(function(id) {
      var parts = id.split(' ');
      var found = lookup(data, parts[0], Number(parts[1]));
      if (!found) return;
      rows.push([id, csvField(found.name), found.ra, found.dec,
                 found.mag === undefined ? '' : found.mag, found.type, found.hide].join(','));
    });
    if (!rows.length) return null;
    return ['# title: ' + TITLE, '# short_title: ' + TITLE, '# provider: fixed',
            '# flags: bypass_filters', 'id,name,ra_deg,dec_deg,mag,type,hide_type']
      .concat(rows).join('\n') + '\n';
  }

  /* Installs, replaces or (off, or nothing listed) removes the catalog. The directory is sent
   * only if it changes, and not at all when `quiet`. */
  function configure(enabled, ids, quiet) {
    var catalogs = services.catalogs;
    var before = catalogs.directoryBytes().join();
    var text = enabled ? csv(ids) : null;
    if (text) {
      var problem = catalogs.add(CATALOG_ID, text);
      if (problem) services.log('NGC/IC catalog refused: ' + problem);
    } else {
      catalogs.remove(CATALOG_ID);
    }
    if (!quiet && catalogs.directoryBytes().join() !== before) catalogs.sendDirectory();
  }

  return {parseList: parseList, csv: csv, configure: configure};
}

module.exports = {createNgc: createNgc, validIdList: validIdList, CATALOG_ID: CATALOG_ID,
                  lookup: lookup, MAX_OBJECTS: MAX_OBJECTS};
