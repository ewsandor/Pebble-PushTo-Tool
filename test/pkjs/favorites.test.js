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
  const mode = {value: 0};
  const storage = stored === undefined ? {} : {[KEY]: JSON.stringify(stored)};
  const sent = [];
  const logs = [];
  const favorites = createFavorites({
    storage: {getItem: key => storage[key] || null, setItem: (key, value) => { storage[key] = value; }},
    index, sortMode: () => mode.value, shortTitles: () => ({100: 'Test'}),
    send: (message, done) => { sent.push(message); done(true); }, log: text => logs.push(text)
  });
  return {favorites, storage, sent, logs, mode, saved: () => JSON.parse(storage[KEY])};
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
  assert.deepEqual(t.favorites.pageItems(),
                   ['A1 Name & <one> (Test)', 'B0 (Another)']);
  const found = JSON.stringify(buildConfig({catalogCredits: CREDITS, platform: 'emery',
    favorites: t.favorites.pageItems(), favoritesLimit: 100}));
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
  // Heading, Sort by, then the note (no add controls without catalogs to add from).
  assert.equal(emptySection.length, 3);
  assert.equal(emptySection[2].type, 'text');
  assert.match(emptySection[2].defaultValue, /Hold Up on the watch to add the selected object\./);
  assert.ok(!emptySection.some(item => item.messageKey === 'FAVORITES'));
  // Without any page data the page is the same as with an empty list.
  assert.deepEqual(sections(buildConfig({platform: 'emery'}))[1].items.length, 3);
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
function companion(storage, platform = 'emery', index = null) {
  const listeners = {};
  const sent = [];
  const fakes = {};
  class FakeClay {
    constructor(config, customFn) {
      this.config = config; this.customFn = customFn; this.meta = {userData: {}}; fakes.clay = this;
    }
    setSettings(settings) { this.settings = settings; }
    generateUrl() { return 'data:clay'; }
    getSettings(response) { return JSON.parse(response); }
  }
  const context = {
    console: {log(text) { (fakes.logs = fakes.logs || []).push(text); }},
    require(id) {
      if (id === '@rebble/clay') return FakeClay;
      if (id.startsWith('./')) return require(path.join(__dirname, '../../src/pkjs', id));
      return id.endsWith('catalog_index.json') ? (index || INDEX) : CREDITS;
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

/* An index where the three orders differ. */
const SORT_INDEX = {catalogs: [
  {id: 100, slug: 'test', title: 'Test catalog', objects: [['M1', 'Zeta'], ['M2', 'alpha'], ['M3', '']]},
  {id: 300, slug: 'another', title: 'Another', objects: [['B1', 'Beta'], ['B2', '']]},
  {id: 400, slug: 'sol_system', title: 'Solar System', objects: [['Sun', ''], ['Moon', '']]}
]};
const sortEntry = (catalogId, index) => ({catalogId, index, objectId: SORT_INDEX.catalogs
  .find(c => c.id === catalogId).objects[index][0]});
/* Order added: B2, M3, B1, M2, M1. */
const SORT_LIST = [sortEntry(300, 1), sortEntry(100, 2), sortEntry(300, 0), sortEntry(100, 1),
                   sortEntry(100, 0)];

function sorting() {
  const t = unit(SORT_LIST, SORT_INDEX);
  const order = () => t.favorites.view().map(item => item.objectId);
  assert.deepEqual(order(), ['B2', 'M3', 'B1', 'M2', 'M1']);
  // Catalog: built-in catalog order, then the object's index in it.
  t.mode.value = 1;
  assert.deepEqual(order(), ['M1', 'M2', 'M3', 'B1', 'B2']);
  // Name: case-insensitive by the label shown ("ID name (title)").
  t.mode.value = 2;
  assert.deepEqual(t.favorites.pageItems(), ['B1 Beta (Another)', 'B2 (Another)', 'M1 Zeta (Test)',
                                              'M2 alpha (Test)', 'M3 (Test)']);
  // A tie on the label keeps catalog order (the same ID and name in two catalogs).
  const tie = {catalogs: [{id: 200, slug: 'a', title: 'T', objects: [['X', 'y']]},
                          {id: 300, slug: 'b', title: 'T', objects: [['X', 'y']]}]};
  const u = unit([{catalogId: 300, index: 0, objectId: 'X'}, {catalogId: 200, index: 0, objectId: 'X'}], tie);
  u.mode.value = 2;
  assert.deepEqual(u.favorites.view().map(item => item.catalogId), [200, 300]);
  // The stored list never changes order; going back restores it.
  assert.deepEqual(t.saved(), SORT_LIST);
  t.mode.value = 0;
  assert.deepEqual(order(), ['B2', 'M3', 'B1', 'M2', 'M1']);
  // FAV_LIST follows the view, and a platform's first N is the first N of it.
  t.mode.value = 1;
  t.favorites.onRequest(3);
  assert.deepEqual(Array.from(t.sent[0].FAV_LIST),
                   [3, ...encodeRef(100, 0), ...encodeRef(100, 1), ...encodeRef(100, 2)]);
  // A new add lands in its sorted place, not at the end.
  t.favorites.onSet(setBytes([100, 0, 0]), 100);
  t.favorites.onSet(setBytes([400, 0, 1]), 100);
  assert.deepEqual(order(), ['M2', 'M3', 'B1', 'B2', 'Sun']);
}

/* The first 50 of a sorted view on a 50-limit platform, through the companion. */
async function sortedPage() {
  const list = Array.from({length: 60}, (_, i) => entry(100, 59 - i));  // added in reverse
  const c = companion({[KEY]: JSON.stringify(list)}, 'flint');
  c.ask({FAV_REQUEST: 1});
  const refs = message => Array.from({length: message.FAV_LIST[0]}, (_, i) =>
    decodeRef(message.FAV_LIST, 1 + i * 3).index);
  assert.deepEqual(refs(c.only('FAV_LIST')[0]).slice(0, 2), [59, 58]);
  c.page({FAVORITES_SORT: '1'});
  // The order changed for the watch (first 50 are now 0..49): a list is sent unasked.
  assert.equal(c.only('FAV_LIST').length, 2);
  assert.deepEqual(refs(c.only('FAV_LIST')[1]), Array.from({length: 50}, (_, i) => i));
  // Saved with the other phone settings, nothing sent as a watch setting.
  assert.equal(JSON.parse(c.storage['pebble-pushto-tool.settings.v1']).favoritesSort, 1);
  assert.equal(c.only('FAVORITES_SORT').length, 0);
  // Saving the same sort again sends nothing.
  c.page({FAVORITES_SORT: '1'});
  assert.equal(c.only('FAV_LIST').length, 2);
  // The page shows the sorted view, and unchecking removes that entry, not the one at that position.
  const shown = await c.open();
  const group = shown.config.filter(item => item.type === 'section')[1].items
    .find(item => item.messageKey === 'FAVORITES');
  assert.equal(group.options[0], 'A0 (Test)');
  assert.equal(shown.settings.FAVORITES_SORT, '1');
  assert.ok(shown.settings.FAVORITES.every(on => on === true));
  c.page({FAVORITES_SORT: '1', FAVORITES: group.options.map((_, i) => i !== 1)});
  const left = JSON.parse(c.storage[KEY]);
  assert.equal(left.length, 59);
  assert.ok(!left.some(item => item.index === 1));
  // Order added again restores the original order (the watch gets the list).
  c.page({FAVORITES_SORT: '0'});
  assert.deepEqual(refs(c.only('FAV_LIST').at(-1)).slice(0, 2), [59, 58]);
  // Changing the sort and unchecking in the same save: boxes belong to the old (opened) order.
  const d = companion({[KEY]: JSON.stringify([entry(300, 0), entry(100, 5), entry(100, 2)])});
  d.page({FAVORITES_SORT: '1'});
  assert.deepEqual(JSON.parse(d.storage[KEY]).map(item => item.objectId), ['B0', 'A5', 'A2']);
  d.page({FAVORITES_SORT: '1', FAVORITES: [true, false, true]});  // sorted: A2, A5, B0
  assert.deepEqual(JSON.parse(d.storage[KEY]).map(item => item.objectId), ['B0', 'A2']);
  // An invalid sort value is ignored.
  const before = d.sent.length;
  d.page({FAVORITES_SORT: '9'});
  assert.equal(d.sent.length, before);
}

function addChoices() {
  const t = unit([], SORT_INDEX);
  const choices = t.favorites.addChoices();
  assert.deepEqual(choices.map(c => c.title), ['Test catalog', 'Another', 'Solar System']);
  assert.deepEqual(choices[0].objects, ['M1 Zeta', 'M2 alpha', 'M3']);
  assert.deepEqual(choices[2].objects, ['Sun', 'Moon']);
  // Favorites itself is not a source: the real index lacks it.
  const real = require('../../resources/generated/catalog_index.json');
  assert.ok(!real.catalogs.some(c => c.slug === 'favorites'));
}

function addUnit() {
  const t = unit([entry(100, 2)]);
  assert.equal(t.favorites.add(300, 4, 100), 'added');
  assert.deepEqual(t.saved(), [entry(100, 2), entry(300, 4)]);
  assert.equal(t.favorites.add(300, 4, 100), 'duplicate');
  assert.equal(t.saved().length, 2);
  assert.equal(t.favorites.add(77, 0, 100), 'invalid');
  assert.equal(t.favorites.add(300, 5, 100), 'invalid');
  assert.equal(t.favorites.add(300, 3, 2), 'full');
  assert.equal(t.favorites.count(), 2);
  assert.equal(t.logs.length, 3);
}

function pageAddLayout() {
  const add = [{id: 100, title: 'Test & catalog', objects: ['A0', 'A1 Name & <one>']},
               {id: 300, title: 'Another', objects: ['B0']}];
  const items = (favorites, limit) => buildConfig({catalogCredits: CREDITS, platform: 'emery',
    favorites, favoritesLimit: limit, favoritesAdd: add}).filter(item => item.type === 'section')[1].items;
  const kinds = list => list.map(item => item.messageKey || item.id || item.type);
  // Sort by first, then the list, then the add controls.
  const open = items(['A0 (Test)'], 100);
  assert.deepEqual(kinds(open), ['heading', 'FAVORITES_SORT', 'FAVORITES', 'FAVORITES_ADD_CATALOG',
                                 'FAVORITES_ADD_100', 'FAVORITES_ADD_300']);
  assert.deepEqual(open[1].options, [{label: 'Order added', value: '0'}, {label: 'Catalog', value: '1'},
                                     {label: 'Name', value: '2'}]);
  assert.equal(open[3].label, 'Add from catalog');
  assert.deepEqual(open[3].options, [{label: 'None', value: ''}, {label: 'Test & catalog', value: '100'},
                                     {label: 'Another', value: '300'}]);
  assert.equal(open[3].defaultValue, '');
  assert.equal(open[4].id, 'favorites-add-100');
  assert.equal(open[4].label, 'Test &amp; catalog');
  assert.deepEqual(open[4].options, [{label: 'Choose an object', value: ''},
                                     {label: 'A0', value: '0'}, {label: 'A1 Name & <one>', value: '1'}]);
  // Empty: the note, then the add controls.
  assert.deepEqual(kinds(items([], 100)).slice(0, 4), ['heading', 'FAVORITES_SORT', 'favorites-empty',
                                                      'FAVORITES_ADD_CATALOG']);
  // Full: a note instead of the add controls; over the limit also says what the watch shows.
  const full = items(Array.from({length: 50}, () => 'A0 (Test)'), 50);
  assert.deepEqual(kinds(full), ['heading', 'FAVORITES_SORT', 'FAVORITES', 'favorites-full']);
  assert.match(full[3].defaultValue, /Favorites is full \(50\)\. Uncheck some to add more\./);
  const over = items(Array.from({length: 60}, () => 'A0 (Test)'), 50);
  assert.deepEqual(kinds(over).slice(-2), ['favorites-full', 'favorites-limit-note']);
  assert.ok(!JSON.stringify(open).includes('is full'));
}

/* The page script's handling of the add controls. */
function pageScript(ids, chosen = '') {
  class Item {
    constructor(value) { this.value = value; this.visible = true; this.handlers = {}; }
    get() { return this.value; }
    set(value) { this.value = value; (this.handlers.change || []).forEach(fn => fn()); }
    on(name, fn) { (this.handlers[name] = this.handlers[name] || []).push(fn); }
    show() { this.visible = true; }
    hide() { this.visible = false; }
    disable() {}
  }
  const items = {FAVORITES_ADD_CATALOG: new Item(chosen), CATALOGS: new Item([true]),
                 'catalogs-note': new Item(''), 'last-fix': new Item(null), 'last-fix-note': new Item(''),
                 USE_GPS: new Item(true)};
  ids.forEach(id => { items[id] = new Item(''); });
  let build;
  const config = {EVENTS: {AFTER_BUILD: 'AFTER_BUILD'}, meta: {userData: {favoritesAddIds: ids, lastFix: null}},
                  on(name, fn) { build = fn; },
                  getItemById: id => items[id], getItemByMessageKey: key => items[key]};
  return {items, config, build: () => build()};
}

async function addWiring() {
  const c = companion({[KEY]: JSON.stringify([entry(100, 2)])}, 'emery');
  const shown = await c.open();
  const ids = shown.meta.userData.favoritesAddIds;
  assert.deepEqual(ids, ['favorites-add-100', 'favorites-add-300']);
  // The page never starts with a remembered add choice, or with stale boxes.
  assert.equal(shown.settings.FAVORITES_ADD_CATALOG, '');
  assert.equal(shown.settings.FAVORITES_ADD_100, '');
  assert.equal(shown.settings.FAVORITES_ADD_300, '');
  // Page script: every object list is hidden until its catalog is chosen.
  const page = pageScript(ids);
  shown.customFn.call(page.config);
  page.build();
  ids.forEach(id => assert.equal(page.items[id].visible, false, id));
  page.items.FAVORITES_ADD_CATALOG.set('100');
  assert.deepEqual(ids.map(id => page.items[id].visible), [true, false]);
  page.items.FAVORITES_ADD_CATALOG.set('300');
  assert.deepEqual(ids.map(id => page.items[id].visible), [false, true]);
  page.items.FAVORITES_ADD_CATALOG.set('');
  ids.forEach(id => assert.equal(page.items[id].visible, false, id));

  // Add at the end of the list; the watch gets the new list.
  c.page({FAVORITES: [true], FAVORITES_ADD_CATALOG: '300', FAVORITES_ADD_100: '', FAVORITES_ADD_300: '4'});
  assert.deepEqual(JSON.parse(c.storage[KEY]), [entry(100, 2), entry(300, 4)]);
  assert.deepEqual(Array.from(c.only('FAV_LIST').at(-1).FAV_LIST),
                   [2, ...encodeRef(100, 2), ...encodeRef(300, 4)]);
  // Only the chosen catalog's object counts, and a duplicate or placeholder does nothing.
  const sent = c.sent.length;
  c.page({FAVORITES: [true, true], FAVORITES_ADD_CATALOG: '300', FAVORITES_ADD_100: '7', FAVORITES_ADD_300: '4'});
  c.page({FAVORITES: [true, true], FAVORITES_ADD_CATALOG: '300', FAVORITES_ADD_300: ''});
  c.page({FAVORITES: [true, true], FAVORITES_ADD_CATALOG: '', FAVORITES_ADD_300: '1'});
  c.page({FAVORITES: [true, true], FAVORITES_ADD_CATALOG: '300', FAVORITES_ADD_300: 'x'});
  assert.equal(c.sent.length, sent);
  assert.equal(JSON.parse(c.storage[KEY]).length, 2);
  // The other catalog's object is used when that catalog is chosen.
  c.page({FAVORITES: [true, true], FAVORITES_ADD_CATALOG: '100', FAVORITES_ADD_100: '7', FAVORITES_ADD_300: '1'});
  assert.deepEqual(JSON.parse(c.storage[KEY]).map(item => item.objectId), ['A2', 'B4', 'A7']);
  // Add together with a removal in one save: one list, with both applied.
  c.sent.length = 0;
  c.page({FAVORITES: [false, true, true], FAVORITES_ADD_CATALOG: '300', FAVORITES_ADD_300: '2'});
  assert.deepEqual(JSON.parse(c.storage[KEY]).map(item => item.objectId), ['B4', 'A7', 'B2']);
  assert.equal(c.only('FAV_LIST').length, 1);
  assert.equal(c.only('FAV_LIST')[0].FAV_LIST[0], 3);
  // A removal alone also sends the new list.
  c.page({FAVORITES: [true, false, true]});
  assert.equal(c.only('FAV_LIST').length, 2);
  // An unknown catalog or index is ignored.
  c.page({FAVORITES: [true, true], FAVORITES_ADD_CATALOG: '99', FAVORITES_ADD_99: '0'});
  c.page({FAVORITES: [true, true], FAVORITES_ADD_CATALOG: '100', FAVORITES_ADD_100: '999'});
  assert.equal(JSON.parse(c.storage[KEY]).length, 2);

  // At the limit: no add controls, a note, and an add that arrives anyway is ignored and logged.
  const full = companion({[KEY]: JSON.stringify(Array.from({length: 50}, (_, i) => entry(100, i)))}, 'flint');
  const fullPage = JSON.stringify((await full.open()).config);
  assert.match(fullPage, /Favorites is full \(50\)\. Uncheck some to add more\./);
  assert.doesNotMatch(fullPage, /FAVORITES_ADD_CATALOG/);
  full.page({FAVORITES: Array.from({length: 50}, () => true), FAVORITES_ADD_CATALOG: '300', FAVORITES_ADD_300: '1'});
  assert.equal(JSON.parse(full.storage[KEY]).length, 50);
  assert.ok(full.fakes.logs.some(text => /list is full/.test(text)));
  assert.equal(full.only('FAV_LIST').length, 0);
  // 100 favorites fit on a full-list platform at 99.
  const big = companion({[KEY]: JSON.stringify(Array.from({length: 99}, (_, i) => entry(100, i)))}, 'emery');
  big.page({FAVORITES: Array.from({length: 99}, () => true), FAVORITES_ADD_CATALOG: '300', FAVORITES_ADD_300: '1'});
  assert.equal(JSON.parse(big.storage[KEY]).length, 100);
  assert.match(JSON.stringify((await big.open()).config), /Favorites is full \(100\)/);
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
  sorting();
  addChoices();
  addUnit();
  pageAddLayout();
  await wiring();
  await clayPage();
  await sortedPage();
  await addWiring();
  await filterLists();
  console.log('Favorites phone tests passed');
}

module.exports = {run};

if (require.main === module) run().catch(error => { console.error(error); process.exitCode = 1; });
