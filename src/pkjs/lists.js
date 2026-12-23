/* Custom lists (DESIGN.md section 8.8): the phone keeps the text of up to four lists and installs
 * the shown ones as phone catalogs 0x8001 to 0x8004. The records are rebuilt from the text at
 * every start, because an app update can move built-in objects. */
'use strict';

var blob = require('./catalog_blob');
var ngcModule = require('./ngc');
var parseList = require('./list_parser');
var sampleLists = require('./sample_lists');

var STORE_KEY = 'pebble-pushto-tool.lists.v1';
var FIRST_ID = 0x8001;
var LIST_COUNT = 4;
var MAX_OBJECTS = 250;
var MAX_BYTES = 16384;   // one cache slot on the watch
var NAME_BYTES = 23;

function emptyList() { return {name: '', shown: 0, text: '', installed: false, status: []}; }

/* Trimmed, without control characters, at most NAME_BYTES of UTF-8 (whole characters). */
function cleanName(name) {
  var characters = String(name).replace(/[\u0000-\u001F\u2028\u2029]/g, ' ').trim()
    .match(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[\s\S]/g) || [];
  var out = '', size = 0;
  for (var i = 0; i < characters.length; ++i) {
    var c = /^[\uD800-\uDFFF]$/.test(characters[i]) ? '\uFFFD' : characters[i];
    size += blob.utf8(c).length;
    if (size > NAME_BYTES) break;
    out += c;
  }
  return out.trim();
}

function csvField(value) {
  return '"' + String(value === undefined || value === null ? '' : value).replace(/"/g, '""') + '"';
}

/* The CSV catalog_blob.js takes. */
function toCsv(title, objects) {
  var columns = ['id', 'name', 'ra', 'dec', 'pmRa', 'pmDec', 'mag', 'type', 'hideType', 'ref'];
  return ['# title: ' + title, '# short_title: ' + title, '# provider: fixed',
          '# flags: bypass_filters',
          'id,name,ra_deg,dec_deg,pm_ra_mas_yr,pm_dec_mas_yr,mag,type,hide_type,ref']
    .concat(objects.map(function(object) {
      return columns.map(function(column) { return csvField(object[column]); }).join(',');
    })).join('\n') + '\n';
}

/* What parseList() needs besides the text. `ngc` is left out on the settings page. */
function parserContext(index) {
  return {catalogs: index.catalogs, types: blob.OBJECT_TYPES, typeLabels: blob.OBJECT_TYPE_LABELS,
          maxObjects: MAX_OBJECTS};
}

/* services: {storage: localStorage-like, catalogs: createPhoneCatalogs(), index:
 * catalog_index.json, ngcData: ngc.json, log(text)} */
function createLists(services) {
  var unreadable = false;
  var untouched = false;   // nothing saved yet: the samples, which an app update may change
  var lists = load();

  function load() {
    var result = [];
    var saved = null;
    var stored = services.storage.getItem(STORE_KEY);
    if (!stored) {
      untouched = true;
      saved = sampleLists.map(function(sample) {
        return {name: sample.name, shown: 0, text: sample.text};
      });
    }
    try {
      if (stored) saved = JSON.parse(stored);
    } catch (error) {
      unreadable = true;
      services.log('Invalid saved custom lists: ' + error.message);
    }
    for (var i = 0; i < LIST_COUNT; ++i) {
      var list = emptyList();
      var item = Array.isArray(saved) ? saved[i] : null;
      if (item && typeof item.text === 'string' && typeof item.name === 'string') {
        list.name = item.name;
        list.text = item.text;
        list.shown = item.shown === 1 ? 1 : 0;
        list.installed = item.installed === true;
        list.status = Array.isArray(item.status) ? item.status : [];
      }
      result.push(list);
    }
    return result;
  }

  /* Written only when something changes. The untouched samples are not stored, and empty lists
   * never replace data that could not be read. */
  function persist() {
    var text = JSON.stringify(lists);
    var old = services.storage.getItem(STORE_KEY);
    var empty = lists.every(function(list) { return !list.text; });
    if (untouched || (empty && unreadable)) return;
    if (old !== text) services.storage.setItem(STORE_KEY, text);
  }

  /* {csv: the catalog, or null if there is nothing to install, status: [text]} */
  function build(list, slot) {
    if (!list.text.trim()) return {csv: null, status: []};
    var context = parserContext(services.index);
    context.ngc = function(prefix, number) {
      return ngcModule.lookup(services.ngcData, prefix, number);
    };
    var parsed = parseList(list.text, context);
    if (!parsed.objects.length) return {csv: null, status: parsed.status};
    var csv = toCsv(list.name || 'List ' + (slot + 1), parsed.objects);
    var size;
    try {
      size = blob.encodeCatalog(csv).blob.length;
    } catch (error) {
      return {csv: null, status: ['Not sent to the watch: ' + error.message].concat(parsed.status)};
    }
    if (size > MAX_BYTES) {
      return {csv: null, status: ['Too large for the watch (' + size + ' of ' + MAX_BYTES +
                                  ' bytes): not sent. Shorten names or split the list.']
        .concat(parsed.status)};
    }
    return {csv: csv, status: parsed.status};
  }

  /* Installs, replaces and removes the list catalogs. Only catalogs installed here are removed,
   * so the slot of an unused list is left alone. The directory is sent only if it changes, and not
   * at all when `quiet`. Returns whether it changed. */
  function apply(quiet) {
    var catalogs = services.catalogs;
    var before = catalogs.directoryBytes().join();
    var appended = false;
    lists.forEach(function(list, slot) {
      var made = build(list, slot);
      var wanted = list.shown === 1 && made.csv !== null;
      list.status = made.status;
      // A list added before this one went to the end: move this one after it (slot order).
      if (list.installed && (!wanted || appended)) catalogs.remove(FIRST_ID + slot);
      if (wanted && !list.installed) appended = true;
      list.installed = false;
      if (!wanted) return;
      var problem = catalogs.add(FIRST_ID + slot, made.csv);
      if (problem) {
        services.log('Custom list ' + (slot + 1) + ' refused: ' + problem);
        list.status = ['Not sent to the watch: ' + problem].concat(made.status);
      } else {
        list.installed = true;
      }
    });
    persist();
    var changed = catalogs.directoryBytes().join() !== before;
    if (changed && !quiet) catalogs.sendDirectory();
    return changed;
  }

  /* updates: per list {name, shown: 0|1, text}, each field optional (absent keeps it). A list
   * without text is deleted. */
  function save(updates) {
    var changed = false;
    updates.forEach(function(update, slot) {
      var list = lists[slot];
      if (!list || !update) return;
      var next = {
        name: typeof update.name === 'string' ? cleanName(update.name) : list.name,
        shown: update.shown === 0 || update.shown === 1 ? update.shown : list.shown,
        text: typeof update.text === 'string' ? update.text : list.text
      };
      if (!next.text.trim()) next = {name: '', shown: 0, text: ''};
      ['name', 'shown', 'text'].forEach(function(field) {
        if (list[field] !== next[field]) {
          list[field] = next[field];
          changed = true;
        }
      });
    });
    if (!changed) return;
    untouched = false;
    apply();
  }

  function view() {
    return lists.map(function(list) {
      return {name: list.name, shown: list.shown, text: list.text, status: list.status.slice()};
    });
  }

  return {apply: apply, save: save, view: view};
}

module.exports = {createLists: createLists, parserContext: parserContext, LIST_COUNT: LIST_COUNT,
                  FIRST_ID: FIRST_ID, MAX_OBJECTS: MAX_OBJECTS, MAX_BYTES: MAX_BYTES};
