'use strict';

/* Satellite elements on the phone (issue #106): OMM parser, refresh rules, the catalog blobs and
 * the transfer of blob 1. Everything runs against fake services: no network, no real clock. */
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const childProcess = require('node:child_process');
const sat = require('../../src/pkjs/satellites.js');
const {createPhoneCatalogs} = require('../../src/pkjs/catalog_phone.js');
const {fnv1a} = require('../../src/pkjs/catalog_blob.js');

const FIXTURES = path.join(__dirname, 'fixtures');
const read = name => fs.readFileSync(path.join(FIXTURES, name), 'utf8');
const ISS = read('celestrak_iss_2026-12-12.json');
const HST = read('celestrak_hst_2026-12-12.json');
const GPS = read('celestrak_gps_2026-12-12.json');
const NOT_FOUND = read('celestrak_404_2026-12-12.txt');
const hex = bytes => Buffer.from(bytes).toString('hex');
const tick = () => new Promise(resolve => setTimeout(resolve, 0));

const HOUR = 3600 * 1000;
const START = (1796991925 + 5 * 3600) * 1000;   // five hours after the ISS fixture's epoch
const ID = 0xFFF0;

/* Fake phone side: a clock, timers that fire when the test advances time, requests answered by
 * `answer(norad, url)` -> [status, text] (or left pending when it returns null), a permission
 * query, and the real catalog sender with its messages collected in `sent`. */
function harness(options = {}) {
  const storage = options.storage || {};
  const sent = [];
  const requests = [];
  const timers = [];
  const logs = [];
  const clock = {now: START};
  const store = {getItem: key => storage[key] || null, setItem: (key, value) => { storage[key] = value; }};
  const h = {storage, sent, requests, timers, logs, clock, permissionCalls: [], pending: []};
  h.answer = options.answer || (norad => [200, {25544: ISS, 20580: HST, 48859: GPS}[norad] || NOT_FOUND]);
  h.permissionState = options.permission === undefined ? 'granted' : options.permission;
  const later = (fn, ms) => {
    const timer = {fn, at: clock.now + ms, live: true};
    timers.push(timer);
    return () => { timer.live = false; };
  };
  h.advance = ms => {
    const target = clock.now + ms;
    for (;;) {
      const due = timers.filter(t => t.live && t.at <= target).sort((a, b) => a.at - b.at)[0];
      if (!due) break;
      due.live = false;
      clock.now = Math.max(clock.now, due.at);
      due.fn();
    }
    clock.now = target;
  };
  /* Lets promises settle and lets the 1 s spacing elapse until the fetch batch is over. */
  h.settle = async () => {
    for (let i = 0; i < 60; ++i) {
      await tick();
      h.advance(1000);
    }
  };
  const permission = options.noPermissionApi ? undefined : name => {
    h.permissionCalls.push(name);
    if (options.permissionRejects) return Promise.reject(new Error('NotAllowedError'));
    return Promise.resolve(h.permissionState);
  };
  h.phone = createPhoneCatalogs({
    storage: store,
    send: (message, done) => { sent.push(message); done(true); },
    log: text => logs.push(text),
    later,
    onElementsRequest: force => h.sats.trigger(force)
  });
  h.sats = sat.createSatellites({
    storage: store,
    request: (url, timeoutMs, done) => {
      const request = {url, timeoutMs, at: clock.now, norad: Number(/CATNR=(\d+)/.exec(url)[1]), done};
      requests.push(request);
      const reply = h.answer(request.norad, url);
      if (reply) done(reply[0], reply[1]);
    },
    now: () => clock.now,
    later,
    permission,
    log: text => logs.push(text),
    catalogs: h.phone
  });
  h.directories = () => sent.filter(m => m.CAT_DIRECTORY);
  h.ack = (blob, next, status = 0) => h.phone.onAck([status, ID & 255, ID >> 8, blob, next & 255, next >> 8]);
  return h;
}

/* The directory entries as [{id, provider, flags, length: [a, b], checksum: [a, b], title}]. */
function readDirectory(bytes) {
  const buffer = Buffer.from(bytes);
  const entries = [];
  for (let i = 0; i < buffer[0]; ++i) {
    const at = 1 + 44 * i;
    entries.push({
      id: buffer.readUInt16LE(at), provider: buffer[at + 2], flags: buffer[at + 3],
      length: [buffer.readUInt32LE(at + 4), buffer.readUInt32LE(at + 8)],
      checksum: [buffer.readUInt32LE(at + 12), buffer.readUInt32LE(at + 16)],
      title: buffer.slice(at + 20, at + 44).toString().replace(/\0+$/, '')
    });
  }
  return entries;
}

/* Receives one blob from the phone's messages the way the watch does. */
function receive(h, blob) {
  const first = h.sent.length;
  h.phone.onRequest([ID & 255, ID >> 8, 1 << blob]);
  const begin = h.sent[first].CAT_BEGIN;
  assert.deepEqual(begin.slice(0, 3), [ID & 255, ID >> 8, blob]);
  const length = Buffer.from(begin.slice(3, 7)).readUInt32LE();
  const checksum = Buffer.from(begin.slice(7, 11)).readUInt32LE();
  h.ack(blob, 0);
  const data = [];
  const chunks = Math.ceil(length / 128);
  for (let seq = 0; seq < chunks; ++seq) {
    const chunk = h.sent.at(-1).CAT_CHUNK;
    assert.equal(chunk[0] | (chunk[1] << 8), seq);
    data.push(...chunk.slice(2));
    h.ack(blob, seq + 1);
  }
  assert.deepEqual(h.sent.at(-1).CAT_END, [ID & 255, ID >> 8, blob, 0, chunks & 255, chunks >> 8]);
  h.ack(blob, chunks);
  assert.equal(data.length, length);
  assert.equal(fnv1a(data), checksum);
  return data;
}

/* What the watch does with blob 1: the record of a NORAD number as plain numbers. */
function decodeElements(bytes, norad) {
  const b = Buffer.from(bytes);
  assert.equal(b[0], 0x53);
  assert.equal(b[1], 1);
  assert.equal(b[2], 40);
  assert.equal(b.readUInt16LE(4) * 40 + 8, b.length);
  for (let at = 8; at < b.length; at += 40) {
    if (b.readUInt32LE(at) !== norad) continue;
    if (!(b[at + 10] & 1)) return null;
    const turnsToDegrees = value => value / 4294967296 * 360;
    return {
      epoch: b.readUInt32LE(at + 4) + b.readUInt16LE(at + 8) / 1000,
      inclination: turnsToDegrees(b.readUInt32LE(at + 12)), raan: turnsToDegrees(b.readUInt32LE(at + 16)),
      argPerigee: turnsToDegrees(b.readUInt32LE(at + 20)), meanAnomaly: turnsToDegrees(b.readUInt32LE(at + 24)),
      eccentricity: b.readUInt32LE(at + 28) * 1e-9, meanMotion: b.readUInt32LE(at + 32) * 1e-8,
      bstar: b.readFloatLE(at + 36)
    };
  }
  return undefined;
}

function parserTests() {
  const iss = sat.parseResponse(200, ISS, 25544);
  assert.equal(iss.status, 'ok');
  assert.equal(iss.name, 'ISS (ZARYA)');
  assert.deepEqual(iss.elements, {
    epoch: 1796991925, epochMs: 71, inclination: 51.6304, raan: 142.4578, argPerigee: 118.3226,
    meanAnomaly: 241.8488, eccentricity: 0.0007181, meanMotion: 15.49835282, bstar: 0.00013783});
  assert.equal(sat.parseResponse(200, HST, 20580).status, 'ok');
  const gps = sat.parseResponse(200, GPS, 48859);
  assert.equal(gps.status, 'ok', 'deep-space orbits have full elements');
  const gpsOmm = JSON.parse(GPS)[0];
  assert.equal(gps.elements.meanMotion, gpsOmm.MEAN_MOTION);
  assert.equal(gps.elements.eccentricity, gpsOmm.ECCENTRICITY);
  assert.equal(gps.elements.inclination, gpsOmm.INCLINATION);
  assert.equal(gps.deepSpace, undefined);
  assert.equal(sat.parseResponse(404, NOT_FOUND, 99999999).status, 'not_found');
  assert.equal(sat.parseResponse(200, NOT_FOUND, 99999999).status, 'not_found');
  assert.equal(sat.parseResponse(200, '[]', 25544).status, 'not_found');
  assert.equal(sat.parseResponse(200, '[{"NORAD_CAT_ID": 25544', 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, '{"a": 1}', 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, '<html>', 25544).status, 'invalid');
  assert.equal(sat.parseResponse(500, '', 25544).status, 'failed');
  assert.equal(sat.parseResponse(403, 'denied', 25544).status, 'failed');
  assert.match(sat.parseResponse(200, ISS, 20580).reason, /NORAD/);   // answer for another satellite

  const change = (text, field, value) => text.replace(new RegExp('"' + field + '":[^,}]*'),
                                                     '"' + field + '":' + value);
  for (const field of ['MEAN_MOTION', 'ECCENTRICITY', 'INCLINATION', 'RA_OF_ASC_NODE',
                       'ARG_OF_PERICENTER', 'MEAN_ANOMALY', 'BSTAR']) {
    for (const bad of ['null', '"x"', '1e999', '-1e999']) {
      const result = sat.parseResponse(200, change(ISS, field, bad), 25544);
      assert.equal(result.status, 'invalid', field + ' ' + bad);
    }
  }
  assert.equal(sat.parseResponse(200, ISS.replace('"NORAD_CAT_ID":25544,', ''), 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, change(ISS, 'ECCENTRICITY', '1'), 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, change(ISS, 'ECCENTRICITY', '0.9999999'), 25544).status, 'ok');
  assert.equal(sat.parseResponse(200, change(ISS, 'ECCENTRICITY', '-0.1'), 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, change(ISS, 'MEAN_MOTION', '0'), 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, change(ISS, 'MEAN_MOTION', '-15'), 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, change(ISS, 'MEAN_MOTION', '6.4'), 25544).status, 'ok');
  assert.equal(sat.parseResponse(200, change(ISS, 'MEAN_MOTION', '6.41'), 25544).status, 'ok');
  assert.equal(sat.parseResponse(200, change(ISS, 'MEAN_MOTION', '1.0027'), 25544).status, 'ok');
  assert.equal(sat.parseResponse(200, change(ISS, 'MEAN_MOTION', '60'), 25544).status, 'invalid');
  assert.equal(sat.parseResponse(200, change(ISS, 'INCLINATION', '181'), 25544).status, 'invalid');
  // A bad epoch is refused; no zone suffix other than Z.
  for (const epoch of ['', '2026-12-11', '2026-12-11 12:25:25', '2026-13-11T12:25:25', '2026-02-30T00:00:00',
                       '2026-12-11T24:00:00', '2026-12-11T12:25:25+01:00', '1969-12-31T23:59:59']) {
    assert.equal(sat.parseEpoch(epoch), null, epoch);
  }
  assert.equal(sat.parseResponse(200, ISS.replace('2026-12-11T12:25:25.070592', 'soon'), 25544).status, 'invalid');
  assert.deepEqual(sat.parseEpoch('2026-12-11T12:25:25'), {seconds: 1796991925, ms: 0});
  assert.deepEqual(sat.parseEpoch('2026-12-11T12:25:25Z'), {seconds: 1796991925, ms: 0});
  assert.deepEqual(sat.parseEpoch('2026-12-11T12:25:25.5'), {seconds: 1796991925, ms: 500});
  assert.deepEqual(sat.parseEpoch('2026-12-11T12:25:25.9996'), {seconds: 1796991926, ms: 0});
  assert.deepEqual(sat.parseEpoch('2024-02-29T00:00:00'), {seconds: 1709164800, ms: 0});
  assert.deepEqual(sat.parseEpoch('1970-01-01T00:00:00.000001'), {seconds: 0, ms: 0});

  // The epoch is UTC whatever the phone's time zone is.
  for (const zone of ['America/Los_Angeles', 'Asia/Kolkata', 'Pacific/Auckland', 'UTC']) {
    const out = childProcess.execFileSync(process.execPath, ['-e',
      'const s = require(process.argv[1]); console.log(JSON.stringify(s.parseEpoch(process.argv[2])))',
      path.join(__dirname, '../../src/pkjs/satellites.js'), '2026-12-11T12:25:25.070592'],
      {env: {...process.env, TZ: zone}}).toString();
    assert.deepEqual(JSON.parse(out), {seconds: 1796991925, ms: 71}, zone);
  }

  // Long object names are cut at 31 bytes and control characters removed.
  const long = ISS.replace('ISS (ZARYA)', 'A'.repeat(50) + '\\u0007');
  assert.equal(sat.parseResponse(200, long, 25544).name, 'A'.repeat(31));

  // The settings text: integers 1 to 999999999, no repeats, at most 32; nothing usable restores the defaults.
  assert.deepEqual(sat.parseIdList('25544, 20580;20580 0 -5 abc 1.5 1000000000 7530'), [25544, 20580, 7530]);
  assert.deepEqual(sat.parseIdList(''), sat.defaultIds());
  assert.deepEqual(sat.parseIdList('x, y'), sat.defaultIds());
  assert.equal(sat.parseIdList(Array.from({length: 40}, (_, i) => i + 1).join(',')).length, 32);
  assert.equal(sat.defaultIds().length, 14);
  assert.ok(sat.defaultIds().includes(51850) && sat.defaultIds().includes(60133), 'GOES 18 and 19');
  assert.ok(sat.validIdList([1, 999999999]));
  assert.ok(!sat.validIdList([]));
  assert.ok(!sat.validIdList([1, 1]));
  assert.ok(!sat.validIdList([0]));
  assert.ok(!sat.validIdList('25544'));
}

function encodingTests() {
  // float32: the same bits as the platform's.
  const values = [0, -0, 1, -1, 0.00013783, -0.0001, 3.4e38, 1.17549435e-38, 1e-40, 1.4e-45, 1e-46,
                  0.1, 16777217, 2 - 2 ** -24, 1 - 2 ** -25, 123456.789];
  for (let i = 0; i < 2000; ++i) values.push((Math.random() - 0.5) * Math.pow(10, Math.random() * 12 - 6));
  for (const value of values) {
    const expected = Buffer.alloc(4);
    expected.writeFloatLE(value);
    assert.equal(hex(sat.float32Bytes(value)), expected.toString('hex'), String(value));
  }

  // Blob 0 for one satellite, by hand: header, one 8-byte record, then the string table
  // "\0Satellites\0" (offset 1), "25544\0" (offset 12), "ISS\0" (offset 18).
  const blob0 = sat.encodeCatalogBlob([{id: 25544, name: 'ISS'}]);
  assert.equal(hex(blob0),
    '0100' + '0800' + '14000000' + '1c000000' + '0100' + '0100' + '0000' + '0100' +   // header (default_object 1: the ISS)
    '0c00' + '1200' + '0000' + '00' + '00' +                                            // record
    '00' + Buffer.from('Satellites').toString('hex') + '00' + Buffer.from('25544').toString('hex') + '00' +
    Buffer.from('ISS').toString('hex') + '00');
  // A satellite without a name yet has name offset 0; repeated names share a string.
  const two = sat.encodeCatalogBlob([{id: 25544, name: ''}, {id: 7530, name: 'AO-7'}, {id: 1, name: 'AO-7'}]);
  // strings: \0 Satellites\0 25544\0 7530\0 AO-7\0 1\0 -> offsets 0, 1, 12, 18, 23, 28
  assert.equal(two.length, 20 + 24 + 1 + 11 + 6 + 5 + 5 + 2);
  assert.deepEqual(two.slice(20, 28), [12, 0, 0, 0, 0, 0, 0, 0]);
  assert.deepEqual(two.slice(28, 36), [18, 0, 23, 0, 1, 0, 0, 0]);
  assert.deepEqual(two.slice(36, 44), [28, 0, 23, 0, 2, 0, 0, 0]);

  // default_object (header +18) is the ISS's index + 1 in the given order; 0 without the ISS.
  const defaultObject = rows => { const b = sat.encodeCatalogBlob(rows); return b[18] | (b[19] << 8); };
  assert.equal(defaultObject([{id: 20580, name: 'Hubble'}, {id: 25544, name: 'ISS'}, {id: 7530, name: 'AO-7'}]), 2);
  assert.equal(defaultObject([{id: 25544, name: ''}, {id: 7530, name: 'AO-7'}]), 1);
  assert.equal(defaultObject([{id: 20580, name: 'Hubble'}, {id: 7530, name: 'AO-7'}]), 0);
  assert.equal(two[18] | (two[19] << 8), 1, 'the ISS is the first of three rows');

  // Blob 1 hand-computed (exact decimal arithmetic) for the ISS and Hubble fixtures.
  const rows = [
    {id: 25544, elements: sat.parseResponse(200, ISS, 25544).elements},
    {id: 20580, elements: sat.parseResponse(200, HST, 20580).elements},
    {id: 99999, elements: null}
  ];
  const blob1 = sat.encodeElementsBlob(rows);
  assert.equal(blob1.length, 8 + 3 * 40);
  assert.equal(hex(blob1.slice(0, 8)), '5301280003000000');
  assert.equal(hex(blob1.slice(8, 48)),
    'c8630000b5eb1b6b47000100' + '0907b724' + 'aca64d65' + 'd4f82354' + 'fe3afbab' + '14f50a00' +
    '129c605c' + '75861039');
  assert.equal(hex(blob1.slice(48, 88)),
    '645000000efc1b6b30020100' + '8aa43f14' + 'c48304da' + '9d5a41e6' + '162fc719' + 'dcda0200' +
    'e58e595b' + '58e83d39');
  assert.equal(hex(blob1.slice(88, 128)), '9f860100' + '00'.repeat(36));
  assert.equal(sat.encodeElementsBlob([{id: 1, elements: null}]), null);

  // A row with a period of 225 minutes or more has the DEEP_SPACE bit as well as VALID, and the
  // full elements; a row just below does not.
  const geo = sat.parseResponse(200, JSON.stringify([{...JSON.parse(ISS)[0], NORAD_CAT_ID: 43700,
    MEAN_MOTION: 1.0027, ECCENTRICITY: 0.0003}]), 43700);
  const deep = sat.encodeElementsBlob([{id: 43700, elements: geo.elements}]);
  assert.equal(deep.length, 8 + 40);
  assert.equal(deep[8 + 10], 3, 'VALID | DEEP_SPACE');
  assert.equal(Buffer.from(deep).readUInt32LE(8 + 32), 100270000);
  assert.equal(Buffer.from(deep).readUInt32LE(8 + 28), 300000);
  const decoded = decodeElements(deep, 43700);
  assert.ok(decoded, 'deep space has usable elements');
  assert.ok(Math.abs(decoded.meanMotion - 1.0027) < 1e-8);
  const mixed = Buffer.from(sat.encodeElementsBlob([...rows, {id: 43700, elements: geo.elements}]));
  assert.equal(mixed.readUInt16LE(4), 4);
  assert.equal(mixed[8 + 10], 1);
  assert.equal(mixed[8 + 3 * 40 + 10], 3);
  const edge = mm => Buffer.from(sat.encodeElementsBlob([{id: 1,
    elements: sat.parseResponse(200, JSON.stringify([{...JSON.parse(ISS)[0], NORAD_CAT_ID: 1,
      MEAN_MOTION: mm}]), 1).elements}]));
  assert.equal(edge(6.4)[8 + 10], 3, '225 min exactly is deep space');
  assert.equal(edge(6.41)[8 + 10], 1);

  // Fixed-point round trip, decoded as the watch does: angles within 1e-7 degrees, e within 1e-9,
  // mean motion within 1e-8 rev/day, epoch within a millisecond, bstar as a float.
  for (const [text, norad] of [[ISS, 25544], [HST, 20580]]) {
    const omm = JSON.parse(text)[0];
    const decoded = decodeElements(blob1, norad);
    assert.ok(Math.abs(decoded.epoch - (Date.UTC(2026, 11, 11, norad === 25544 ? 12 : 13,
      norad === 25544 ? 25 : 35, norad === 25544 ? 25 : 10) / 1000 + (norad === 25544 ? 0.070592 : 0.559616))) < 0.001);
    assert.ok(Math.abs(decoded.inclination - omm.INCLINATION) < 1e-7);
    assert.ok(Math.abs(decoded.raan - omm.RA_OF_ASC_NODE) < 1e-7);
    assert.ok(Math.abs(decoded.argPerigee - omm.ARG_OF_PERICENTER) < 1e-7);
    assert.ok(Math.abs(decoded.meanAnomaly - omm.MEAN_ANOMALY) < 1e-7);
    assert.ok(Math.abs(decoded.eccentricity - omm.ECCENTRICITY) < 1e-9);
    assert.ok(Math.abs(decoded.meanMotion - omm.MEAN_MOTION) < 1e-8);
    assert.equal(decoded.bstar, Math.fround(omm.BSTAR));
  }
  assert.equal(decodeElements(blob1, 99999), null);
  // Angles outside 0..360 wrap; 360 itself is 0 turns.
  const wrapped = sat.encodeElementsBlob([{id: 1, elements: {
    epoch: 1, epochMs: 0, inclination: 0, raan: 360, argPerigee: -90, meanAnomaly: 450, eccentricity: 0,
    meanMotion: 1, bstar: -1e-5}}]);
  const w = Buffer.from(wrapped);
  assert.deepEqual([w.readUInt32LE(8 + 16), w.readUInt32LE(8 + 20), w.readUInt32LE(8 + 24)],
                   [0, 3221225472, 1073741824]);
}

/* Directory entry of the satellite catalog, or undefined. */
function entryOf(h) {
  return readDirectory(h.phone.directoryBytes()).find(entry => entry.id === ID);
}

async function refreshTests() {
  // Enabling: the fetch starts at once, the catalog appears in the directory, and a finished
  // fetch sends the directory again with the elements' checksum.
  let h = harness();
  assert.equal(h.phone.directoryBytes()[0], 0, 'disabled: no entry');
  h.sats.configure(true, sat.defaultIds());
  assert.equal(h.directories().length, 1);
  assert.equal(entryOf(h).title, 'Satellites');
  assert.equal(entryOf(h).provider, 2);
  assert.equal(entryOf(h).flags, 7);
  // header 20 + 14 records of 8 + strings: 1 + 11 (title) + 83 (ids) + 99 (default names)
  assert.equal(entryOf(h).length[0], 326);
  assert.equal(entryOf(h).length[1], 0);
  assert.equal(entryOf(h).checksum[1], 0);
  assert.equal(h.requests.length, 0, 'the permission query comes first');
  await tick();
  assert.deepEqual(h.permissionCalls, ['Internet/celestrak.org']);
  assert.equal(h.requests.length, 1);
  assert.equal(h.requests[0].url, 'https://celestrak.org/NORAD/elements/gp.php?CATNR=25544&FORMAT=JSON');
  assert.equal(h.requests[0].timeoutMs, 15000);
  await h.settle();
  // One request per satellite, one at a time, at least a second apart.
  assert.deepEqual(h.requests.map(r => r.norad), sat.defaultIds());
  for (let i = 1; i < h.requests.length; ++i) assert.ok(h.requests[i].at - h.requests[i - 1].at >= 1000, String(i));
  assert.equal(h.permissionCalls.length, 1, 'one permission query per batch');
  // ISS and Hubble have elements; the others were not found.
  assert.equal(h.directories().length, 2);
  const entry = entryOf(h);
  assert.equal(entry.length[1], 8 + 14 * 40);
  const stored = JSON.parse(h.storage[sat.STORE_KEY]);
  assert.equal(stored.items['25544'].elements.epoch, 1796991925);
  assert.equal(stored.items['48274'].status, 'not_found');
  const lines = h.sats.statusLines();
  assert.equal(lines[0], 'ISS (25544): 5h old');
  assert.equal(lines[1], 'Tiangong (48274): not found');
  assert.equal(lines[2], 'Hubble (20580): 4h old');
  // Elements and names reach the watch through the transfers.
  const blob1 = receive(h, 1);
  assert.equal(fnv1a(blob1), entry.checksum[1]);
  assert.equal(decodeElements(blob1, 25544).inclination.toFixed(4), '51.6304');
  assert.equal(decodeElements(blob1, 48274), null);
  const blob0 = receive(h, 0);
  assert.equal(Buffer.from(blob0).readUInt16LE(0), 14);
  assert.ok(Buffer.from(blob0).includes('Tiangong'));

  // Not due again before 24 hours; a retriggered batch makes no request.
  const before = h.requests.length;
  h.sats.trigger();
  await h.settle();
  assert.equal(h.requests.length, before);
  h.advance(2 * HOUR);   // 404s are retried after the 2 h rule, not the 24 h one (no elements)
  h.sats.trigger();
  await h.settle();
  assert.deepEqual(h.requests.slice(before).map(r => r.norad).sort((a, b) => a - b),
                   sat.defaultIds().filter(id => id !== 25544 && id !== 20580).sort((a, b) => a - b));
  // Unchanged elements: nothing to send.
  assert.equal(h.directories().length, 2, 'unchanged elements send no directory');

  // Elements older than 24 h are fetched again; the same elements change nothing, newer ones do.
  h.advance(25 * HOUR);
  const second = h.requests.length;
  h.sats.trigger();
  await h.settle();
  assert.ok(h.requests.slice(second).some(r => r.norad === 25544));
  assert.equal(h.directories().length, 2);
  h.advance(25 * HOUR);
  h.answer = norad => [200, norad === 25544 ? ISS.replace('2026-12-11T12:25:25', '2026-12-12T12:25:25') : NOT_FOUND];
  h.sats.trigger();
  await h.settle();
  assert.equal(h.directories().length, 3, 'a newer epoch changes blob 1');
  assert.notEqual(entryOf(h).checksum[1], entry.checksum[1]);
  assert.equal(JSON.parse(h.storage[sat.STORE_KEY]).items['25544'].elements.epoch, 1796991925 + 86400);
  // An older epoch is ignored.
  h.advance(25 * HOUR);
  h.answer = norad => [200, norad === 25544 ? ISS : NOT_FOUND];
  const kept = entryOf(h).checksum[1];
  h.sats.trigger();
  await h.settle();
  assert.equal(JSON.parse(h.storage[sat.STORE_KEY]).items['25544'].elements.epoch, 1796991925 + 86400);
  assert.equal(entryOf(h).checksum[1], kept);
  assert.equal(h.directories().length, 3);

  // No answer (timeout, network error): the cache stays, the entry is not resent. Such a try never
  // reached CelesTrak, so the next trigger may repeat it after a minute.
  h = harness({answer: () => [0, '']});
  h.sats.configure(true, [25544, 20580]);
  await h.settle();
  assert.equal(h.requests.length, 2);
  assert.equal(entryOf(h).length[1], 0);
  assert.deepEqual(h.sats.statusLines(), ['Orbital elements not downloaded yet']);
  h.advance(2 * 60 * 1000);
  h.phone.onRequest([ID & 255, ID >> 8, 4]);   // the watch's refresh request (mask bit 2)
  await h.settle();
  assert.equal(h.requests.length, 4, 'a try without an answer is repeated after a minute');
  assert.equal(h.sent.filter(m => m.CAT_END).length, 0, 'a refresh request gets no CAT_END');
  h.phone.onRequest([ID & 255, ID >> 8, 4]);
  h.sats.trigger();
  await h.settle();
  assert.equal(h.requests.length, 4, 'not again within the minute');
  // Answered tries wait two hours, whatever the trigger; bit 3 (hold Down) also fetches data that
  // is not stale, but never within two hours of the last fetch (CelesTrak's update interval).
  h.advance(2 * 60 * 1000);
  h.answer = norad => [200, norad === 25544 ? ISS : HST];
  h.sats.trigger();
  await h.settle();
  assert.equal(h.requests.length, 6);
  h.advance(2 * 60 * 1000);
  h.phone.onRequest([ID & 255, ID >> 8, 12]);
  await h.settle();
  assert.equal(h.requests.length, 6, 'bit 3 waits two hours after an answered fetch');
  h.advance(2 * HOUR);
  h.phone.onRequest([ID & 255, ID >> 8, 4]);
  await h.settle();
  assert.equal(h.requests.length, 6, 'bit 2 leaves fresh data alone');
  h.phone.onRequest([ID & 255, ID >> 8, 12]);
  await h.settle();
  assert.equal(h.requests.length, 8, 'bit 3 refetches fresh data after two hours');
  h.advance(2 * HOUR);
  h.advance(2 * HOUR + 1000);
  h.answer = norad => [200, norad === 25544 ? ISS : HST];
  h.sats.trigger();
  await h.settle();
  assert.equal(h.requests.length, 8);
  const good = entryOf(h);
  assert.equal(good.length[1], 8 + 2 * 40);
  h.advance(25 * HOUR);
  h.answer = () => [0, ''];
  h.sats.trigger();
  await h.settle();
  assert.equal(h.requests.length, 10);
  assert.equal(entryOf(h).checksum[1], good.checksum[1], 'a failed refresh keeps the cache');
  assert.match(h.sats.statusLines()[0], /old$/);
  // CelesTrak blocks addresses that keep asking after an error: the first HTTP error ends the
  // batch, a 4xx pauses all queries for two hours, a 5xx for 15 minutes.
  for (const [code, pause] of [[403, 2 * HOUR], [503, 15 * 60 * 1000]]) {
    const e = harness({answer: () => [code, 'Data is updated once every 2 hours.']});
    e.sats.configure(true, [25544, 20580, 48859]);
    await e.settle();
    assert.equal(e.requests.length, 1, `HTTP ${code} ends the batch`);
    e.advance(pause - 120 * 1000);
    e.sats.trigger();
    e.phone.onRequest([ID & 255, ID >> 8, 12]);
    await e.settle();
    assert.equal(e.requests.length, 1, `no query during the pause after HTTP ${code}`);
    e.advance(5 * 60 * 1000);
    e.answer = () => [200, NOT_FOUND];
    e.sats.trigger();
    await e.settle();
    assert.ok(e.requests.length > 1, `queries resume after the pause after HTTP ${code}`);
  }
  // Server errors and garbage keep the cache too.
  for (const reply of [[500, 'oops'], [200, 'No GP data found'], [200, '[{}]'], [200, '[]'], [403, '']]) {
    h.advance(25 * HOUR);
    h.answer = () => reply;
    h.sats.trigger();
    await h.settle();
    assert.equal(entryOf(h).checksum[1], good.checksum[1], JSON.stringify(reply));
  }

  // A request that never answers times out (watchdog) and the batch carries on.
  h = harness({answer: () => null});
  h.sats.configure(true, [25544, 20580]);
  await tick();
  assert.equal(h.requests.length, 1);
  h.advance(16000);
  assert.equal(h.requests.length, 1);
  h.advance(2000);
  await tick();
  h.advance(1000);
  assert.equal(h.requests.length, 2);
  h.requests[1].done(200, HST);          // answers on time
  h.requests[0].done(200, ISS);          // a late answer for the first one is ignored
  assert.equal(JSON.parse(h.storage[sat.STORE_KEY]).items['25544'].status, 'failed');
  assert.equal(JSON.parse(h.storage[sat.STORE_KEY]).items['20580'].status, 'ok');

  // Permission: denied makes no request and says so; prompt, a missing API and a rejected query attempt.
  h = harness({permission: 'denied'});
  h.sats.configure(true, [25544]);
  await h.settle();
  assert.equal(h.requests.length, 0);
  assert.equal(h.sats.statusLines()[0], 'ISS (25544): internet access off in the Pebble app');
  assert.equal(entryOf(h).length[1], 0, 'the catalog is still offered');
  h.permissionState = 'granted';
  h.sats.trigger();   // allowed later: the next trigger attempts at once
  await h.settle();
  assert.equal(h.requests.length, 1);
  assert.equal(h.sats.statusLines()[0], 'ISS (25544): 5h old');
  for (const options of [{permission: 'prompt'}, {noPermissionApi: true}, {permissionRejects: true}]) {
    h = harness(options);
    h.sats.configure(true, [25544]);
    await h.settle();
    assert.equal(h.requests.length, 1, JSON.stringify(options));
  }
  h = harness({permissionRejects: true, answer: () => [0, '']});   // PERMISSION_DENIED as a network error
  h.sats.configure(true, [25544]);
  await h.settle();
  assert.equal(h.requests.length, 1);
  assert.deepEqual(h.sats.statusLines(), ['Orbital elements not downloaded yet']);

  // Disabled: no fetch, no entry, whatever triggers. Turning it off removes the entry and
  // cancels what is queued.
  h = harness();
  h.sats.trigger();
  await h.settle();
  assert.equal(h.requests.length, 0);
  assert.equal(h.phone.directoryBytes()[0], 0);
  h.sats.configure(false, sat.defaultIds());
  assert.equal(h.directories().length, 0, 'nothing to send for a catalog that was never there');
  h.sats.configure(true, [25544, 20580]);
  await h.settle();
  assert.equal(h.requests.length, 2);
  assert.ok(entryOf(h));
  const sentBefore = h.directories().length;
  h.sats.configure(false, [25544, 20580]);
  assert.equal(entryOf(h), undefined);
  assert.equal(h.directories().length, sentBefore + 1);
  assert.equal(h.directories().at(-1).CAT_DIRECTORY[0], 0);
  h.advance(30 * HOUR);
  h.sats.trigger();
  await h.settle();
  assert.equal(h.requests.length, 2);
  // Turning it on again offers the cached elements without a new fetch.
  h.sats.configure(true, [25544, 20580]);
  await h.settle();
  assert.equal(h.requests.length, 4, 'stale elements are fetched on enabling');
  // Turning it off during a batch stops the remaining requests.
  h = harness({answer: () => null});
  h.sats.configure(true, [25544, 20580, 7530]);
  await tick();
  h.sats.configure(false, [25544, 20580, 7530]);
  h.requests[0].done(0, '');
  await h.settle();
  assert.equal(h.requests.length, 1);

  // Changing the list: new entries are fetched, blob 0 changes, dropped ones are forgotten.
  h = harness();
  h.sats.configure(true, [25544]);
  await h.settle();
  const one = entryOf(h);
  h.sats.configure(true, [25544, 48859]);
  assert.notEqual(entryOf(h).checksum[0], one.checksum[0]);
  await h.settle();
  assert.deepEqual(h.requests.map(r => r.norad), [25544, 48859]);
  assert.match(h.sats.statusLines()[1], /^NAVSTAR 81 \(USA 319\) \(48859\): \d+h old$/);
  const names = receive(h, 0);
  assert.ok(Buffer.from(names).includes('NAVSTAR 81 (USA 319)'));
  assert.equal(entryOf(h).length[1], 8 + 2 * 40);
  const gpsDeep = JSON.parse(GPS)[0];
  const decodedGps = decodeElements(receive(h, 1), 48859);
  assert.ok(decodedGps, 'deep space has usable elements');
  const deepRecord = Buffer.from(receive(h, 1)).subarray(8 + 40, 8 + 80);
  assert.equal(deepRecord.readUInt32LE(0), 48859);
  assert.equal(deepRecord[10], 3, 'VALID and DEEP_SPACE flags');
  assert.equal(deepRecord.readUInt32LE(32), Math.round(gpsDeep.MEAN_MOTION * 1e8));
  assert.equal(deepRecord.readUInt32LE(28), Math.round(gpsDeep.ECCENTRICITY * 1e9));
  h.sats.configure(true, [20580]);
  assert.deepEqual(Object.keys(JSON.parse(h.storage[sat.STORE_KEY]).items), []);
  await h.settle();

  // A 0.7.x store has a flag-only 'deep_space' item: it has no elements and is fetched again,
  // even in a fresh cache, and the answer replaces it.
  {
    const old = harness();
    old.storage[sat.STORE_KEY] = JSON.stringify({version: 1, permission: 'granted', items: {
      25544: {status: 'ok', name: 'ISS (ZARYA)', elements: JSON.parse(JSON.stringify(
        sat.parseResponse(200, ISS, 25544).elements)), fetchedAt: START - HOUR,
        attemptAt: START - HOUR, attemptAnswered: true},
      48859: {status: 'deep_space', name: 'NAVSTAR 81 (USA 319)',
        deepSpace: {meanMotion: 2.00566, eccentricity: 0.0003}, fetchedAt: START - HOUR,
        attemptAt: START - 5 * HOUR, attemptAnswered: true}}});
    const migrated = harness({storage: old.storage});
    migrated.sats.configure(true, [25544, 48859]);
    await migrated.settle();
    assert.deepEqual(migrated.requests.map(r => r.norad), [48859], 'only the deep-space item is due');
    const record = JSON.parse(migrated.storage[sat.STORE_KEY]).items[48859];
    assert.equal(record.status, 'ok');
    assert.ok(record.elements);
    assert.equal(record.deepSpace, undefined);
    // A refresh of all that finds a legacy item, even a recently fetched one, fetches it.
    const legacy = harness();
    legacy.storage[sat.STORE_KEY] = JSON.stringify({version: 1, permission: 'granted', items: {
      48859: {status: 'deep_space', deepSpace: {meanMotion: 2.00566, eccentricity: 0.0003},
              fetchedAt: START - 1000, attemptAt: START - 5 * HOUR, attemptAnswered: true}}});
    const other = harness({storage: legacy.storage});
    other.sats.configure(true, [48859]);
    other.sats.trigger(true);
    await other.settle();
    assert.equal(other.requests.length, 1);
  }

  // A restart reads the cache back: the same blobs, no fetch while fresh.
  h = harness();
  h.sats.configure(true, [25544, 20580]);
  await h.settle();
  const checksums = entryOf(h).checksum;
  const again = harness({storage: h.storage});
  again.clock.now = h.clock.now;
  again.sats.configure(true, [25544, 20580], true);
  assert.deepEqual(entryOf(again).checksum, checksums);
  assert.equal(again.directories().length, 0, 'quiet: the caller sends the directory');
  await again.settle();
  assert.equal(again.requests.length, 0);

  // Blob-1 requests. Without elements: END status 7 and a fetch; with them: the cached blob,
  // however old. One request is fresh enough not to fetch again.
  h = harness({answer: () => [0, '']});
  h.sats.configure(true, [25544]);
  await h.settle();
  const first = h.requests.length;
  h.advance(3 * HOUR);
  h.answer = norad => [200, norad === 25544 ? ISS : NOT_FOUND];
  h.phone.onRequest([ID & 255, ID >> 8, 2]);
  assert.deepEqual(h.sent.at(-1).CAT_END, [0xF0, 0xFF, 1, 7, 0, 0]);
  await h.settle();
  assert.equal(h.requests.length, first + 1);
  assert.equal(h.directories().length, 2, 'the fetch sends a new directory');
  const sentCount = h.sent.length;
  const cached = receive(h, 1);
  assert.equal(decodeElements(cached, 25544).meanMotion.toFixed(8), '15.49835282');
  h.advance(40 * HOUR);   // stale: the old blob is still sent, and a refresh is started
  h.answer = () => [0, ''];
  const staleSent = h.sent.length;
  const old = receive(h, 1);
  assert.deepEqual(old, cached);
  await h.settle();
  assert.equal(h.requests.length, first + 2);
  assert.ok(h.sent.length > staleSent && sentCount > 0);
  // Mask 3 sends blob 0 and then blob 1; mask 1 never asks for a fetch.
  const count = h.requests.length;
  h.phone.onRequest([ID & 255, ID >> 8, 3]);
  assert.equal(h.sent.at(-1).CAT_BEGIN[2], 0);
  h.ack(0, 0);
  for (let seq = 0; h.sent.at(-1).CAT_CHUNK; ++seq) {
    const chunk = h.sent.at(-1);
    if (!chunk.CAT_CHUNK) break;
    h.ack(0, seq + 1);
  }
  h.ack(0, h.sent.at(-1).CAT_END[4] | (h.sent.at(-1).CAT_END[5] << 8));
  assert.equal(h.sent.at(-1).CAT_BEGIN[2], 1);
  assert.equal(h.requests.length, count);
  // A request while disabled is answered with 7 and starts nothing.
  h.sats.configure(false, [25544]);
  const idle = h.requests.length;
  h.phone.onRequest([ID & 255, ID >> 8, 2]);
  assert.deepEqual(h.sent.at(-1).CAT_END, [0xF0, 0xFF, 1, 7, 0, 0]);
  await h.settle();
  assert.equal(h.requests.length, idle);
}

function sortTests() {
  const sorted = sat.sortRows([
    {id: 99001, name: ''}, {id: 25544, name: 'ISS'}, {id: 7530, name: 'AO-7'},
    {id: 43013, name: 'NOAA 20'}, {id: 20580, name: 'Hubble'}, {id: 99000, name: ''},
    {id: 50000, name: 'hubble'}, {id: 43017, name: 'AO-91'}
  ]);
  assert.deepEqual(sorted.map(row => row.id), [7530, 43017, 20580, 50000, 25544, 43013, 99000, 99001]);
  // The default list: blob 0 names come out in alphabetical order, and each record's
  // element_index points at the blob-1 record of the same NORAD number.
  const store = new Map();
  const phone = sat.createSatellites({
    storage: {getItem: key => store.get(key) ?? null, setItem: (key, value) => store.set(key, value)},
    log: () => {}, now: () => 0
  });
  {
    const blob0 = Buffer.from(phone.entry().blobs[0]);
    const count = blob0.readUInt16LE(0);
    const names = [];
    for (let i = 0; i < count; ++i) {
      const at = 20 + i * 8;
      const nameOffset = blob0.readUInt16LE(at + 2);
      assert.equal(blob0.readUInt16LE(at + 4), i);
      const strings = blob0.subarray(blob0.readUInt32LE(8));
      names.push(strings.subarray(nameOffset, strings.indexOf(0, nameOffset)).toString());
    }
    const upper = names.map(name => name.toUpperCase());
    assert.deepEqual(upper, upper.slice().sort());
  }
}

async function main() {
  parserTests();
  sortTests();
  encodingTests();
  await refreshTests();
  console.log('Satellite tests passed');
}

main().catch(error => { console.error(error); process.exitCode = 1; });
