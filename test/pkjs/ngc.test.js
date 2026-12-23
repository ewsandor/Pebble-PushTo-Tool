'use strict';

/* The NGC/IC catalog on the phone (issue #6): list parsing, the data built by
 * tools/build_ngc.py and the catalog installed in the phone catalogs. */
const assert = require('node:assert/strict');
const childProcess = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {createNgc, validIdList, CATALOG_ID, MAX_OBJECTS} = require('../../src/pkjs/ngc.js');
const {createPhoneCatalogs} = require('../../src/pkjs/catalog_phone.js');

const ROOT = path.join(__dirname, '../..');

function buildData() {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ngc-'));
  const output = path.join(dir, 'ngc.json');
  childProcess.execFileSync('python3', [path.join(ROOT, 'tools/build_ngc.py'), '--output', output],
                            {stdio: 'pipe'});
  const size = fs.statSync(output).size;
  const data = JSON.parse(fs.readFileSync(output, 'utf8'));
  fs.rmSync(dir, {recursive: true, force: true});
  return {data, size};
}

const {data, size} = buildData();
assert.ok(size <= 200 * 1024, `ngc.json is ${size} bytes`);

function harness(storage = {}) {
  const sent = [];
  const logs = [];
  const phone = createPhoneCatalogs({
    storage: {getItem: key => storage[key] || null, setItem: (key, value) => { storage[key] = value; }},
    send: (message, done) => { sent.push(message); done(true); },
    log: text => logs.push(text),
    later: () => () => {}
  });
  const ngc = createNgc({data, catalogs: phone, log: text => logs.push(text)});
  return {phone, ngc, sent, logs, storage};
}

/* The directory as [{id, flags, provider, length, title}]. */
function directory(phone) {
  const bytes = Buffer.from(phone.directoryBytes());
  return Array.from({length: bytes[0]}, (unused, i) => {
    const at = 1 + 44 * i;
    return {id: bytes.readUInt16LE(at), provider: bytes[at + 2], flags: bytes[at + 3],
            length: bytes.readUInt32LE(at + 4),
            title: bytes.slice(at + 20, at + 44).toString().replace(/\0+$/, '')};
  });
}

/* The objects of a catalog CSV by ID. */
function objects(text) {
  const lines = text.trim().split('\n').filter(line => !line.startsWith('#')).slice(1);
  return new Map(lines.map(line => {
    const match = /^([^,]+),"(.*)",([^,]*),([^,]*),([^,]*),([^,]*),([^,]*)$/.exec(line);
    return [match[1], {name: match[2].replace(/""/g, '"'), ra: Number(match[3]),
                       dec: Number(match[4]), mag: match[5], type: match[6], hide: match[7]}];
  }));
}

const {ngc} = harness();

// Parsing: case, spaces, leading zeros, bare numbers, separators.
assert.deepEqual(ngc.parseList('NGC7331, ic434,IC 0001; 0891\n  ngc 224 \r\nIc  2'),
                 ['NGC 7331', 'IC 434', 'IC 1', 'NGC 891', 'NGC 224', 'IC 2']);
assert.deepEqual(ngc.parseList(''), []);
// Unknown, invalid and repeated entries are dropped; the order typed is kept.
assert.deepEqual(ngc.parseList('NGC 7841, IC 5387, NGC 0, IC0, M31, NGC, 12a, NGC 1.5, -3, ' +
                               'NGC 891, ngc891, 891, IC 7840, NGC 7840, IC 5386'),
                 ['NGC 891', 'NGC 7840', 'IC 5386']);
assert.deepEqual(ngc.parseList('NGC 3, NGC 1, NGC 2'), ['NGC 3', 'NGC 1', 'NGC 2']);
// The first 100 are kept.
const many = Array.from({length: 130}, (unused, i) => 'NGC ' + (130 - i)).join(',');
const kept = ngc.parseList('zzz, ' + many);
assert.equal(kept.length, MAX_OBJECTS);
assert.equal(MAX_OBJECTS, 100);
assert.equal(kept[0], 'NGC 130');
assert.equal(kept[99], 'NGC 31');
assert.ok(validIdList(kept) && validIdList([]));
assert.ok(!validIdList(['NGC 007']) && !validIdList(['ngc 7']) && !validIdList('NGC 7') &&
          !validIdList(kept.concat('NGC 1')));

// Spot checks.
const spot = objects(ngc.csv(['NGC 7331', 'IC 434', 'NGC 891']));
assert.deepEqual([...spot.keys()], ['NGC 7331', 'IC 434', 'NGC 891']);
assert.equal(spot.get('NGC 7331').type, 'galaxy');
assert.ok(Math.abs(spot.get('NGC 7331').ra - 339.267) < 0.05);
assert.ok(Math.abs(spot.get('NGC 7331').dec - 34.416) < 0.05);
assert.equal(spot.get('IC 434').name, 'Flame Nebula');
assert.equal(spot.get('IC 434').mag, '');
assert.equal(spot.get('NGC 891').name, 'Silver Needle Galaxy');
assert.equal(ngc.csv([]), null);
assert.equal(ngc.csv(['NGC 9999']), null);

// Every NGC/IC object of RASC Finest NGC is the same here.
const finest = fs.readFileSync(path.join(ROOT, 'catalogs/rasc_finest_ngc.csv'), 'utf8')
  .split('\n').filter(line => line && !line.startsWith('#'));
const columns = finest[0].split(',');
const rows = finest.slice(1).map(line => {
  const cells = line.split(',');
  assert.equal(cells.length, columns.length, line);
  return Object.fromEntries(columns.map((name, i) => [name, cells[i]]));
}).filter(row => /^(NGC|IC) \d+$/.test(row.id));
assert.ok(rows.length > 100);
for (let start = 0; start < rows.length; start += MAX_OBJECTS) {
  const batch = rows.slice(start, start + MAX_OBJECTS);
  const listed = ngc.parseList(batch.map(row => row.id).join(','));
  assert.deepEqual(listed, batch.map(row => row.id));
  const found = objects(ngc.csv(listed));
  for (const row of batch) {
    const object = found.get(row.id);
    assert.equal(object.name, row.name, row.id);
    assert.equal(object.type, row.type, row.id);
    assert.equal(object.hide, row.hide_type || '', row.id);
    assert.equal(object.mag === '' ? '' : Number(object.mag).toFixed(2),
                 row.mag === '' ? '' : Number(row.mag).toFixed(2), row.id);
    assert.ok(Math.abs(object.ra - Number(row.ra_deg)) <= 0.00051, row.id);
    assert.ok(Math.abs(object.dec - Number(row.dec_deg)) <= 0.00051, row.id);
  }
}

// Installing, replacing and removing; the directory goes out only when it changes.
const h = harness();
h.ngc.configure(false, ['NGC 891']);
h.ngc.configure(true, []);
assert.equal(h.sent.length, 0);
h.ngc.configure(true, ['NGC 891'], true);
assert.equal(h.sent.length, 0, 'quiet');
assert.equal(h.phone.count(), 1);
h.ngc.configure(true, ['NGC 891']);
assert.equal(h.sent.length, 0, 'unchanged');
h.ngc.configure(true, ['NGC 891', 'IC 434']);
assert.equal(h.sent.length, 1);
const [entry] = directory(h.phone);
assert.equal(entry.id, 0xFFF1);
assert.equal(CATALOG_ID, 0xFFF1);
assert.equal(entry.provider, 0);
assert.equal(entry.flags, 1);   // bypass_filters
assert.equal(entry.title, 'NGC/IC');
h.ngc.configure(false, ['NGC 891', 'IC 434']);
assert.equal(h.sent.length, 2);
assert.equal(h.sent.at(-1).CAT_DIRECTORY[0], 0);
h.ngc.configure(true, ['NGC 891']);
h.ngc.configure(true, []);
assert.equal(h.sent.at(-1).CAT_DIRECTORY[0], 0, 'an empty list removes the catalog');
// The watch's request starts a transfer.
h.ngc.configure(true, ['NGC 891']);
h.phone.onRequest([0xF1, 0xFF, 1]);
assert.deepEqual(h.sent.at(-1).CAT_BEGIN.slice(0, 3), [0xF1, 0xFF, 0]);

// With satellites on both are listed.
const both = harness();
both.phone.setSatellite({id: 0xFFF0, provider: 2, flags: 7, shortTitle: 'Satellites',
                         blobs: [[1, 2, 3], null]}, true);
both.ngc.configure(true, ['NGC 891'], true);
assert.deepEqual(directory(both.phone).map(item => item.id), [0xFFF1, 0xFFF0]);

// A hundred objects, the longest names among them, fit the watch's 16 KB cache slot.
const longest = Object.keys(data.names)
  .sort((a, b) => data.names[b].length - data.names[a].length).slice(0, MAX_OBJECTS);
const full = harness();
full.ngc.configure(true, longest, true);
assert.equal(full.logs.length, 0);
assert.ok(directory(full.phone)[0].length < 16 * 1024, String(directory(full.phone)[0].length));

console.log(`NGC/IC tests passed (ngc.json ${size} bytes, 100-object catalog ` +
            `${directory(full.phone)[0].length} bytes)`);
