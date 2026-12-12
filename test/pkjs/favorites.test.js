'use strict';

/* The phone side of the Favorites catalog (#7): src/pkjs/favorites.js and its wiring in index.js
 * and config.js. Run by companion.test.js, or alone: node test/pkjs/favorites.test.js */
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const {createFavorites, limitFor, encodeRef, decodeRef} =
  require('../../src/pkjs/favorites');
const buildConfig = require('../../src/pkjs/config');

const KEY = 'pebble-pushto-tool.favorites.v1';
const CREDITS = [
  {id: 100, title: 'Test catalog', short_title: 'Test', default_shown: true,
   source: 'Test source', license: 'CC0-1.0'},
  {id: 300, title: 'Another', short_title: 'Other', default_shown: true,
   source: 'Test source', license: 'CC0-1.0'}
];
const objects = (prefix, count) =>
  Array.from({length: count}, (_, i) => [prefix + i, i === 1 ? 'Name & <one>' : '']);
const INDEX = {catalogs: [
  {id: 100, slug: 'test', title: 'Test catalog', objects: objects('A', 600)},
  {id: 300, slug: 'another', title: 'Another', objects: objects('B', 5)}
]};

const entry = (catalogId, index) => ({catalogId, index, objectId: INDEX.catalogs
  .find(c => c.id === catalogId).objects[index][0]});

/* The module alone, with its own storage and a message log. */
function unit(stored, index = INDEX) {
  const storage = stored === undefined ? {} : {[KEY]: JSON.stringify(stored)};
  const sent = [];
  const logs = [];
  const favorites = createFavorites({
    storage: {getItem: key => storage[key] || null, setItem: (key, value) => { storage[key] = value; }},
    index, send: (message, done) => { sent.push(message); done(true); }, log: text => logs.push(text)
  });
  return {favorites, storage, sent, logs, saved: () => JSON.parse(storage[KEY])};
}

const setBytes = (...changes) => [].concat(...changes.map(([id, index, state]) =>
  [...encodeRef(id, index), state]));
const results = sent => sent.map(m => Array.from(m.FAV_RESULT));

function encoding() {
  assert.deepEqual(encodeRef(100, 0), [100, 0, 0]);
  // catalog ID in bits 0-14, index in bits 15-23
  assert.deepEqual(encodeRef(0x7FFF, 511), [0xFF, 0xFF, 0xFF]);
  assert.deepEqual(encodeRef(0x1234, 1), [0x34, 0x92, 0x00]);
  assert.deepEqual(encodeRef(1, 511), [0x01, 0x80, 0xFF]);
  for (const [id, index] of [[1, 0], [100, 511], [0x7FFF, 511], [0x2a1b, 256]]) {
    assert.deepEqual(decodeRef(encodeRef(id, index), 0), {catalogId: id, index});
    assert.deepEqual(decodeRef([9, ...encodeRef(id, index)], 1), {catalogId: id, index});
  }
}

function limits() {
  assert.equal(limitFor('emery'), 100);
  assert.equal(limitFor('gabbro'), 100);
  for (const platform of ['flint', 'basalt', 'chalk', 'diorite', '']) {
    assert.equal(limitFor(platform), 50, platform);
  }
}

function changes() {
  const t = unit();
  // Add two, in order; each change gets its own result.
  t.favorites.onSet(setBytes([100, 3, 1], [300, 2, 1]), 100);
  assert.deepEqual(results(t.sent), [[...encodeRef(100, 3), 1], [...encodeRef(300, 2), 1]]);
  assert.deepEqual(t.saved(), [entry(100, 3), entry(300, 2)]);
  // Absolute, not a toggle: adding again and removing something that is not there are harmless.
  t.sent.length = 0;
  t.favorites.onSet(setBytes([100, 3, 1], [100, 4, 0]), 100);
  assert.deepEqual(results(t.sent), [[...encodeRef(100, 3), 1], [...encodeRef(100, 4), 0]]);
  assert.equal(t.favorites.count(), 2);
  // Remove.
  t.sent.length = 0;
  t.favorites.onSet(setBytes([100, 3, 0]), 100);
  assert.deepEqual(results(t.sent), [[...encodeRef(100, 3), 0]]);
  assert.deepEqual(t.saved(), [entry(300, 2)]);
  // Invalid references: unknown catalog, index out of range, high index, bad state.
  t.sent.length = 0;
  t.favorites.onSet(setBytes([999, 0, 1], [300, 5, 1], [300, 511, 1], [300, 1, 2], [999, 0, 0]), 100);
  assert.deepEqual(results(t.sent).map(r => r[3]), [3, 3, 3, 3, 3]);
  assert.equal(t.favorites.count(), 1);
  // A message holds at most 8 changes; a short tail is ignored.
  t.sent.length = 0;
  const many = Array.from({length: 10}, (_, i) => [100, i, 1]);
  t.favorites.onSet(setBytes(...many).concat([1, 2]), 100);
  assert.equal(t.sent.length, 8);
  // Nothing is stored for a message that changes nothing.
  const before = t.storage[KEY];
  t.favorites.onSet(setBytes([100, 0, 1]), 100);
  assert.equal(t.storage[KEY], before);
}

function full() {
  const t = unit(Array.from({length: 50}, (_, i) => entry(100, i)));
  // A 50-entry watch cannot add a 51st, but it can remove, and a favorite already there is fine.
  t.favorites.onSet(setBytes([100, 60, 1], [100, 7, 1], [100, 7, 0], [100, 60, 1]), 50);
  assert.deepEqual(results(t.sent).map(r => r[3]), [2, 1, 0, 1]);
  assert.equal(t.favorites.count(), 50);
  // A 100-entry watch still has room; the master list never passes 100.
  t.sent.length = 0;
  const big = unit(Array.from({length: 99}, (_, i) => entry(100, i)));
  big.favorites.onSet(setBytes([100, 200, 1], [100, 201, 1]), 100);
  assert.deepEqual(results(big.sent).map(r => r[3]), [1, 2]);
  assert.equal(big.favorites.count(), 100);
}

function list() {
  const t = unit([entry(100, 3), entry(300, 2), entry(100, 9)]);
  t.favorites.onRequest(100);
  assert.deepEqual(Array.from(t.sent[0].FAV_LIST),
                   [3, ...encodeRef(100, 3), ...encodeRef(300, 2), ...encodeRef(100, 9)]);
  // Only the first `limit` entries.
  t.favorites.onRequest(2);
  assert.deepEqual(Array.from(t.sent[1].FAV_LIST), [2, ...encodeRef(100, 3), ...encodeRef(300, 2)]);
  const long = unit(Array.from({length: 80}, (_, i) => entry(100, i)));
  long.favorites.onRequest(50);
  assert.equal(long.sent[0].FAV_LIST.length, 1 + 50 * 3);
  assert.equal(long.sent[0].FAV_LIST[0], 50);
  long.favorites.onRequest(100);
  assert.equal(long.sent[1].FAV_LIST.length, 1 + 80 * 3);
  // An empty list is a 1-byte array, never an empty one.
  const empty = unit();
  empty.favorites.onRequest(100);
  assert.deepEqual(Array.from(empty.sent[0].FAV_LIST), [0]);
}

function remapping() {
  // Kept (A3), moved (A5 is now at 8), dropped (A9 is gone; catalog 999 is gone).
  const moved = {catalogs: [{id: 100, slug: 'test', title: 'Test catalog',
    objects: objects('A', 600).map(o => o).filter(o => o[0] !== 'A9').slice()}]};
  moved.catalogs[0].objects.splice(2, 0, ['X1', ''], ['X2', ''], ['X3', '']);
  const t = unit([entry(100, 3), {catalogId: 100, index: 5, objectId: 'A5'},
                  {catalogId: 100, index: 9, objectId: 'A9'},
                  {catalogId: 999, index: 0, objectId: 'Z'}], moved);
  t.favorites.remap();
  const at = id => moved.catalogs[0].objects.findIndex(o => o[0] === id);
  assert.deepEqual(t.saved(), [
    {catalogId: 100, index: at('A3'), objectId: 'A3'},
    {catalogId: 100, index: at('A5'), objectId: 'A5'}]);
  assert.notEqual(at('A3'), 3);
  // Order is kept and the list is saved only when something changed.
  const same = unit([entry(100, 3)]);
  const before = same.storage[KEY];
  same.favorites.remap();
  assert.equal(same.storage[KEY], before);
  assert.equal(unit().storage[KEY], undefined);
  const nothing = unit();
  nothing.favorites.remap();
  assert.equal(nothing.storage[KEY], undefined);
  // Damaged storage is ignored.
  const bad = createFavorites({storage: {getItem: () => '{oops', setItem() {}}, index: INDEX,
                               send() {}, log() {}});
  assert.equal(bad.count(), 0);
}

function hookAndMute() {
  const t = unit();
  t.favorites.replace([{catalogId: 300, objectId: 'B2'}, {catalogId: 100, objectId: 'A7'},
                       {catalogId: 100, objectId: 'nope'}, {catalogId: 5, objectId: 'A1'}]);
  assert.deepEqual(t.saved(), [entry(300, 2), entry(100, 7)]);
  assert.equal(t.logs.length, 2);
  t.favorites.mute(true);
  t.favorites.onSet(setBytes([100, 1, 1]), 100);
  t.favorites.onRequest(100);
  assert.deepEqual(t.sent, []);
  assert.equal(t.favorites.count(), 2);
  t.favorites.mute(false);
  t.favorites.onRequest(100);
  assert.equal(t.sent.length, 1);
}

function pageText() {
  const t = unit([entry(100, 1), entry(300, 0)]);
  assert.deepEqual(t.favorites.pageItems({100: 'Test'}),
                   ['A1 Name & <one> (Test)', 'B0 (Another)']);
  const found = JSON.stringify(buildConfig({catalogCredits: CREDITS, platform: 'emery',
    favorites: t.favorites.pageItems({100: 'Test'}), favoritesLimit: 100}));
  assert.match(found, /Name &amp; &lt;one&gt; \(Test\)/);
  assert.doesNotMatch(found, /first 100/);
  assert.doesNotMatch(found, /Hold Up on the watch/);
}

/* Settings page layout: the section, its texts and the Advanced toggle. */
function layout() {
  const sections = config => config.filter(item => item.type === 'section').map(section =>
    ({title: section.items[0].defaultValue, items: section.items}));
  const empty = buildConfig({catalogCredits: CREDITS, platform: 'emery', favorites: [],
                             favoritesLimit: 100});
  const titles = sections(empty).map(s => s.title);
  assert.deepEqual(titles.slice(0, 3), ['Catalogs', 'Favorites', 'Filters']);
  const emptySection = sections(empty)[1].items;
  assert.equal(emptySection.length, 2);
  assert.equal(emptySection[1].type, 'text');
  assert.match(emptySection[1].defaultValue, /Hold Up on the watch to add the selected object\./);
  assert.ok(!emptySection.some(item => item.messageKey === 'FAVORITES'));
  // Without any page data the page is the same as with an empty list.
  assert.deepEqual(sections(buildConfig({platform: 'emery'}))[1].items.length, 2);
  const labels = Array.from({length: 60}, (_, i) => 'A' + i + ' (Test)');
  const longer = sections(buildConfig({catalogCredits: CREDITS, platform: 'flint', favorites: labels,
                                       favoritesLimit: 50}))[1].items;
  const group = longer.find(item => item.messageKey === 'FAVORITES');
  assert.equal(group.type, 'checkboxgroup');
  assert.equal(group.options.length, 60);
  assert.ok(group.defaultValue.every(on => on === true));
  assert.ok(longer.some(item => /This watch shows the first 50\./.test(item.defaultValue)));
  const advanced = JSON.stringify(buildConfig({platform: 'flint', catalogCredits: CREDITS}));
  assert.match(advanced, /"messageKey":"CFG_FILTER_LISTS"[^}]*Apply filters to Favorites and lists/);
}

/* index.js and the Clay page, with a fake Pebble. */
function companion(storage, platform = 'emery') {
  const listeners = {};
  const sent = [];
  const fakes = {};
  class FakeClay {
    constructor(config) { this.config = config; this.meta = {userData: {}}; fakes.clay = this; }
    setSettings(settings) { this.settings = settings; }
    generateUrl() { return 'data:clay'; }
    getSettings(response) { return JSON.parse(response); }
  }
  const context = {
    console: {log() {}},
    require(id) {
      if (id === '@rebble/clay') return FakeClay;
      if (id.startsWith('./')) return require(path.join(__dirname, '../../src/pkjs', id));
      return id.endsWith('catalog_index.json') ? INDEX : CREDITS;
    },
    setTimeout, clearTimeout,
    localStorage: {getItem: key => storage[key] || null, setItem: (key, value) => { storage[key] = value; }},
    navigator: {},
    Pebble: {
      addEventListener(name, callback) { listeners[name] = callback; },
      openURL() {},
      getActiveWatchInfo() { return {platform}; },
      sendAppMessage(message, success) { sent.push(message); success(); }
    }
  };
  vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../../src/pkjs/index.js'), 'utf8'),
                     context);
  listeners.ready({});
  const hook = value => listeners.webviewclosed({response: encodeURIComponent(JSON.stringify(value))});
  const page = values => {
    const response = {};
    Object.keys(values).forEach(name => { response[name] = {value: values[name]}; });
    listeners.webviewclosed({response: JSON.stringify(response)});
  };
  const open = async () => {
    listeners.showConfiguration({});
    await new Promise(resolve => setTimeout(resolve, 10));
    return fakes.clay;
  };
  const ask = payload => listeners.appmessage({payload});
  const only = key => sent.filter(m => key in m);
  return {listeners, sent, storage, hook, page, open, ask, only, fakes};
}

async function wiring() {
  // Favorites work on every platform and nothing is sent before the watch asks.
  for (const platform of ['emery', 'gabbro', 'flint', 'basalt', 'chalk', 'diorite']) {
    const c = companion({[KEY]: JSON.stringify(Array.from({length: 70}, (_, i) => entry(100, i)))},
                        platform);
    assert.equal(c.only('FAV_LIST').length + c.only('FAV_RESULT').length, 0, platform);
    c.ask({FAV_REQUEST: 1});
    const shown = platform === 'emery' || platform === 'gabbro' ? 70 : 50;
    assert.equal(c.only('FAV_LIST')[0].FAV_LIST[0], shown, platform);
    // Adding at the platform's limit.
    const full = companion({[KEY]: JSON.stringify(Array.from({length: 99}, (_, i) => entry(100, i)))},
                           platform);
    full.ask({FAV_SET: setBytes([100, 300, 1])});
    assert.equal(full.only('FAV_RESULT')[0].FAV_RESULT[3], shown === 70 ? 1 : 2, platform);
  }
  // The platform list matches wscript's low-memory platforms.
  const wscript = fs.readFileSync(path.join(__dirname, '../../wscript'), 'utf8');
  const lowMemory = wscript.match(/LOW_MEMORY_PLATFORMS = \(([^)]*)\)/)[1].match(/\w+/g);
  const targets = JSON.parse(fs.readFileSync(path.join(__dirname, '../../package.json'), 'utf8'))
    .pebble.targetPlatforms;
  assert.ok(targets.length >= 6);
  for (const platform of targets) {
    assert.equal(limitFor(platform), lowMemory.includes(platform) ? 50 : 100, platform);
  }

  // Re-mapping on ready, with the stored list saved when it changed.
  const stale = [entry(100, 3), {catalogId: 100, index: 1, objectId: 'A9'}];
  const r = companion({[KEY]: JSON.stringify(stale)});
  assert.deepEqual(JSON.parse(r.storage[KEY]), [entry(100, 3), entry(100, 9)]);

  // FAV_SET -> FAV_RESULT per change, in order, through the send queue.
  const c = companion({});
  c.ask({FAV_SET: setBytes([100, 2, 1], [100, 2, 1], [300, 4, 1], [77, 0, 1], [100, 2, 0])});
  assert.deepEqual(results(c.only('FAV_RESULT')).map(x => x[3]), [1, 1, 1, 3, 0]);
  assert.deepEqual(JSON.parse(c.storage[KEY]), [entry(300, 4)]);
  // Other appmessage keys still reach their handlers next to these.
  c.ask({FAV_REQUEST: 1, REQ_LOCATION: 1});
  assert.deepEqual(Array.from(c.only('FAV_LIST')[0].FAV_LIST), [1, ...encodeRef(300, 4)]);

  // The hook replaces the list; mute ignores FAV_SET and FAV_REQUEST until a hook without it.
  c.sent.length = 0;
  c.hook({favorites: [{catalogId: 100, objectId: 'A6'}, {catalogId: 300, objectId: 'B1'}], mute: true});
  assert.deepEqual(JSON.parse(c.storage[KEY]), [entry(100, 6), entry(300, 1)]);
  assert.deepEqual(c.sent, []);
  c.ask({FAV_SET: setBytes([100, 8, 1])});
  c.ask({FAV_REQUEST: 1});
  assert.deepEqual(c.sent, []);
  assert.equal(JSON.parse(c.storage[KEY]).length, 2);
  c.hook({favorites: [{catalogId: 100, objectId: 'A6'}, {catalogId: 300, objectId: 'B1'}]});
  c.ask({FAV_REQUEST: 1});
  assert.equal(c.only('FAV_LIST')[0].FAV_LIST[0], 2);
  // The hook does not disturb the settings.
  assert.equal(c.storage['pebble-pushto-tool.settings.v1'], undefined);
}

async function clayPage() {
  const c = companion({[KEY]: JSON.stringify([entry(100, 1), entry(300, 0), entry(100, 5)])});
  const shown = await c.open();
  const group = JSON.stringify(shown.config);
  assert.match(group, /Name &amp; &lt;one&gt; \(Test\)/);
  assert.match(group, /"B0 \(Other\)"/);
  const favoritesSection = shown.config.filter(item => item.type === 'section')[1].items;
  assert.equal(favoritesSection[0].defaultValue, 'Favorites');
  assert.deepEqual(favoritesSection.find(item => item.messageKey === 'FAVORITES').options.length, 3);
  assert.doesNotMatch(group, /This watch shows the first/);
  // Unchecking and saving removes; the rest stays, in order.
  c.page({FAVORITES: [true, false, true]});
  assert.deepEqual(JSON.parse(c.storage[KEY]), [entry(100, 1), entry(100, 5)]);
  // Saving it unchanged writes nothing.
  const before = c.storage[KEY];
  c.page({FAVORITES: [true, true]});
  assert.equal(c.storage[KEY], before);
  // A list that changed while the page was open, or a malformed value, is ignored.
  c.page({FAVORITES: [false, false, false]});
  c.page({FAVORITES: 'x'});
  assert.equal(c.storage[KEY], before);
  // The watch still answers from the updated list.
  c.ask({FAV_REQUEST: 1});
  assert.deepEqual(Array.from(c.only('FAV_LIST')[0].FAV_LIST),
                   [2, ...encodeRef(100, 1), ...encodeRef(100, 5)]);
  // Removing every favorite leaves a page without a checkbox group.
  c.page({FAVORITES: [false, false]});
  assert.equal(c.storage[KEY], '[]');
  const emptyPage = await c.open();
  assert.doesNotMatch(JSON.stringify(emptyPage.config), /"FAVORITES"/);
  assert.match(JSON.stringify(emptyPage.config), /Hold Up on the watch to add the selected object\./);
  // The page opens with no favorites at all, and saves other settings.
  const fresh = companion({});
  assert.ok(await fresh.open());
  fresh.page({CFG_SHOW_TIME: false});
  assert.equal(fresh.only('CFG_SHOW_TIME').length, 2);
  // More favorites than this watch shows: a note.
  const flint = companion({[KEY]: JSON.stringify(Array.from({length: 60}, (_, i) => entry(100, i)))},
                          'flint');
  assert.match(JSON.stringify((await flint.open()).config), /This watch shows the first 50\./);
}

async function filterLists() {
  const c = companion({});
  assert.equal(c.only('CFG_FILTER_LISTS')[0].CFG_FILTER_LISTS, 0);
  const shown = await c.open();
  assert.equal(shown.settings.CFG_FILTER_LISTS, false);
  c.page({CFG_FILTER_LISTS: true});
  assert.equal(c.sent.at(-1).CFG_FILTER_LISTS, 1);
  assert.equal(JSON.parse(c.storage['pebble-pushto-tool.settings.v1']).filterLists, 1);
  const again = companion(c.storage);
  assert.equal(again.only('CFG_FILTER_LISTS')[0].CFG_FILTER_LISTS, 1);
  // Only 0 and 1 are accepted.
  const count = again.sent.length;
  again.page({CFG_FILTER_LISTS: 7});
  assert.equal(again.sent.length, count);
}

async function run() {
  encoding();
  limits();
  changes();
  full();
  list();
  remapping();
  hookAndMute();
  pageText();
  layout();
  await wiring();
  await clayPage();
  await filterLists();
  console.log('Favorites phone tests passed');
}

module.exports = {run};

if (require.main === module) run().catch(error => { console.error(error); process.exitCode = 1; });
