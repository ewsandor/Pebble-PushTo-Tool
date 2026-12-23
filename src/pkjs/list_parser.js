/* Parser for the text of a custom list (DESIGN.md section 8.8). One self-contained function: the
 * settings page gets it through toString (Clay userData) for its live status, so it must not use
 * anything outside its own body, and its source must not hold "$" followed by "$", "&", a quote or
 * a backquote (Clay builds the page with String.replace). ES5 only.
 *
 * context: {catalogs: catalog_index.json catalogs, types: the object type names (an object),
 *           typeLabels: [label], maxObjects,
 *           ngc(prefix, number) -> {id, name, ra, dec, mag, type, hide} or null (optional: the
 *           page has no NGC/IC data and accepts every number in range)}
 * Returns {objects: [{ref} or {id, name, ra, dec, pmRa, pmDec, mag, type, hideType}],
 *          status: [text]}: the count first, then one text per skipped line. */
'use strict';

function parseList(text, context) {
  var MAX_ERRORS = 20;
  var LAST_NUMBER = {ngc: 7840, ic: 5386};
  var has = Object.prototype.hasOwnProperty;
  var objects = [], errors = [], seen = Object.create(null);
  var byId = Object.create(null), byName = Object.create(null), caldwell = null;

  /* Case, spaces, leading zeros and curly apostrophes do not matter in a reference. */
  function normalize(value) {
    return String(value).toLowerCase().replace(/[\u2018\u2019\u2032]/g, "'").replace(/\s+/g, '')
      .replace(/(^|[^0-9.])0+([0-9])/g, '$1$2');
  }

  context.catalogs.forEach(function(catalog) {
    if (catalog.slug === 'caldwell') caldwell = catalog;
    catalog.objects.forEach(function(object, index) {
      var hit = {ref: catalog.id + ':' + index, id: object[0], key: normalize(object[0])};
      if (!byId[hit.key]) byId[hit.key] = hit;
      if (!object[1]) return;
      var name = normalize(object[1]);
      (byName[name] = byName[name] || []).push(hit);
    });
  });

  function byteLength(value) { return unescape(encodeURIComponent(value)).length; }

  /* A comma or tab separated line with optional double-quoted fields, or null if a quote is open. */
  function split(line) {
    var delimiter = line.indexOf('\t') === -1 ? ',' : '\t';
    var fields = [], field = '', quoted = false, i, c;
    for (i = 0; i < line.length; ++i) {
      c = line.charAt(i);
      if (quoted) {
        if (c === '"' && line.charAt(i + 1) === '"') { field += '"'; ++i; }
        else if (c === '"') quoted = false;
        else field += c;
      } else if (c === '"' && field.trim() === '') {
        quoted = true;
        field = '';
      } else if (c === delimiter) {
        fields.push(field.trim());
        field = '';
      } else {
        field += c;
      }
    }
    fields.push(field.trim());
    return quoted ? null : fields;
  }

  var COLUMNS = {id: 'id', name: 'name', ra: 'ra', ra_deg: 'ra', dec: 'dec', dec_deg: 'dec',
                 pm_ra_mas_yr: 'pmRa', pm_dec_mas_yr: 'pmDec', mag: 'mag', type: 'type',
                 hide_type: 'hideType'};

  /* The column names if `fields` is a header row, else null. */
  function header(fields) {
    var names = fields.map(function(field) {
      var key = field.toLowerCase();
      return has.call(COLUMNS, key) ? COLUMNS[key] : '';
    });
    var allKnown = fields.every(function(field, i) { return !field || names[i]; });
    var positions = names.indexOf('ra') !== -1 && names.indexOf('dec') !== -1;
    if (names.indexOf('id') === -1 && names.indexOf('name') === -1) return null;
    return allKnown || positions ? names : null;
  }

  /* Curly quotes, primes, degree signs and dashes to plain characters. */
  function plain(value) {
    return value.replace(/[\u2010-\u2015\u2212\uFE63\uFF0D]/g, '-')
      .replace(/[\u2018\u2019\u2032\u00B4]/g, "'").replace(/[\u201C\u201D\u2033]/g, '"')
      .replace(/''/g, '"').replace(/[\u00B0\u00BA\u02DA]/g, 'd').replace(/\u00A0/g, ' ')
      .trim().toLowerCase();
  }

  function decimal(value) {
    return /^[+-]?([0-9]+(\.[0-9]*)?|\.[0-9]+)(e[+-]?[0-9]+)?$/.test(value) ? Number(value) : NaN;
  }

  /* [whole, minutes, seconds] of a sexagesimal value to a number, or NaN. */
  function sexagesimal(parts) {
    var whole = Number(parts[0]), minutes = Number(parts[1] || 0), seconds = Number(parts[2] || 0);
    if (parts[1] !== undefined && whole % 1) return NaN;
    if (parts[2] !== undefined && minutes % 1) return NaN;
    if (minutes >= 60 || seconds >= 60) return NaN;
    return whole + minutes / 60 + seconds / 3600;
  }

  /* Degrees: a decimal number is degrees, a sexagesimal value is hours. */
  function rightAscension(value) {
    var s = plain(value);
    var degrees = decimal(s.replace(/\s*d$/, ''));
    if (isNaN(degrees)) {
      var m = /^\+?([0-9]+(?:\.[0-9]+)?)(?:\s*h\s*|\s*:\s*|\s+)(?:([0-9]+(?:\.[0-9]+)?)(?:\s*m\s*|\s*'\s*|\s*:\s*|\s+|$)(?:([0-9]+(?:\.[0-9]+)?)\s*[s"]?)?)?$/.exec(s);
      if (!m) throw 'RA not understood';
      var hours = sexagesimal(m.slice(1));
      if (!(hours < 24)) throw 'RA out of range';
      degrees = hours * 15;
    }
    if (!(degrees >= 0 && degrees < 360)) throw 'RA out of range';
    return degrees;
  }

  function declination(value) {
    var s = plain(value);
    var degrees = decimal(s.replace(/\s*d$/, ''));
    if (isNaN(degrees)) {
      var m = /^([+-])?\s*([0-9]+(?:\.[0-9]+)?)(?:\s*d\s*|\s*:\s*|\s+)(?:([0-9]+(?:\.[0-9]+)?)(?:\s*[m']\s*|\s*:\s*|\s+|$)(?:([0-9]+(?:\.[0-9]+)?)\s*[s"]?)?)?$/.exec(s);
      if (!m) throw 'Dec not understood';
      degrees = sexagesimal(m.slice(2)) * (m[1] === '-' ? -1 : 1);
      if (isNaN(degrees)) throw 'Dec out of range';
    }
    if (!(degrees >= -90 && degrees <= 90)) throw 'Dec out of range';
    return degrees;
  }

  function bounded(value, label, limit, minimum) {
    var result = decimal(plain(value));
    if (!(result >= minimum && result <= limit)) throw label + ' out of range';
    return result;
  }

  /* The known object a name or ID stands for, as a row. */
  function reference(value) {
    var key = normalize(value), found = null, match;
    match = /^(?:caldwell|c)([0-9]+)$/.exec(key);
    if (match) {
      var object = caldwell && caldwell.objects[Number(match[1]) - 1];
      if (!object) throw 'no Caldwell object ' + match[1];
      return {key: normalize(object[0]), row: {ref: caldwell.id + ':' + (Number(match[1]) - 1)}};
    }
    key = key.replace(/^messier(?=[0-9])/, 'm');
    found = byId[key];
    if (!found && byName[key]) {
      var ids = [];
      byName[key].forEach(function(hit) {
        if (ids.indexOf(hit.id) === -1) ids.push(hit.id);
      });
      if (ids.length > 1) throw '"' + value + '" is ambiguous: use ' + ids.join(' or ');
      found = byName[key][0];
    }
    if (found) return {key: found.key, row: {ref: found.ref}};
    match = /^(ngc|ic)([0-9]+)$/.exec(key);
    if (match) {
      var prefix = match[1].toUpperCase(), number = Number(match[2]);
      var id = prefix + ' ' + number, record = null;
      if (number >= 1 && number <= LAST_NUMBER[match[1]]) {
        record = context.ngc ? context.ngc(prefix, number) : {id: id};
      }
      if (!record) throw id + ' is not in the NGC/IC catalog';
      return {key: key, row: {id: id, name: record.name || '', ra: record.ra, dec: record.dec,
                              mag: record.mag, type: record.type, hideType: record.hide}};
    }
    if (/^[0-9]+$/.test(key)) throw 'write NGC ' + value + ' or IC ' + value + ', not a bare number';
    throw 'unknown object "' + value + '"';
  }

  function ownObject(cell) {
    var id = cell.id || '', name = cell.name || '';
    if (context.typeLabels.indexOf(name.toLowerCase()) !== -1) name = '';
    if (!id && !name) throw 'no ID or name';
    if (byteLength(id) > 31) throw 'ID too long';
    if (byteLength(name) > 63) throw 'name too long';
    var type = (cell.type || 'other').toLowerCase();
    if (!has.call(context.types, type)) throw 'unknown type "' + type + '"';
    var hideType = cell.hideType || '';
    if (hideType && hideType !== '1') throw 'hide_type must be 1 or blank';
    if (hideType && !name) throw 'hide_type needs a name';
    var row = {id: id, name: name, ra: rightAscension(cell.ra), dec: declination(cell.dec),
               type: type, hideType: hideType};
    if (cell.mag) row.mag = bounded(cell.mag, 'magnitude', 327.67, -327.67);
    if (cell.pmRa) row.pmRa = bounded(cell.pmRa, 'pm_ra_mas_yr', 32767, -32768);
    if (cell.pmDec) row.pmDec = bounded(cell.pmDec, 'pm_dec_mas_yr', 32767, -32768);
    return {key: normalize(id || name), row: row};
  }

  /* Control characters and lone surrogates cannot be stored in a catalog. */
  var clean = String(text).replace(/^\uFEFF/, '')
    .replace(/[\u0000-\u0008\u000B\u000C\u000E-\u001F]/g, ' ')
    .replace(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[\uD800-\uDFFF]/g,
             function(found) { return found.length === 2 ? found : '\uFFFD'; });
  var lines = clean.split(/\r\n|\r|\n|\u2028|\u2029/);
  var names = null, first = true, skipped = 0, full = 0;
  for (var n = 0; n < lines.length; ++n) {
    var line = lines[n];
    if (!line.trim() || line.trim().charAt(0) === '#') continue;
    try {
      var fields = split(line);
      if (!fields) throw 'unmatched quote';
      if (first) {
        first = false;
        names = header(fields);
        if (names) continue;
      }
      var columns = names || ['id', 'name', 'ra', 'dec', 'mag', 'type'];
      var cell = {};
      if (fields.length === 1) {
        cell.id = fields[0];
      } else {
        fields.forEach(function(field, i) {
          if (i < columns.length) {
            if (columns[i]) cell[columns[i]] = field;
          } else if (field) {
            throw 'too many columns';
          }
        });
      }
      var made;
      if (cell.ra || cell.dec) {
        if (!cell.ra) throw 'Dec without RA';
        if (!cell.dec) throw 'RA without Dec';
        made = ownObject(cell);
      } else {
        if (!cell.id && !cell.name) throw 'no ID or name';
        made = reference(cell.id || cell.name);
      }
      if (seen[made.key]) throw 'duplicate of line ' + seen[made.key];
      if (objects.length >= context.maxObjects) {
        full = n + 1;
        break;
      }
      seen[made.key] = n + 1;
      objects.push(made.row);
    } catch (error) {
      if (typeof error !== 'string') throw error;
      skipped += 1;
      if (errors.length < MAX_ERRORS) errors.push('line ' + (n + 1) + ': ' + error.slice(0, 120));
    }
  }
  var count = objects.length + (objects.length === 1 ? ' object' : ' objects');
  if (skipped) count += ', ' + skipped + (skipped === 1 ? ' line skipped' : ' lines skipped');
  var status = [count].concat(errors);
  if (skipped > errors.length) status.push('and ' + (skipped - errors.length) + ' more');
  if (full) {
    status.push('line ' + full + ': only the first ' + context.maxObjects + ' objects are used');
  }
  return {objects: objects, status: status};
}

module.exports = parseList;
