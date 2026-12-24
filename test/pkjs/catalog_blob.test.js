'use strict';

/* Phone catalogs: the JS blob encoder must produce the builder's bytes (checked against
 * tools/build_catalogs.py on a fixture), and the sender must follow the watch protocol. */
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const childProcess = require('node:child_process');
const {encodeCatalog, fnv1a} = require('../../src/pkjs/catalog_blob.js');
const {createPhoneCatalogs} = require('../../src/pkjs/catalog_phone.js');

const FIXTURE = path.join(__dirname, 'fixtures', 'phone_catalog.csv');
const ROOT = path.join(__dirname, '..', '..');

function builderBlob(file) {
  const script = 'import sys; sys.path.insert(0, "tools"); import build_catalogs as b; ' +
    'from pathlib import Path; c = b._compile_catalog(Path(sys.argv[1])); ' +
    'print(c["provider"], c["flags"], c["blob"].hex())';
  const out = childProcess.execFileSync('python3', ['-c', script, file], {cwd: ROOT}).toString().trim();
  const [provider, flags, hex] = out.split(' ');
  return {provider: Number(provider), flags: Number(flags), hex};
}

const hex = bytes => Buffer.from(bytes).toString('hex');

function parity() {
  const files = [FIXTURE, ...['messier', 'sol_system', 'constellations', 'brightest_stars', 'caldwell']
    .map(name => path.join(ROOT, 'catalogs', name + '.csv'))];
  for (const file of files) {
    const made = encodeCatalog(fs.readFileSync(file, 'utf8'));
    const expected = builderBlob(file);
    assert.equal(made.provider, expected.provider, file);
    assert.equal(made.flags, expected.flags, file);
    assert.equal(hex(made.blob), expected.hex, file);
  }
  // FNV-1a 32 test vectors.
  assert.equal(fnv1a([]), 0x811C9DC5);
  assert.equal(fnv1a(Buffer.from('a')), 0xE40C292C);
  assert.equal(fnv1a(Buffer.from('foobar')), 0xBF9CF968);
  assert.throws(() => encodeCatalog('# title: x\n'), /missing/);
  assert.throws(() => encodeCatalog(
    '# title: T\n# short_title: T\n# provider: fixed\nid,name,ra_deg,dec_deg,type\nA,A,1,99,star\n'),
    /dec_deg/);
}

function references() {
  const head = '# title: T\n# short_title: T\n# provider: fixed\nid,ra_deg,dec_deg,type,ref\n';
  const made = encodeCatalog(head + ',,,,9925:30\nX1,10,20,star,\n,,,,32767:511\n');
  const record = n => hex(made.blob.slice(20 + n * 20, 40 + n * 20));
  // 9925 + 30 * 0x8000 = 0x0F26C5, then the reference flag in byte 15; no strings.
  assert.equal(record(0), 'c5260f00' + '00'.repeat(11) + '02' + '00000000');
  assert.equal(record(2), 'ffffff00' + '00'.repeat(11) + '02' + '00000000');
  assert.equal(made.blob[20 + 20 + 15], 0, 'a row without a reference is a normal record');
  for (const bad of ['0:1', '32768:1', '9925:512', '9925', 'M31', '9925:-1']) {
    assert.throws(() => encodeCatalog(head + ',,,,' + bad + '\n'), /invalid reference/, bad);
  }
  assert.throws(() => encodeCatalog(head + ',,,,9925:30\n,,,,9925:30\n'), /duplicate reference/);
  assert.throws(() => encodeCatalog('# title: T\n# short_title: T\n# provider: solar_system\n' +
    'id,kind,index,type,ref\n,,,,9925:30\n'), /only a fixed catalog/);
}

function harness() {
  const storage = {};
  const sent = [];
  const timers = [];
  const phone = createPhoneCatalogs({
    storage: {getItem: key => storage[key] || null, setItem: (key, value) => { storage[key] = value; }},
    send: (message, done) => { sent.push(message); done(true); },
    log() {},
    later: (fn, ms) => { const timer = {fn, ms, live: true}; timers.push(timer);
                         return () => { timer.live = false; }; }
  });
  const ack = (id, blob, next, status = 0) =>
    phone.onAck([status, id & 255, id >> 8, blob, next & 255, next >> 8]);
  return {storage, sent, timers, phone, ack};
}

function protocol() {
  const csv = fs.readFileSync(FIXTURE, 'utf8');
  const made = encodeCatalog(csv);
  const h = harness();
  assert.equal(h.phone.add(0x8123, csv), '');
  assert.notEqual(h.phone.add(0x0123, csv), '', 'built-in range is refused');
  assert.notEqual(h.phone.add(0x8124, 'not a catalog'), '');

  // Directory: count, then 44 bytes per catalog.
  h.phone.sendDirectory();
  const dir = h.sent.pop().CAT_DIRECTORY;
  assert.equal(dir.length, 1 + 44);
  assert.equal(dir[0], 1);
  assert.equal(dir[1] | (dir[2] << 8), 0x8123);
  assert.equal(dir[3], made.provider);
  assert.equal(dir[4], made.flags);
  assert.equal(Buffer.from(dir.slice(5, 9)).readUInt32LE(), made.blob.length);
  assert.equal(Buffer.from(dir.slice(13, 17)).readUInt32LE(), made.checksum);
  assert.equal(Buffer.from(dir.slice(21, 21 + 10)).toString(), 'Phone test');

  // A catalog the phone does not have is answered with END status 7.
  h.phone.onRequest([0x55, 0x80, 1]);
  assert.deepEqual(h.sent.pop().CAT_END, [0x55, 0x80, 0, 7, 0, 0]);

  // Stop-and-wait: nothing more is sent until the previous message is acked.
  h.phone.onRequest([0x23, 0x81, 1]);
  assert.equal(h.sent.length, 1);
  const begin = h.sent[0].CAT_BEGIN;
  assert.equal(Buffer.from(begin.slice(3, 7)).readUInt32LE(), made.blob.length);
  h.phone.onRequest([0x23, 0x81, 1]);  // a duplicate request does nothing
  assert.equal(h.sent.length, 1);
  h.ack(0x8123, 0, 1);  // wrong "next" is ignored
  assert.equal(h.sent.length, 1);
  const late = h.timers.filter(t => t.live).at(-1);
  late.live = false;
  late.fn();  // no ack in time: resend
  assert.equal(h.sent.length, 2);
  assert.deepEqual(h.sent[1].CAT_BEGIN, begin);
  h.ack(0x8123, 0, 0);
  const received = [];
  const chunks = Math.ceil(made.blob.length / 128);
  for (let seq = 0; seq < chunks; ++seq) {
    const message = h.sent.at(-1).CAT_CHUNK;
    assert.equal(message[0] | (message[1] << 8), seq);
    assert.ok(message.length - 2 <= 128);
    if (seq < chunks - 1) assert.equal(message.length - 2, 128);
    received.push(...message.slice(2));
    h.ack(0x8123, 0, seq + 1);
  }
  assert.equal(hex(received), hex(made.blob));
  assert.deepEqual(h.sent.at(-1).CAT_END, [0x23, 0x81, 0, 0, chunks & 255, chunks >> 8]);
  h.ack(0x8123, 0, chunks);
  const count = h.sent.length;
  h.timers.forEach(t => { if (t.live) { t.live = false; t.fn(); } });
  assert.equal(h.sent.length, count, 'a finished transfer sends nothing more');

  // The watch refusing stops the transfer and records the error.
  h.phone.onRequest([0x23, 0x81, 1]);
  h.ack(0x8123, 0, 0, 2);
  assert.match(h.phone.error(), /status 2/);
  // Giving up after three unanswered tries.
  const before = h.sent.length;
  h.phone.onRequest([0x23, 0x81, 1]);
  for (let i = 0; i < 5; ++i) h.timers.filter(t => t.live).forEach(t => { t.live = false; t.fn(); });
  assert.equal(h.sent.length - before, 3);
  assert.match(h.phone.error(), /no answer/);

  // The catalogs survive a restart of the phone side.
  const again = createPhoneCatalogs({storage: {getItem: key => h.storage[key] || null,
    setItem() {}}, send() {}, log() {}, later: () => () => {}});
  assert.equal(again.count(), 1);
  assert.deepEqual(again.directoryBytes(), dir);
}

/* The second blob and the satellite entry next to CSV catalogs. */
function secondBlob() {
  const csv = fs.readFileSync(FIXTURE, 'utf8');
  const h = harness();
  assert.equal(h.phone.add(0x8123, csv), '');
  const one = [1, 2, 3, 4, 5], two = [9, 8, 7];
  const entry = {id: 0xFFF0, provider: 2, flags: 7, shortTitle: 'Satellites', blobs: [one, null]};
  h.phone.setSatellite(entry);
  assert.equal(h.sent.pop().CAT_DIRECTORY[0], 2);
  h.phone.setSatellite(entry);
  assert.equal(h.sent.length, 0, 'unchanged: no directory');
  assert.notEqual(h.phone.add(0xFFF0, csv), '', 'the satellite id is reserved');
  h.phone.setSatellite({...entry, blobs: [one, two]});
  const dir = h.sent.pop().CAT_DIRECTORY;
  const at = 1 + 44;
  assert.equal(Buffer.from(dir.slice(at + 4, at + 8)).readUInt32LE(), 5);
  assert.equal(Buffer.from(dir.slice(at + 8, at + 12)).readUInt32LE(), 3);
  assert.equal(Buffer.from(dir.slice(at + 16, at + 20)).readUInt32LE(), fnv1a(two));
  // Blob 1 of a catalog without one, and blob 1 alone for the satellite catalog.
  h.phone.onRequest([0x23, 0x81, 2]);
  assert.deepEqual(h.sent.pop().CAT_END, [0x23, 0x81, 1, 7, 0, 0]);
  h.phone.onRequest([0xF0, 0xFF, 2]);
  assert.deepEqual(h.sent.pop().CAT_BEGIN, [0xF0, 0xFF, 1, 3, 0, 0, 0, ...Buffer.from(
    new Uint32Array([fnv1a(two)]).buffer)]);
  h.phone.removeSatellite();
  assert.equal(h.sent.pop().CAT_DIRECTORY[0], 1);
}

parity();
references();
protocol();
secondBlob();
console.log('Phone catalog tests passed');
