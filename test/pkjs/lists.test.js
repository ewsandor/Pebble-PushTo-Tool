'use strict';

/* Custom lists on the phone (issue #8): storage, limits and the catalogs installed. */
const assert = require('node:assert/strict');
const childProcess = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {createLists, MAX_BYTES} = require('../../src/pkjs/lists.js');
const {createPhoneCatalogs} = require('../../src/pkjs/catalog_phone.js');

const ROOT = path.join(__dirname, '../..');
const STORE_KEY = 'pebble-pushto-tool.lists.v1';
const CATALOGS_KEY = 'pebble-pushto-tool.phoneCatalogs.v1';

function build(tool) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'lists-'));
  const output = path.join(dir, 'out.json');
  childProcess.execFileSync('python3', [path.join(ROOT, 'tools', tool), '--output', output],
                            {stdio: 'pipe'});
  const data = JSON.parse(fs.readFileSync(output, 'utf8'));
  fs.rmSync(dir, {recursive: true, force: true});
  return data;
}

const index = build('build_catalog_index.py');
const ngcData = build('build_ngc.py');

/* Four empty lists, turned on. */
const empty = () => ({[STORE_KEY]: JSON.stringify(
  Array(4).fill({name: '', shown: 1, text: '', installed: false, status: []}))});

/* One start of the companion on `storage`. */
function start(storage = empty(), using = index) {
  const sent = [], logs = [], writes = [];
  const store = {
    getItem: key => storage[key] === undefined ? null : storage[key],
    setItem: (key, value) => { writes.push(key); storage[key] = value; }
  };
  const phone = createPhoneCatalogs({
    storage: store, send: (message, done) => { sent.push(message); done(true); },
    log: text => logs.push(text), later: () => () => {}
  });
  const lists = createLists({storage: store, catalogs: phone, index: using, ngcData,
                             log: text => logs.push(text)});
  const changed = lists.apply(true);
  return {phone, lists, sent, logs, writes, storage, changed};
}

function directory(phone) {
  const bytes = Buffer.from(phone.directoryBytes());
  return Array.from({length: bytes[0]}, (unused, i) => {
    const at = 1 + 44 * i;
    return {id: bytes.readUInt16LE(at), provider: bytes[at + 2], flags: bytes[at + 3],
            length: bytes.readUInt32LE(at + 4), checksum: bytes.readUInt32LE(at + 12),
            title: bytes.slice(at + 20, at + 44).toString().replace(/\0+$/, '')};
  });
}
const ids = h => directory(h.phone).map(entry => entry.id);
const records = (h, id) => Buffer.from(JSON.parse(h.storage[CATALOGS_KEY]).items[id].hex, 'hex');

// A new phone starts with the four samples, off: nothing is written or sent until something changes.
let h = start({});
const samples = h.lists.view();
assert.deepEqual(samples.map(list => [list.name, list.shown]),
                 ['Winter', 'Spring', 'Summer', 'Fall'].map(season => ['Example: ' + season, 0]));
samples.forEach(list => assert.match(list.status.join(), /^[0-9]+ objects$/, list.name));
h.lists.save(samples.map(({name, shown, text}) => ({name, shown, text})));
assert.equal(h.changed, false);
assert.equal(h.writes.length, 0);
assert.equal(h.sent.length, 0);
// Turned on, a sample is a list like any other; deleted samples stay deleted.
h.lists.save([undefined, {shown: 1}]);
assert.deepEqual(directory(h.phone).map(entry => [entry.id, entry.title]), [[0x8002, 'Example: Spring']]);
h.lists.save(Array(4).fill({text: ''}));
assert.deepEqual(ids(h), []);
assert.ok(start(h.storage).lists.view().every(list => !list.text && !list.name && !list.shown));

// Empty lists: nothing is written or sent.
h = start();
assert.equal(h.changed, false);
assert.equal(h.writes.length, 0);
assert.equal(h.sent.length, 0);

// A list: fixed catalog 0x8001, flag bypass_filters, default name, one directory send.
h.lists.save([{text: 'M31\nJupiter\nx,My object,10,20,5,star'}]);
assert.equal(h.sent.length, 1);
let [entry] = directory(h.phone);
assert.deepEqual([entry.id, entry.provider, entry.flags, entry.title], [0x8001, 0, 1, 'List 1']);
assert.deepEqual(h.lists.view()[0].status, ['3 objects']);
// References are records flagged REFERENCE (byte 15) that hold catalog ID and index.
const blob = records(h, 0x8001);
assert.equal(blob.readUInt16LE(0), 3);
const messier = index.catalogs.find(catalog => catalog.slug === 'messier');
assert.equal(blob[20 + 15], 2);
assert.equal(blob.readUInt32LE(20), messier.id + 30 * 0x8000);
// Saving the same again changes nothing.
const writes = h.writes.length;
h.lists.save([{name: '', shown: 1, text: 'M31\nJupiter\nx,My object,10,20,5,star'}]);
assert.equal(h.writes.length, writes);
assert.equal(h.sent.length, 1);

// Names: trimmed, at most 23 bytes of UTF-8 in whole characters.
h.lists.save([{name: '  Winter\u2028sky  '}]);
assert.equal(directory(h.phone)[0].title, 'Winter sky');
h.lists.save([{name: '\u00e9'.repeat(20)}]);
assert.equal(directory(h.phone)[0].title, '\u00e9'.repeat(11));
h.lists.save([{name: '# provider: x, "y"'}]);
assert.equal(directory(h.phone)[0].title, '# provider: x, "y"');

// Hide keeps the text; show brings it back; clearing the text deletes the list.
h.lists.save([{shown: 0}]);
assert.deepEqual(ids(h), []);
assert.equal(h.sent.at(-1).CAT_DIRECTORY[0], 0);
assert.match(h.lists.view()[0].text, /Jupiter/);
assert.deepEqual(h.lists.view()[0].status, ['3 objects']);
h.lists.save([{shown: 1}]);
assert.deepEqual(ids(h), [0x8001]);
h.lists.save([{name: 'kept?', shown: 0, text: ' \n'}]);
assert.deepEqual(ids(h), []);
assert.deepEqual(h.lists.view()[0], {name: '', shown: 0, text: '', status: []});

// Slot order, also after a list is turned off and on again; four lists with NGC/IC and satellites.
h = start();
const csv = '# title: N\n# short_title: N\n# provider: fixed\nid,ra_deg,dec_deg,type\na,1,1,star\n';
assert.equal(h.phone.add(0xFFF1, csv), '');
h.phone.setSatellite({id: 0xFFF0, provider: 2, flags: 7, shortTitle: 'Satellites',
                      blobs: [[1], null]}, true);
h.lists.save([{text: 'M1'}, {text: 'M2'}, {text: 'M3'}, {text: 'M4'}]);
assert.deepEqual(ids(h), [0xFFF1, 0x8001, 0x8002, 0x8003, 0x8004, 0xFFF0]);
h.lists.save([{shown: 0}]);
h.lists.save([{shown: 1}]);
assert.deepEqual(ids(h), [0xFFF1, 0x8001, 0x8002, 0x8003, 0x8004, 0xFFF0]);

// The next start rebuilds from the text: the same directory, then new indexes after an app update.
h = start();
h.lists.save([{name: 'Two', text: 'Jupiter\nM31'}]);
const first = directory(h.phone)[0];
let again = start(h.storage);
assert.equal(again.changed, false);
assert.equal(again.sent.length, 0);
const moved = JSON.parse(JSON.stringify(index));
moved.catalogs.find(catalog => catalog.slug === 'messier').objects.unshift(['M0', '']);
again = start(h.storage, moved);
assert.equal(again.changed, true);
assert.equal(again.sent.length, 0, 'quiet at start');
assert.notEqual(directory(again.phone)[0].checksum, first.checksum);
assert.equal(records(again, 0x8001).readUInt32LE(40), messier.id + 31 * 0x8000);
// An object that left the catalogs is reported and skipped.
moved.catalogs = moved.catalogs.filter(catalog => catalog.slug !== 'sol_system');
again = start(h.storage, moved);
assert.deepEqual(again.lists.view()[0].status,
                 ['1 object, 1 line skipped', 'line 1: unknown object "Jupiter"']);
// A list with nothing left is not listed.
h.lists.save([{text: 'nothing like it'}]);
assert.deepEqual(ids(h), []);
assert.equal(h.lists.view()[0].status[0], '0 objects, 1 line skipped');

// 251 objects: the first 250.
h = start();
const rows = (count, id, name) => Array.from({length: count},
  (unused, i) => `${id}${i},${name}${i},${i / 10},0`).join('\n');
h.lists.save([{text: rows(251, 'o', 'n')}]);
assert.equal(records(h, 0x8001).readUInt16LE(0), 250);
assert.match(h.lists.view()[0].status[1], /only the first 250/);
// Over 16 KB: refused with a message, and the earlier copy is removed.
h.lists.save([{text: rows(250, 'i'.repeat(27), 'n'.repeat(59))}]);
assert.equal(MAX_BYTES, 16384);
assert.deepEqual(ids(h), []);
assert.match(h.lists.view()[0].status[0], /^Too large for the watch \(\d+ of 16384 bytes\): not sent/);
assert.equal(h.lists.view()[0].status[1], '250 objects');

// Invalid stored data starts empty, and is only replaced by a change.
h = start({[STORE_KEY]: 'not json'});
assert.equal(h.storage[STORE_KEY], 'not json');
assert.equal(h.logs.length, 1);
assert.equal(h.lists.view().length, 4);

// A catalog the test hook put at the ID of an unused list is left alone.
h = start();
h.phone.add(0x8002, csv);
h.lists.save([{text: 'M1'}]);
assert.deepEqual(ids(h).sort(), [0x8001, 0x8002]);
assert.deepEqual(ids(start(h.storage)).sort(), [0x8001, 0x8002]);

console.log('Custom list tests passed');
