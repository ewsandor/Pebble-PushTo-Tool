/* Encodes a catalog CSV into the watch's catalog blob (DESIGN.md section 8.3). The bytes
 * must equal what tools/build_catalogs.py writes for the same file; test/pkjs/catalog_blob.test.js
 * checks that. Also holds the FNV-1a checksum the watch verifies. */
'use strict';

var OBJECT_TYPES = {
  star: 0, galaxy: 1, open_cluster: 2, globular_cluster: 3, nebula: 4,
  planetary_nebula: 5, constellation: 6, other: 7, double_star: 8, asterism: 9, planet: 10,
  dwarf_planet: 11, asteroid: 12, moon: 13, variable_star: 14, multiple_star: 15
};
/* The label the watch prints for each type (tools/build_catalogs.py OBJECT_TYPE_LABELS). A common
 * name equal to a label is refused: a missing name is stored blank. */
var OBJECT_TYPE_LABELS = [
  'star', 'galaxy', 'open cluster', 'globular cluster', 'nebula', 'planetary nebula',
  'constellation', 'deep-sky object', 'double star', 'asterism', 'planet', 'dwarf planet',
  'asteroid', 'moon', 'variable star', 'multiple star'
];
var CATALOG_HEADER_SIZE = 20;
var TYPE_HIDDEN = 1;
var REFERENCE = 2;
var MAX_BUILTIN_ID = 0x7FFF;
var MAX_REFERENCE_INDEX = 511;
var BODY_KINDS = {sun: 0, moon: 1, planet: 2, pluto: 3, minor: 4};
var PROVIDERS = {fixed: 0, solar_system: 1};
var CATALOG_FLAGS = {bypass_filters: 1, fast_mover: 2};
var HIDDEN_BY_DEFAULT = 4;
var UNKNOWN_MAGNITUDE = -32768;

function utf8(text) {
  var encoded = unescape(encodeURIComponent(text));
  var bytes = [];
  for (var i = 0; i < encoded.length; ++i) bytes.push(encoded.charCodeAt(i));
  return bytes;
}

/* Python's round(): halves go to the even neighbour. */
function roundHalfEven(value) {
  var floor = Math.floor(value);
  var diff = value - floor;
  if (diff < 0.5) return floor;
  if (diff > 0.5) return floor + 1;
  return floor % 2 === 0 ? floor : floor + 1;
}

function fnv1a(bytes, start) {
  var sum = start === undefined ? 0x811C9DC5 : start;
  for (var i = 0; i < bytes.length; ++i) sum = Math.imul(sum ^ bytes[i], 0x01000193) >>> 0;
  return sum >>> 0;
}

/* Comma-separated rows with double-quoted fields; header row first. */
function parseCsv(text) {
  var rows = [], row = [], field = '', quoted = false, i = 0;
  for (; i < text.length; ++i) {
    var c = text[i];
    if (quoted) {
      if (c === '"' && text[i + 1] === '"') { field += '"'; ++i; }
      else if (c === '"') quoted = false;
      else field += c;
    } else if (c === '"') {
      quoted = true;
    } else if (c === ',') {
      row.push(field); field = '';
    } else if (c === '\n' || c === '\r') {
      if (c === '\r' && text[i + 1] === '\n') ++i;
      row.push(field); field = '';
      if (row.length > 1 || row[0] !== '') rows.push(row);
      row = [];
    } else {
      field += c;
    }
  }
  if (field !== '' || row.length) { row.push(field); rows.push(row); }
  return rows;
}

function readCatalog(text) {
  var metadata = {}, data = [];
  (text.replace(/^﻿/, '').match(/[^\n]*\n|[^\n]+/g) || []).forEach(function(line) {
    if (line[0] === '#') {
      var at = line.indexOf(':');
      var key = line.slice(1, at < 0 ? 0 : at).trim();
      var value = at < 0 ? '' : line.slice(at + 1).trim();
      if (at < 0 || !value) throw new Error('invalid metadata line ' + line.trim());
      if (key in metadata) throw new Error('duplicate metadata ' + key);
      metadata[key] = value;
    } else {
      data.push(line);
    }
  });
  ['title', 'short_title', 'provider'].forEach(function(key) {
    if (!metadata[key]) throw new Error('missing ' + key + ' metadata');
  });
  if (!(metadata.provider in PROVIDERS)) throw new Error('unknown provider ' + metadata.provider);
  if (utf8(metadata.title).length > 39 || utf8(metadata.short_title).length > 23) {
    throw new Error('title too long');
  }
  var table = parseCsv(data.join(''));
  if (table.length < 2 || table.length > 65536) throw new Error('catalog must contain 1 to 65535 objects');
  var names = table[0];
  var rows = table.slice(1).map(function(cells, n) {
    if (cells.length !== names.length) throw new Error('malformed row ' + (n + 1));
    var row = {};
    names.forEach(function(name, i) { row[name] = cells[i]; });
    return row;
  });
  return {metadata: metadata, rows: rows};
}

function number(value, label, minimum, maximum, fallback) {
  if (!value && fallback !== undefined) return fallback;
  var result = value.trim() === '' ? NaN : Number(value);
  if (!isFinite(result) || result < minimum || result > maximum) {
    throw new Error(label + ' must be between ' + minimum + ' and ' + maximum);
  }
  return result;
}

function pack(parts) {
  /* parts: [size, signed, value] little-endian. */
  var out = [];
  parts.forEach(function(part) {
    var value = part[1], size = part[0];
    for (var i = 0; i < size; ++i) {
      out.push(Math.floor(value / Math.pow(2, 8 * i)) & 0xFF);
    }
  });
  return out;
}

/* A reference record: `ref` is "catalogId:index" of an object of a built-in catalog. The number is
 * the one of a favorite (favorites.js encodeRef); the watch reads everything else from there. */
function referenceRecord(ref, n) {
  var match = /^([0-9]{1,5}):([0-9]{1,3})$/.exec(ref);
  var catalogId = match ? Number(match[1]) : 0, index = match ? Number(match[2]) : 0;
  if (!catalogId || catalogId > MAX_BUILTIN_ID || index > MAX_REFERENCE_INDEX) {
    throw new Error('invalid reference ' + ref + ' in row ' + (n + 1));
  }
  return pack([[4, catalogId + index * 0x8000], [4, 0], [4, 0], [2, 0], [1, 0], [1, REFERENCE], [4, 0]]);
}

/* A fixed catalog may have a `ref` column, which tools/build_catalogs.py does not know (phone lists
 * only): a row with a value there is a reference and its other columns are ignored.
 * Returns {provider, flags, title, shortTitle, blob (byte array), checksum}. */
function encodeCatalog(text) {
  var parsed = readCatalog(text), metadata = parsed.metadata, rows = parsed.rows;
  var strings = [0], offsets = {'': 0};
  function intern(value) {
    value = (value || '').trim();
    if (value.indexOf('\0') !== -1) throw new Error('NUL in a string');
    if (!(value in offsets)) {
      var encoded = utf8(value).concat([0]);
      if (strings.length + encoded.length > 65535) throw new Error('string table exceeds 65535 bytes');
      offsets[value] = strings.length;
      strings = strings.concat(encoded);
    }
    return offsets[value];
  }
  var flags = 0;
  (metadata.flags || '').split(/[\s,]+/).filter(Boolean).forEach(function(name) {
    if (!(name in CATALOG_FLAGS)) throw new Error('unknown catalog flag ' + name);
    flags |= CATALOG_FLAGS[name];
  });
  var hiddenTypes = 0;
  (metadata.hide_types || '').split(/[\s,]+/).filter(Boolean).forEach(function(name) {
    if (!(name in OBJECT_TYPES)) throw new Error('unknown object type ' + name + ' in hide_types');
    hiddenTypes |= 1 << OBJECT_TYPES[name];
  });
  var visibility = metadata['default'] || 'shown';
  if (visibility !== 'shown' && visibility !== 'hidden') throw new Error('unknown default ' + visibility);
  if (visibility === 'hidden') flags |= HIDDEN_BY_DEFAULT;
  var title = intern(metadata.title), shortTitle = intern(metadata.short_title);
  var fixed = metadata.provider === 'fixed';
  var records = [], seen = {};
  rows.forEach(function(row, n) {
    var ref = (row.ref || '').trim();
    if (ref) {
      if (!fixed) throw new Error('only a fixed catalog can hold references');
      if (seen['ref ' + ref]) throw new Error('duplicate reference ' + ref);
      seen['ref ' + ref] = true;
      records = records.concat(referenceRecord(ref, n));
      return;
    }
    var id = (row.id || '').trim(), name = (row.name || '').trim();
    if (utf8(id).length > 31 || utf8(name).length > 63) throw new Error('ID or name too long in row ' + (n + 1));
    if (OBJECT_TYPE_LABELS.indexOf(name.toLowerCase()) !== -1) {
      throw new Error('name ' + name + ' in row ' + (n + 1) + ' is an object type label');
    }
    var identity = (id || name).toLowerCase();
    if (!identity || seen[identity]) throw new Error('missing or duplicate object ID/name ' + identity);
    seen[identity] = true;
    var idOffset = intern(id), nameOffset = intern(name);
    if (fixed) {
      var ra = number(row.ra_deg || '', 'ra_deg', 0, 360);
      if (ra === 360) throw new Error('right ascension must be less than 360');
      var dec = number(row.dec_deg || '', 'dec_deg', -90, 90);
      var pmRa = number(row.pm_ra_mas_yr || '', 'pm_ra_mas_yr', -32768, 32767, 0);
      var pmDec = number(row.pm_dec_mas_yr || '', 'pm_dec_mas_yr', -32768, 32767, 0);
      var mag = number(row.mag || '', 'mag', -327.67, 327.67, UNKNOWN_MAGNITUDE / 100);
      var type = (row.type || '').trim();
      if (!(type in OBJECT_TYPES)) throw new Error('unknown object type ' + type);
      var hideType = (row.hide_type || '').trim();
      if (hideType !== '' && hideType !== '1') throw new Error('hide_type must be 1 or blank in row ' + (n + 1));
      if (hideType === '1' && !name) throw new Error('row ' + (n + 1) + ' hides its type but has no name');
      records = records.concat(pack([
        [4, roundHalfEven(ra * 3600000) + 4294967296 * (ra < 0 ? 1 : 0)],
        [4, roundHalfEven(dec * 3600000) + (dec < 0 ? 4294967296 : 0)],
        [2, roundHalfEven(pmRa) + (pmRa < 0 ? 65536 : 0)],
        [2, roundHalfEven(pmDec) + (pmDec < 0 ? 65536 : 0)],
        [2, roundHalfEven(mag * 100) + (mag < 0 ? 65536 : 0)],
        [1, OBJECT_TYPES[type]], [1, hideType === '1' ? TYPE_HIDDEN : 0], [2, idOffset], [2, nameOffset]]));
    } else {
      var kind = (row.kind || '').trim();
      if (!(kind in BODY_KINDS)) throw new Error('unknown body kind ' + kind);
      var index = number(row.index || '', 'index', 0, 255);
      if (Math.floor(index) !== index) throw new Error('body index must be an integer');
      var bodyType = (row.type || '').trim();
      if (!(bodyType in OBJECT_TYPES)) throw new Error('unknown object type ' + bodyType);
      records = records.concat(pack([[1, BODY_KINDS[kind]], [1, index], [2, idOffset], [2, nameOffset],
                                     [1, OBJECT_TYPES[bodyType]], [4, 0], [4, 0], [1, 0]]));
    }
  });
  var recordSize = fixed ? 20 : 16;
  var header = pack([[2, rows.length], [2, recordSize], [4, CATALOG_HEADER_SIZE],
                     [4, CATALOG_HEADER_SIZE + records.length], [2, title], [2, shortTitle],
                     [2, hiddenTypes], [2, 0]]);
  var blob = header.concat(records, strings);
  return {provider: PROVIDERS[metadata.provider], flags: flags, title: metadata.title,
          shortTitle: metadata.short_title, blob: blob, checksum: fnv1a(blob)};
}

module.exports = {encodeCatalog: encodeCatalog, fnv1a: fnv1a, utf8: utf8,
                  OBJECT_TYPES: OBJECT_TYPES, OBJECT_TYPE_LABELS: OBJECT_TYPE_LABELS};
