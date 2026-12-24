/* Parser for the text of a custom list (DESIGN.md section 8.8). One self-contained function: the
 * settings page gets it through toString (Clay userData) for its live status, so it must not use
 * anything outside its own body, and its source must not hold "$" followed by "$", "&", a quote or
 * a backquote (Clay builds the page with String.replace). ES5 only.
 *
 * context: {catalogs: catalog_index.json catalogs, types: the object type names (an object),
 *           typeLabels: [label], maxObjects,
 *           ngc(prefix, number) -> {id, name, ra, dec, mag, type, hide} or null (optional: the
 *           page has no NGC/IC data and accepts every number in range)}
 * Besides its own format it reads the observing lists of SkySafari (.skylist), Telescopius (CSV) and
 * Stellarium (JSON); section 8.8 describes them.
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

  /* A line separated by tabs, commas or semicolons, with optional double-quoted fields, or null if
   * a quote is open. */
  function split(line) {
    var delimiter = line.indexOf('\t') !== -1 ? '\t' :
      line.split(';').length > line.split(',').length ? ';' : ',';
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

  /* Lower case, without a "(j2000)" at the end; "RA (deg)" is ra_deg. */
  var COLUMNS = {
    id: 'id', designation: 'id', object: 'id', 'catalogue entry': 'id', name: 'name',
    'familiar name': 'name', 'alternative entries': 'others',
    ra: 'ra', ra_deg: 'raDegrees', raj2000: 'ra', 'right ascension': 'ra', ra_hours: 'raHours',
    dec: 'dec', dec_deg: 'dec', de: 'dec', dej2000: 'dec', declination: 'dec',
    pm_ra_mas_yr: 'pmRa', pm_dec_mas_yr: 'pmDec', mag: 'mag', vmag: 'mag', magnitude: 'mag',
    magnitudes: 'mag', type: 'type', 'object type': 'type', hide_type: 'hideType'
  };

  /* The column names if `fields` is a header row, else null. */
  function header(fields) {
    var names = fields.map(function(field) {
      var key = field.toLowerCase().replace(/\s*\(j2000(\.0)?\)$/, '')
        .replace(/^(ra|dec)\s*\((deg|hours)\)$/, '$1_$2');
      return has.call(COLUMNS, key) ? COLUMNS[key] : '';
    });
    var allKnown = fields.every(function(field, i) { return !field || names[i]; });
    var positions = /\bra(Degrees|Hours)?\b/.test(names.join()) && names.indexOf('dec') !== -1;
    if (names.indexOf('id') === -1 && names.indexOf('name') === -1) return null;
    return allKnown || positions ? names : null;
  }

  /* Curly quotes, primes, degree signs and dashes to plain characters. A file in the old Mac encoding
   * has its degree sign and apostrophe read as other letters, or as U+FFFD. */
  function plain(value) {
    return value.replace(/[\u00D5\u0150\uFFFD](?=')/g, '').replace(/[\u00A1\u0104\uFFFD]/g, 'd')
      .replace(/[\u2010-\u2015\u2212\uFE63\uFF0D]/g, '-')
      .replace(/[\u2018\u2019\u2032\u00B4]/g, "'").replace(/[\u201C\u201D\u2033]/g, '"')
      .replace(/''/g, '"').replace(/"+/g, '"').replace(/[\u00B0\u00BA\u02DA]/g, 'd').replace(/\u00A0/g, ' ')
      .replace(/^([+-]?[0-9]+),([0-9]+)$/, '$1.$2').trim().toLowerCase();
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

  /* Degrees: a sexagesimal value is hours, a decimal number is degrees unless `inHours`. */
  function rightAscension(value, inHours) {
    var s = plain(value);
    var degrees = decimal(s.replace(/\s*d$/, ''));
    if (inHours) degrees *= 15;
    if (isNaN(degrees)) {
      var m = /^\+?([0-9]+(?:\.[0-9]+)?)(?:\s*hr?\s*|\s*:\s*|\s+)(?:([0-9]+(?:\.[0-9]+)?)(?:\s*m(?:in\.?)?\s*|\s*'\s*|\s*:\s*|\s+|$)(?:([0-9]+(?:\.[0-9]+)?)\s*[s"]?)?)?$/.exec(s);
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

  /* The type names of other programs. */
  function objectType(value) {
    var type = value.toLowerCase().replace(/[\s-]+/g, '_');
    if (has.call(context.types, type)) return type;
    if (/planetary/.test(type)) return 'planetary_nebula';
    if (/globular/.test(type)) return 'globular_cluster';
    if (/open_cluster|star_cluster/.test(type)) return 'open_cluster';
    if (/galax/.test(type)) return 'galaxy';
    if (/nebula|supernova|hii_region/.test(type)) return 'nebula';
    if (/asterism/.test(type)) return 'asterism';
    if (/(double|triple|multiple)_star|binary/.test(type)) return 'double_star';
    if (/variable/.test(type)) return 'variable_star';
    return '';
  }

  /* `imported`: a row of another program, whose extra values never refuse the object. */
  function ownObject(cell, imported) {
    var id = cell.id || '', name = cell.name || '';
    if (context.typeLabels.indexOf(name.toLowerCase()) !== -1) name = '';
    if (!id && !name) throw 'no ID or name';
    if (byteLength(id) > 31) throw 'ID too long';
    if (byteLength(name) > 63) throw 'name too long';
    var type = objectType(cell.type || 'other') || (imported ? 'other' : '');
    if (!type) throw 'unknown type "' + cell.type + '"';
    var hideType = cell.hideType || '';
    if (hideType && hideType !== '1') throw 'hide_type must be 1 or blank';
    if (hideType && !name) throw 'hide_type needs a name';
    var row = {id: id, name: name, ra: rightAscension(cell.ra, cell.inHours),
               dec: declination(cell.dec), type: type, hideType: hideType};
    var mag = cell.mag;
    if (mag && imported) {
      // Of several magnitudes ("4.7, 5.5" or "7.9-8.7"), the first.
      if (isNaN(decimal(plain(mag)))) mag = (/^-?[0-9]+(\.[0-9]+)?(?![0-9.])/.exec(plain(mag)) || [''])[0];
      if (!(Math.abs(decimal(plain(mag))) < 90)) mag = '';
    }
    if (mag) row.mag = bounded(mag, 'magnitude', 327.67, -327.67);
    if (cell.pmRa) row.pmRa = bounded(cell.pmRa, 'pm_ra_mas_yr', 32767, -32768);
    if (cell.pmDec) row.pmDec = bounded(cell.pmDec, 'pm_dec_mas_yr', 32767, -32768);
    return {key: normalize(id || name), row: row};
  }

  /* A row of another program: the first of its names (cell.names) that is a known object, else an
   * own object at the given position. */
  function importedObject(cell) {
    var names = cell.names.filter(function(name) { return name; });
    if (!names.length) throw 'no ID or name';
    var problem = '';
    for (var i = 0; i < names.length; ++i) {
      try {
        return reference(names[i]);
      } catch (error) {
        if (typeof error !== 'string') throw error;
        problem = problem || error;
      }
    }
    if (!cell.ra || !cell.dec) throw problem;
    return ownObject(cell, true);
  }

  /* The objects of a SkySafari list: a block of "Key=value" lines each; keys can repeat. */
  function skySafari(lines) {
    var cells = [], cell = null, ids = [], names = [];
    lines.forEach(function(line, n) {
      var at = line.indexOf('=');
      var key = line.slice(0, at).trim(), value = line.slice(at + 1).trim();
      if (key === 'SkyObject') {
        cell = {place: 'line ' + (n + 1), inHours: true};
        ids = [];
        names = [];
      } else if (!cell) {
        return;
      } else if (key === 'CatalogNumber') {
        if (!/^[0-9]+$/.test(value)) ids.push(value);   // a periodic comet's bare number
      } else if (key === 'CommonName') {
        names.push(value);
      } else if (key === 'EndObjectRA') {
        cell.ra = value;
      } else if (key === 'EndObjectDec') {
        cell.dec = value;
      } else if (key === 'EndObject') {
        // A Greek letter is written "$b2 Cyg": prefer a name that reads well.
        ids.sort(function(a, b) { return /^[$]/.test(a) - /^[$]/.test(b); });
        cell.names = ids.concat(names);
        cell.id = ids[0] || '';
        cell.name = names[0] || '';
        cells.push(cell);
        cell = null;
      }
    });
    return cells;
  }

  /* The objects of all lists in a Stellarium observing list file, or null if it is not one. */
  function stellarium(source) {
    var lists, cells = [];
    try {
      lists = JSON.parse(source).observingLists;
    } catch (error) {
      return null;
    }
    if (!lists || typeof lists !== 'object') return null;
    Object.keys(lists).forEach(function(key) {
      var found = lists[key] && lists[key].objects;
      (Array.isArray(found) ? found : []).forEach(function(object) {
        var text = function(field) {
          var value = object && object[field];
          return typeof value === 'string' || typeof value === 'number' ? String(value).trim() : '';
        };
        cells.push({place: 'object ' + (cells.length + 1), names: [text('designation')],
                    id: text('designation'), ra: text('ra'), dec: text('dec'),
                    mag: text('magnitude'), type: text('objtype')});
      });
    });
    return cells;
  }

  /* Control characters and lone surrogates cannot be stored in a catalog. */
  var clean = String(text).replace(/^\uFEFF/, '')
    .replace(/[\u0000-\u0008\u000B\u000C\u000E-\u001F]/g, ' ')
    .replace(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[\uD800-\uDFFF]/g,
             function(found) { return found.length === 2 ? found : '\uFFFD'; });
  var lines = clean.split(/\r\n|\r|\n|\u2028|\u2029/);
  var names = null, first = true, foreign = false, skipped = 0, full = '', hours = 0, decimals = 0, program = '';

  /* Adds what `make` returns ({key, row}, or null for no object). False once the list is full. */
  function add(place, make) {
    try {
      var made = make();
      if (!made) return true;
      if (seen[made.key]) throw 'duplicate of ' + seen[made.key];
      if (objects.length >= context.maxObjects) {
        full = place;
        return false;
      }
      seen[made.key] = place;
      objects.push(made.row);
    } catch (error) {
      if (typeof error !== 'string') throw error;
      skipped += 1;
      if (errors.length < MAX_ERRORS) errors.push(place + ': ' + error.slice(0, 120));
    }
    return true;
  }

  /* Whether `fields` are a name and a position, the list format of AstroHopper. */
  function nameAndPosition(fields) {
    if (fields.length !== 3) return false;
    try {
      rightAscension(fields[1]);
      declination(fields[2]);
      return true;
    } catch (error) {
      return false;
    }
  }

  /* The object of one line of a table; null for the header row. */
  function tableRow(line) {
    var fields = split(line);
    if (!fields) throw 'unmatched quote';
    // The header is the first row, or a row with position columns below titles.
    if (!names && !objects.length) {
      var found = header(fields);
      if (found && (first || found.indexOf('dec') !== -1)) {
        names = found;
        foreign = fields.some(function(field, i) { return field && !names[i]; });
        if (names.indexOf('others') !== -1) program = 'Telescopius';
        skipped = 0;
        errors.length = 0;
        return null;
      }
      first = false;
    }
    var columns = names || (nameAndPosition(fields) ? ['id', 'ra', 'dec'] :
                            ['id', 'name', 'ra', 'dec', 'mag', 'type']);
    var cell = {};
    if (fields.length === 1) {
      cell.id = fields[0];
    } else {
      fields.forEach(function(field, i) {
        if (i < columns.length) {
          if (columns[i] && !cell[columns[i]]) cell[columns[i]] = field;
        } else if (field && !foreign) {
          throw 'too many columns';
        }
      });
    }
    if (cell.raHours) cell.inHours = true;
    var degrees = cell.raDegrees;
    cell.ra = cell.ra || cell.raHours || degrees;
    if (foreign) {
      cell.names = [cell.id, cell.others, cell.name].join(',').split(',').map(function(name) {
        return name.trim();
      });
      return importedObject(cell);
    }
    if (!cell.ra && !cell.dec) {
      if (!cell.id && !cell.name) throw 'no ID or name';
      return reference(cell.id || cell.name);
    }
    if (!cell.ra) throw 'Dec without RA';
    if (!cell.dec) throw 'RA without Dec';
    var made = ownObject(cell);
    if (!degrees && !cell.inHours && !isNaN(decimal(plain(cell.ra)))) {
      decimals += 1;
      if (made.row.ra < 24) hours += 1;
    }
    return made;
  }

  var cells = null;
  if (/^\s*SkySafariObservingListVersion\s*=/.test(clean)) {
    program = 'SkySafari';
    cells = skySafari(lines);
  } else if (/^\s*\{/.test(clean)) {
    cells = stellarium(clean);
    if (!cells) return {objects: [], status: ['0 objects', 'not a Stellarium observing list']};
    program = 'Stellarium';
  }
  if (cells) {
    cells.every(function(cell) {
      return add(cell.place, function() { return importedObject(cell); });
    });
  }
  for (var n = 0; !cells && n < lines.length; ++n) {
    var line = lines[n], place = 'line ' + (n + 1);
    if (!line.trim() || line.trim().charAt(0) === '#') continue;
    // A quoted note of a Telescopius export can span lines.
    for (var end = n + 1; program && !split(line) && end < lines.length && end < n + 50; ++end) {
      line += ' ' + lines[end];
      if (split(line)) n = end;
    }
    if (!add(place, tableRow.bind(null, line))) break;
  }
  var count = objects.length + (objects.length === 1 ? ' object' : ' objects');
  if (program) count += ' (' + program + ' list)';
  if (skipped) count += ', ' + skipped + (skipped === 1 ? ' line skipped' : ' lines skipped');
  var status = [count];
  if (decimals >= 5 && hours === decimals) {
    status.push('Every RA is below 24. If these are hours, name the column ra_hours');
  }
  status = status.concat(errors);
  if (skipped > errors.length) status.push('and ' + (skipped - errors.length) + ' more');
  if (full) status.push(full + ': only the first ' + context.maxObjects + ' objects are used');
  return {objects: objects, status: status};
}

module.exports = parseList;
