'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const os = require('node:os');
const childProcess = require('node:child_process');

const TEST_CREDITS = [
  {id: 100, title: 'Test catalog', short_title: 'Test', default_shown: true,
   source: 'Test source', license: 'CC0-1.0'},
  {id: 0x1234, title: 'Hidden by default', short_title: 'Hidden', default_shown: false,
   source: 'Test source', license: 'CC0-1.0'},
  {id: 300, title: 'Another', short_title: 'Another', default_shown: true,
   source: 'Test source', license: 'CC0-1.0'}
];
const SETTINGS_KEY = 'pebble-pushto-tool.settings.v1';
/* Stands for resources/generated/catalog_index.json, which only exists after a build. */
const TEST_INDEX = {catalogs: [
  {id: 100, slug: 'test', title: 'Test catalog', objects: [['A', 'Alpha'], ['B', 'Beta']]}
]};

/* Stands for resources/generated/ngc.json (format: tools/build_ngc.py): NGC 1 and IC 1. */
const TEST_NGC = {types: ['galaxy'], names: {}, ngc: '000100010000', ic: '000200020000'};

/* preferences/weather_location instances: the current-location entry and a saved place. */
function CURRENT(id) {
  return {instanceId: id, properties: {current: {boolean: {value: true}}}};
}
function PLACE(id, latitude, longitude) {
  return {instanceId: id, properties: {
    latitude: {numericValue: {value: latitude}}, longitude: {numericValue: {value: longitude}},
    current: {boolean: {value: false}}
  }};
}
/* A weather/location update with one Celsius reading per [instanceId, temperature]. */
function READINGS(pairs) {
  return {validUntilMs: Date.now() + 3600000, instances: pairs.map(([id, celsius]) => ({
    instanceId: id, properties: {temperature: {numericValue: {value: celsius, unit: '\u00b0C'}}}
  }))};
}

/* A companion with its own storage; returns what the tests need to drive it. */
function startCompanion(storage, credits, withPlugins, platform = 'emery', extras = {}) {
  const listeners = {};
  const sent = [];
  const fakes = {subscriptions: [], gps: []};
  class FakeClay {
    constructor(config, customFn) {
      this.config = config; this.customFn = customFn; this.meta = {userData: {}}; fakes.clay = this;
    }
    setSettings(settings) { this.settings = settings; }
    generateUrl() { return 'data:clay'; }
    registerComponent(component) { (this.components = this.components || []).push(component); }
    getSettings(response) { return JSON.parse(response); }
  }
  const context = {
    console: {log(message) { (fakes.logs = fakes.logs || []).push(message); }},
    require(id) {
      if (id === '@rebble/clay') return FakeClay;
      if (id.startsWith('./')) return require(path.join(__dirname, '../../src/pkjs', id));
      if (id.endsWith('catalog_index.json')) return TEST_INDEX;
      if (id.endsWith('ngc.json')) return TEST_NGC;
      return credits;
    },
    setTimeout, clearTimeout,
    localStorage: {
      getItem(key) { return storage[key] || null; },
      setItem(key, value) { storage[key] = value; }
    },
    navigator: {},
    Pebble: {
      addEventListener(name, callback) { listeners[name] = callback; },
      openURL() {},
      getActiveWatchInfo() { return {platform}; },
      sendAppMessage(message, success) { sent.push(message); success(); }
    }
  };
  Object.assign(context, extras);
  if (withPlugins) {
    context.navigator.geolocation = {
      getCurrentPosition(success, failure, options) { fakes.gps.push({success, failure, options}); }
    };
    context.Pebble.permissions = {query() { return Promise.resolve('granted'); }};
    context.Pebble.subscribeToSource = options => {
      const sub = {options, unsubscribed: false, unsubscribe() { this.unsubscribed = true; }};
      fakes.subscriptions.push(sub);
      return sub;
    };
  }
  vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../../src/pkjs/index.js'), 'utf8'),
                     context);
  listeners.ready({});
  const page = values => {
    const response = {};
    Object.keys(values).forEach(key => { response[key] = {value: values[key]}; });
    listeners.webviewclosed({response: JSON.stringify(response)});
  };
  const open = async () => {
    listeners.showConfiguration({});
    await new Promise(resolve => setTimeout(resolve, 10));
    return fakes.clay;
  };
  const latest = (category, item) => fakes.subscriptions.filter(sub =>
    sub.options.category === category && sub.options.item === item && !sub.unsubscribed).at(-1);
  return {listeners, sent, fakes, storage, page, open, latest, pebble: context.Pebble};
}

const tick = () => new Promise(resolve => setTimeout(resolve, 0));

/* Which weather location's reading is used (#111). */
async function weatherSelectionTests() {
  const lastTemp = sent => {
    const last = sent.filter(m => 'WX_TEMP_DC' in m || 'WX_CLEAR' in m).at(-1);
    return last && 'WX_TEMP_DC' in last ? last.WX_TEMP_DC : 'clear';
  };
  // Near and far from the Greenwich default: Croydon is ~17 km away, Oxford ~80 km.
  const croydon = PLACE('croydon', 51.3762, -0.0982);
  const oxford = PLACE('oxford', 51.752, -1.2577);
  const london = PLACE('london', 51.5072, -0.1276);

  // GPS mode: the current-location entry is used even when it is not first.
  let c = startCompanion({}, TEST_CREDITS, true);
  await tick();
  c.latest('weather', 'location').options.onData(
    READINGS([['oxford', 1], ['here', 2], ['croydon', 3]]));
  c.latest('preferences', 'weather_location').options.onData(
    {instances: [oxford, CURRENT('here'), croydon]});
  assert.equal(lastTemp(c.sent), 20);
  // A reading for the chosen place that is missing clears the weather.
  c.latest('weather', 'location').options.onData(READINGS([['oxford', 1]]));
  assert.equal(lastTemp(c.sent), 'clear');

  // GPS mode without a current-location entry: the saved place nearest the last fix.
  c = startCompanion({}, TEST_CREDITS, true);
  await tick();
  c.latest('preferences', 'weather_location').options.onData({instances: [oxford, croydon]});
  c.latest('weather', 'location').options.onData(READINGS([['oxford', 1], ['croydon', 3]]));
  assert.equal(lastTemp(c.sent), 'clear');  // no fix yet
  c.listeners.appmessage({payload: {REQ_LOCATION: 1}});
  await tick();
  c.latest('preferences', 'weather_location').options.onData({instances: [oxford, croydon]});
  c.latest('weather', 'location').options.onData(READINGS([['oxford', 1], ['croydon', 3]]));
  assert.equal(lastTemp(c.sent), 'clear');
  // A fix after both updates chooses again without a new subscription.
  const subs = c.fakes.subscriptions.length;
  c.fakes.gps.at(-1).success({coords: {latitude: 51.75, longitude: -1.25, altitude: 60, accuracy: 5}});
  assert.equal(lastTemp(c.sent), 10);
  assert.equal(c.fakes.subscriptions.length, subs);

  // Manual mode: the nearest saved place within 50 km; the current entry is ignored.
  c = startCompanion({}, TEST_CREDITS, true);
  await tick();
  c.page({USE_GPS: false, LATITUDE: '51.4778', LONGITUDE: '-0.0015', ELEVATION: '46'});
  await tick();
  c.latest('weather', 'location').options.onData(
    READINGS([['here', 2], ['london', 4], ['croydon', 3], ['oxford', 1]]));
  c.latest('preferences', 'weather_location').options.onData(
    {instances: [CURRENT('here'), london, croydon, oxford]});
  assert.equal(lastTemp(c.sent), 40);  // London ~9 km, Croydon ~17 km
  // Editing the coordinates chooses again from what was received, without resubscribing.
  const manualSubs = c.fakes.subscriptions.length;
  c.page({LATITUDE: '51.38', LONGITUDE: '-0.1'});
  assert.equal(lastTemp(c.sent), 30);
  c.page({LATITUDE: '40', LONGITUDE: '-74'});
  assert.equal(lastTemp(c.sent), 'clear');
  assert.equal(c.fakes.subscriptions.length, manualSubs);
  // A saved place without usable coordinates is skipped.
  c.page({LATITUDE: '51.75', LONGITUDE: '-1.25'});
  assert.equal(lastTemp(c.sent), 10);
  c.latest('preferences', 'weather_location').options.onData({instances: [
    {instanceId: 'oxford', properties: {latitude: {numericValue: {value: 'x'}},
                                        longitude: {numericValue: {value: -1.25}}}}
  ]});
  assert.equal(lastTemp(c.sent), 'clear');

  // Switching to GPS resubscribes and then uses the current-location entry.
  c.page({USE_GPS: true});
  await tick();
  assert.equal(c.fakes.subscriptions.length, manualSubs + 2);
  c.latest('preferences', 'weather_location').options.onData(
    {instances: [oxford, CURRENT('here')]});
  c.latest('weather', 'location').options.onData(READINGS([['oxford', 1], ['here', 2]]));
  assert.equal(lastTemp(c.sent), 20);
  // An error from the locations source clears the weather, and so does the next update
  // until the locations arrive again.
  c.latest('preferences', 'weather_location').options.onError({code: 'PLUGIN_UNAVAILABLE'});
  assert.equal(lastTemp(c.sent), 'clear');
  const count = c.sent.length;
  c.latest('weather', 'location').options.onData(READINGS([['here', 2]]));
  assert.equal(c.sent.length, count);
  c.latest('preferences', 'weather_location').options.onData({instances: [CURRENT('here')]});
  assert.equal(lastTemp(c.sent), 20);
}

/* Stand-in for the Clay page's config object and items. */
function fakePage(shownCatalogs, advanced) {
  class Item {
    constructor(value) { this.value = value; this.visible = true; this.handlers = {}; }
    get() { return this.value; }
    set(value) { this.value = value; (this.handlers.change || []).forEach(fn => fn()); }
    on(name, fn) { (this.handlers[name] = this.handlers[name] || []).push(fn); }
    show() { this.visible = true; }
    hide() { this.visible = false; }
    disable() { this.disabled = true; }
    // The user ticks a box: change the value and notify, as the real component does.
    toggleBox(index) {
      const next = this.value.slice();
      next[index] = !next[index];
      this.set(next);
    }
  }
  const items = {
    ADVANCED: new Item(advanced), CATALOGS: new Item(shownCatalogs),
    'advanced-precision': new Item('0'), 'advanced-refraction': new Item(true),
    'advanced-filter-lists': new Item(false),
    'catalogs-note': new Item(''), 'last-fix': new Item(null),
    CFG_MIN_ELEV_ENABLED: new Item(true), 'min-elevation': new Item(0),
    CFG_MAX_MAG_ENABLED: new Item(false), 'max-magnitude': new Item(8),
    CFG_FLASHLIGHT_ENABLED: new Item(false), 'flashlight-duration': new Item('5'),
    USE_GPS: new Item(true), 'gps-note': new Item(''),
    'manual-latitude': new Item('0'), 'manual-longitude': new Item('0'),
    'manual-elevation': new Item('0'), 'last-fix-note': new Item('')
  };
  const afterBuild = [];
  const config = {
    EVENTS: {AFTER_BUILD: 'AFTER_BUILD'},
    meta: {userData: {lastFix: null}},
    on(name, fn) { if (name === 'AFTER_BUILD') afterBuild.push(fn); },
    getItemById(id) { return items[id]; },
    getItemByMessageKey(key) { return items[key]; }
  };
  return {items, config, Item, build() { afterBuild.forEach(fn => fn()); }};
}

/* Satellites (#106): settings, page, triggers, platforms. */
async function satelliteTests() {
  const ISS = fs.readFileSync(path.join(__dirname, 'fixtures', 'celestrak_iss_2026-12-12.json'), 'utf8');
  const requests = [];
  class FakeXhr {
    open(method, url) { this.url = url; this.method = method; }
    send() { requests.push(this); setTimeout(() => { this.status = 200; this.responseText = ISS; this.onload(); }, 0); }
  }
  const start = (storage, platform = 'emery') =>
    startCompanion(storage, TEST_CREDITS, false, platform, {XMLHttpRequest: FakeXhr});
  const wait = (ms = 60) => new Promise(r => setTimeout(r, ms));
  const directories = c => c.sent.filter(m => m.CAT_DIRECTORY);

  // Off by default: no request and no catalog in the directory.
  let c = start({});
  await wait();
  assert.equal(requests.length, 0);
  assert.equal(directories(c).length, 0);
  // The page: toggle and IDs on emery and gabbro only.
  const page = await c.open();
  const keys = JSON.stringify(page.config);
  assert.match(keys, /"messageKey":"SATELLITES"/);
  assert.match(keys, /SATELLITE_IDS/);
  assert.match(keys, /Orbital elements are downloaded from CelesTrak/);
  assert.match(keys, /celestrak\.org\), GP data from the US Space Force 18th Space Defense Squadron/);
  assert.equal(page.settings.SATELLITES, false);
  assert.equal(page.settings.SATELLITE_IDS, '25544, 48274, 20580, 7530, 24278, 27607, 39444, 44909, 43017, 43013, 54234, 57166, 51850, 60133');
  // Enabling and saving: the first fetch starts at once, the directory follows.
  c.page({SATELLITES: true, SATELLITE_IDS: '25544, 25544, abc, 20580'});
  assert.equal(directories(c).length, 1);
  await wait(1400);  // the real 1 s spacing between requests
  assert.deepEqual(requests.map(r => r.url), [
    'https://celestrak.org/NORAD/elements/gp.php?CATNR=25544&FORMAT=JSON',
    'https://celestrak.org/NORAD/elements/gp.php?CATNR=20580&FORMAT=JSON']);
  assert.deepEqual(JSON.parse(c.storage[SETTINGS_KEY]).satelliteIds, [25544, 20580]);
  assert.equal(JSON.parse(c.storage[SETTINGS_KEY]).satellites, 1);
  const entry = c.sent.filter(m => m.CAT_DIRECTORY).at(-1).CAT_DIRECTORY;
  assert.equal(entry[0], 1);
  assert.equal(entry[1] | (entry[2] << 8), 0xFFF0);
  assert.equal(entry[3], 2);
  assert.equal(entry[4], 7);
  // Same settings again: no change, no new request, no directory.
  const dirs = directories(c).length;
  c.page({SATELLITES: true, SATELLITE_IDS: '25544,20580'});
  await wait();
  assert.equal(directories(c).length, dirs);
  // Opening the settings page and restarting do not fetch fresh elements; the page lists them.
  const opened = await c.open();
  assert.match(JSON.stringify(opened.config), /ISS \(25544\): (\d+h|\d+(\.\d)?d) old/);
  assert.equal(opened.settings.SATELLITE_IDS, '25544, 20580');
  // The page script reveals the IDs and the status only while the toggle is on.
  const scriptPage = fakePage([true, true, true], false);
  scriptPage.items.SATELLITES = new scriptPage.Item(false);
  scriptPage.items['satellite-ids'] = new scriptPage.Item('');
  scriptPage.items['satellite-status'] = new scriptPage.Item('');
  opened.customFn.call(scriptPage.config);
  scriptPage.build();
  assert.equal(scriptPage.items['satellite-ids'].visible, false);
  scriptPage.items.SATELLITES.set(true);
  assert.equal(scriptPage.items['satellite-ids'].visible, true);
  assert.equal(scriptPage.items['satellite-status'].visible, true);
  // Pass alerts: on by default, offered with the satellite settings, hidden with them, and sent to the watch.
  assert.equal(c.sent.find(m => 'CFG_PASS_ALERTS' in m).CFG_PASS_ALERTS, 1);
  assert.match(JSON.stringify(opened.config), /"messageKey":"CFG_PASS_ALERTS"[^}]*Vibrate for passes/);
  scriptPage.items['satellite-pass-alerts'] = new scriptPage.Item(true);
  scriptPage.items.SATELLITES.set(false);
  assert.equal(scriptPage.items['satellite-pass-alerts'].visible, false);
  scriptPage.items.SATELLITES.set(true);
  assert.equal(scriptPage.items['satellite-pass-alerts'].visible, true);
  const sentBefore = c.sent.length;
  c.page({SATELLITES: true, SATELLITE_IDS: '25544,20580', CFG_PASS_ALERTS: false});
  assert.ok(c.sent.length > sentBefore);
  assert.equal(c.sent.at(-1).CFG_PASS_ALERTS, 0);
  c.page({SATELLITES: true, SATELLITE_IDS: '25544,20580', CFG_PASS_ALERTS: true});
  assert.equal(c.sent.at(-1).CFG_PASS_ALERTS, 1);
  const count = requests.length;
  const again = start(c.storage);
  await wait();
  assert.equal(requests.length, count);
  assert.equal(directories(again).length, 1, 'one directory at start, with the satellite catalog');
  assert.equal(directories(again)[0].CAT_DIRECTORY[0], 1);
  // A blob-1 request is answered from the cache.
  again.listeners.appmessage({payload: {CAT_REQUEST: [0xF0, 0xFF, 2]}});
  assert.deepEqual(again.sent.at(-1).CAT_BEGIN.slice(0, 3), [0xF0, 0xFF, 1]);
  // Turning it off removes the catalog and stops fetching.
  again.page({SATELLITES: false});
  assert.equal(directories(again).at(-1).CAT_DIRECTORY[0], 0);

  // The platform list matches wscript's SATELLITE_PLATFORMS: only those use the network, show the
  // settings or offer the catalog.
  const wscript = fs.readFileSync(path.join(__dirname, '../../wscript'), 'utf8');
  const listed = wscript.match(/SATELLITE_PLATFORMS = \(([^)]*)\)/)[1].match(/\w+/g);
  for (const platform of ['flint', 'basalt', 'chalk', 'diorite', 'emery', 'gabbro']) {
    requests.length = 0;
    const storage = {[SETTINGS_KEY]: JSON.stringify({satellites: 1, catalogs: {}})};
    const other = start(storage, platform);
    await wait();
    other.listeners.appmessage({payload: {CAT_REQUEST: [0xF0, 0xFF, 2]}});
    other.listeners.showConfiguration({});
    await wait();
    const supported = listed.includes(platform);
    assert.equal(requests.length > 0, supported, platform);
    assert.equal(other.sent.some(m => m.CAT_DIRECTORY), supported, platform);
    assert.equal(JSON.stringify(other.fakes.clay.config).includes('SATELLITES'), supported, platform);
    assert.equal(storage['pebble-pushto-tool.satellites.v1'] !== undefined, supported, platform);
  }

  // Test hook: a "satellitesTest" page response seeds the cache from OMM objects with no request,
  // sends the directory with the catalog and its elements blob, and "mute" silences requests.
  const hst = JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', 'celestrak_hst_2026-12-12.json'), 'utf8'));
  const hook = (omm, mute) => encodeURIComponent(JSON.stringify({satellitesTest: {omm, mute}}));
  const seededRequests = [];
  class CountingXhr extends FakeXhr {
    send() { seededRequests.push(this); super.send(); }
  }
  c = startCompanion({}, TEST_CREDITS, false, 'emery', {XMLHttpRequest: CountingXhr});
  await wait();
  c.listeners.webviewclosed({response: hook([JSON.parse(ISS)[0], hst[0]], false)});
  await wait(1400);
  assert.equal(seededRequests.length, 0, 'the test hook makes no network request');
  assert.equal(directories(c).length, 1);
  const seeded = directories(c).at(-1).CAT_DIRECTORY;
  assert.equal(seeded[0], 1);
  assert.equal(seeded[1] | (seeded[2] << 8), 0xFFF0);
  c.listeners.appmessage({payload: {CAT_REQUEST: [0xF0, 0xFF, 2]}});
  assert.deepEqual(c.sent.at(-1).CAT_BEGIN.slice(0, 3), [0xF0, 0xFF, 1], 'blob 1 is answered from the seed');
  const before = c.sent.length;
  c.listeners.webviewclosed({response: hook([JSON.parse(ISS)[0]], true)});
  c.listeners.appmessage({payload: {CAT_REQUEST: [0xF0, 0xFF, 2]}});
  assert.equal(c.sent.slice(before).filter(m => m.CAT_BEGIN).length, 0, 'a muted phone ignores requests');
  c.listeners.webviewclosed({response: hook([], false)});
  assert.equal(directories(c).at(-1).CAT_DIRECTORY[0], 0, 'an empty list turns satellites off');
  const other = start({}, 'flint');
  other.listeners.webviewclosed({response: hook([JSON.parse(ISS)[0]], false)});
  assert.equal(other.sent.some(m => m.CAT_DIRECTORY), false, 'flint holds no satellites');
}

/* Complete NGC/IC catalog (#6): settings, page and platforms. */
async function ngcTests() {
  const start = (storage, platform = 'emery') =>
    startCompanion(storage, TEST_CREDITS, false, platform);
  const directories = c => c.sent.filter(m => m.CAT_DIRECTORY);
  const ids = message => Array.from({length: message.CAT_DIRECTORY[0]}, (unused, i) =>
    message.CAT_DIRECTORY[1 + 44 * i] | (message.CAT_DIRECTORY[2 + 44 * i] << 8));
  const saved = c => JSON.parse(c.storage[SETTINGS_KEY]);

  // Off by default, with no directory; the toggle and input sit directly above Satellites.
  let c = start({});
  assert.equal(directories(c).length, 0);
  let page = await c.open();
  const items = page.config.find(item => item.type === 'section').items;
  const at = items.findIndex(item => item.messageKey === 'NGC');
  assert.equal(items[at].label, 'Complete NGC/IC Catalog');
  assert.equal(items[at].description, undefined);
  assert.deepEqual(items[at + 1], {type: 'input', id: 'ngc-ids', messageKey: 'NGC_IDS',
    label: 'NGC/IC numbers', description: 'Comma separated (up to 100)',
    attributes: {placeholder: 'NGC 7331, IC 434'}});
  assert.equal(items[at + 2].messageKey, 'SATELLITES');
  assert.equal(page.settings.NGC, false);
  assert.equal(page.settings.NGC_IDS, '');
  assert.match(JSON.stringify(page.config), /OpenNGC[^"]*CC-BY-SA-4\.0/);

  // Saving: the list is normalized and kept, and the catalog is listed. On with an empty list,
  // nothing is.
  c.page({NGC: true, NGC_IDS: ''});
  assert.equal(directories(c).length, 0);
  c.page({NGC: true, NGC_IDS: 'ngc1, IC1, 9999, ngc 1, x'});
  assert.deepEqual(saved(c).ngcIds, ['NGC 1', 'IC 1']);
  assert.equal(saved(c).ngc, 1);
  assert.equal(directories(c).length, 1);
  assert.deepEqual(ids(directories(c)[0]), [0xFFF1]);
  c.page({NGC: true, NGC_IDS: 'NGC 1, IC 1'});
  assert.equal(directories(c).length, 1, 'an unchanged list sends nothing');
  page = await c.open();
  assert.equal(page.settings.NGC, true);
  assert.equal(page.settings.NGC_IDS, 'NGC 1, IC 1');

  // One directory at start, also with satellites on, which holds both.
  let again = start(c.storage);
  assert.equal(directories(again).length, 1);
  assert.deepEqual(ids(directories(again)[0]), [0xFFF1]);
  again = start({[SETTINGS_KEY]: JSON.stringify({catalogs: {}, ngc: 1, ngcIds: ['NGC 1'],
                                                 satellites: 1})});
  assert.equal(directories(again).length, 1);
  assert.deepEqual(ids(directories(again)[0]), [0xFFF1, 0xFFF0]);

  // The test hook may not use the reserved ID.
  const csv = fs.readFileSync(path.join(__dirname, 'fixtures', 'phone_catalog.csv'), 'utf8');
  again.listeners.webviewclosed({response: encodeURIComponent(
    JSON.stringify({phoneCatalogs: [{id: 0xFFF1, csv}]}))});
  assert.deepEqual(ids(directories(again).at(-1)), [0xFFF0]);

  // Off removes the catalog and keeps the list; an empty list stays empty.
  c.page({NGC: false, NGC_IDS: 'NGC 1, IC 1'});
  assert.deepEqual(ids(directories(c).at(-1)), []);
  assert.deepEqual(saved(c).ngcIds, ['NGC 1', 'IC 1']);
  assert.equal(directories(start(c.storage)).length, 0);
  c.page({NGC: true, NGC_IDS: 'NGC 1, IC 1'});
  assert.deepEqual(ids(directories(c).at(-1)), [0xFFF1]);
  c.page({NGC: true, NGC_IDS: ' '});
  assert.deepEqual(saved(c).ngcIds, []);
  assert.deepEqual(ids(directories(c).at(-1)), []);
  assert.equal((await start(c.storage).open()).settings.NGC_IDS, '');

  // The page script: dependent items follow their toggle with no separators of their own, and the
  // Satellites help text shows only while that toggle is on. Advanced items keep separators.
  const scriptPage = fakePage([true, true, true], false);
  const styles = [];
  const classes = [];
  const help = {style: {}};
  scriptPage.items.NGC = new scriptPage.Item(false);
  const grouped = ['ngc-ids', 'satellite-ids', 'satellite-pass-alerts', 'satellite-status',
                   'min-elevation', 'flashlight-duration', 'gps-note', 'manual-latitude'];
  grouped.concat('advanced-refraction').forEach(id => {
    scriptPage.items[id] = new scriptPage.Item('');
    scriptPage.items[id].$element = [{
      classList: {add: name => classes.push(id + ' ' + name)},
      ownerDocument: {createElement: () => ({}), head: {appendChild: node => styles.push(node)}}
    }];
  });
  scriptPage.items.SATELLITES = new scriptPage.Item(false);
  scriptPage.items.SATELLITES.$element = [{querySelector: selector =>
    selector === '.description' ? help : null}];
  page.customFn.call(scriptPage.config);
  scriptPage.build();
  assert.equal(scriptPage.items['ngc-ids'].visible, false);
  assert.equal(help.style.display, 'none');
  scriptPage.items.NGC.set(true);
  scriptPage.items.SATELLITES.set(true);
  assert.equal(scriptPage.items['ngc-ids'].visible, true);
  assert.equal(help.style.display, '');
  scriptPage.items.SATELLITES.set(false);
  assert.equal(help.style.display, 'none');
  assert.deepEqual(classes.sort(), grouped.map(id => id + ' joined').sort());
  assert.equal(styles.length, 1);
  assert.match(styles[0].textContent, /\.joined:after\{display:none !important\}/);

  // Only the watches that hold phone catalogs (wscript's PHONE_CATALOG_PLATFORMS).
  const wscript = fs.readFileSync(path.join(__dirname, '../../wscript'), 'utf8');
  const listed = wscript.match(/PHONE_CATALOG_PLATFORMS = \(([^)]*)\)/)[1].match(/\w+/g);
  for (const platform of ['flint', 'basalt', 'chalk', 'diorite', 'emery', 'gabbro']) {
    const other = start({[SETTINGS_KEY]: JSON.stringify({catalogs: {}, ngc: 1, ngcIds: ['NGC 1']})},
                        platform);
    const supported = listed.includes(platform);
    assert.equal(directories(other).length > 0, supported, platform);
    assert.equal(JSON.stringify((await other.open()).config).includes('Complete NGC/IC Catalog'),
                 supported, platform);
    other.page({NGC: true, NGC_IDS: 'IC 1'});
    assert.equal(directories(other).length, supported ? 2 : 0, platform);
  }
}

/* Custom lists (#8): the settings page, the save flow and hostile text. */
async function listTests() {
  const {encodeText, decodeText, components} = require('../../src/pkjs/list_fields.js');
  const parseList = require('../../src/pkjs/list_parser.js');
  const KEY = 'pebble-pushto-tool.lists.v1';
  const start = (storage, platform = 'emery') =>
    startCompanion(storage, TEST_CREDITS, false, platform);
  const saved = c => JSON.parse(c.storage[KEY]);
  const directories = c => c.sent.filter(m => m.CAT_DIRECTORY);
  const listIds = c => {
    const bytes = directories(c).at(-1).CAT_DIRECTORY;
    return Array.from({length: bytes[0]}, (unused, i) => bytes[1 + 44 * i] + 256 * bytes[2 + 44 * i]);
  };
  const hostile = 'x</script><script>alert(1)</script>,$& $\' $` $$ %41 \\ "q",1,2\n' +
    'a\u2028b\u2029c \'d\' <b>bold</b> \ud800\nA';
  const save = (c, text, more = {}) => c.page(Object.assign(
    {LIST_NAME_1: encodeText('$& </script>'), LIST_SHOWN_1: true,
     LIST_TEXT_1: encodeText(text)}, more));

  // Encoding leaves nothing that could end the script or act in Clay's String.replace.
  assert.match(encodeText(hostile), /^[A-Za-z0-9%!()*._~-]*$/);
  assert.equal(decodeText(encodeText(hostile)), hostile.replace('\ud800', '\ufffd'));
  assert.equal(decodeText('%E0%A4%A'), null);
  assert.equal(decodeText(3), null);
  // The components and functions Clay copies into the page hold nothing String.replace acts on.
  const functions = [parseList];
  components.forEach(component => {
    functions.push(component.manipulator.get, component.manipulator.set, component.initialize || '');
    assert.doesNotMatch(component.template + (component.style || ''), /\$[$&'`]|<\/script/);
  });
  functions.forEach(fn => assert.doesNotMatch(String(fn), /\$[$&'`]|<\/script/));
  // The page's manipulators encode as the phone does.
  const item = {$manipulatorTarget: [{value: hostile}], triggered: 0,
                trigger() { this.triggered += 1; return this; }};
  assert.equal(components[1].manipulator.get.call(item), encodeText(hostile));
  components[1].manipulator.set.call(item, encodeText('new $& text'));
  assert.equal(item.$manipulatorTarget[0].value, 'new $& text');
  assert.equal(item.triggered, 1);

  // The page: the section after Favorites with four lists, on emery and gabbro only.
  const buildConfig = require('../../src/pkjs/config.js');
  const headings = buildConfig({platform: 'emery', catalogCredits: [], lists: 4})
    .filter(entry => entry.type === 'section').map(section => section.items[0].defaultValue);
  assert.deepEqual(headings.slice(0, 4), ['Catalogs', 'Favorites', 'Custom lists', 'Filters']);
  let c = start({});
  let page = await c.open();
  assert.deepEqual(page.components.map(component => component.name), ['listname', 'listbox']);
  assert.equal(JSON.stringify(page.config).match(/"type":"listbox"/g).length, 4);
  assert.equal(decodeText(page.settings.LIST_NAME_4), 'Example: Fall');
  assert.match(decodeText(page.settings.LIST_TEXT_4), /M31/);
  assert.equal(page.settings.LIST_SHOWN_1, false);
  assert.equal(directories(c).length, 0);

  // Save: stored, sent, and returned to the reopened page with the phone's report, all encoded.
  save(c, hostile);
  assert.equal(saved(c)[0].text, hostile.replace('\ud800', '\ufffd'));
  assert.equal(saved(c)[0].name, '$& </script>');
  assert.deepEqual(listIds(c), [0x8001]);
  page = await start(c.storage).open();
  assert.equal(decodeText(page.settings.LIST_TEXT_1), saved(c)[0].text);
  assert.equal(decodeText(page.settings.LIST_NAME_1), '$& </script>');
  const reports = page.meta.userData.lists.reports;
  assert.match(decodeText(reports[0][0]), /object/);
  assert.doesNotMatch(JSON.stringify([page.settings.LIST_TEXT_1, page.settings.LIST_NAME_1, reports]),
                      /[<$']/);
  assert.equal(page.meta.userData.lists.parse, parseList);
  // A response that cannot be read, a bad value or a missing field keeps what is stored.
  const before = c.storage[KEY];
  c.listeners.webviewclosed({response: '{nonsense'});
  c.page({LIST_TEXT_1: '%E0%A4%A', LIST_NAME_1: 7, LIST_SHOWN_1: 'no'});
  c.page({CFG_SHOW_TIME: false});
  assert.equal(c.storage[KEY], before);

  // Ambiguous names are reported; the other rows are used.
  save(c, 'B\nAlpha\nBeta', {LIST_NAME_1: encodeText('')});
  assert.deepEqual(saved(c)[0].status, ['2 objects, 1 line skipped', 'line 3: duplicate of line 1']);
  // Turning the list off removes it and keeps the text; clearing the text deletes it.
  c.page({LIST_SHOWN_1: false});
  assert.deepEqual(listIds(c), []);
  assert.equal((await c.open()).settings.LIST_SHOWN_1, false);
  c.page({LIST_SHOWN_1: true});
  assert.deepEqual(listIds(c), [0x8001]);
  c.page({LIST_TEXT_1: ''});
  assert.deepEqual(listIds(c), []);
  assert.equal(saved(c)[0].text, '');

  // At ready the list is encoded from its text again, with one directory send.
  save(c, 'Alpha\nNGC 1');
  const again = start(c.storage);
  assert.equal(directories(again).length, 1);
  assert.deepEqual(listIds(again), [0x8001]);

  // The other platforms get no section, no components' data and no catalog.
  for (const platform of ['flint', 'basalt', 'chalk', 'diorite', 'gabbro']) {
    const other = start({...c.storage}, platform);
    const supported = platform === 'gabbro';
    assert.equal(directories(other).length, supported ? 1 : 0, platform);
    const shown = await other.open();
    assert.equal(JSON.stringify(shown.config).includes('Custom lists'), supported, platform);
    assert.equal(shown.meta.userData.lists === null, !supported, platform);
    const stored = other.storage[KEY];
    other.page({LIST_TEXT_1: encodeText('Beta'), LIST_SHOWN_1: true});
    assert.equal(other.storage[KEY] !== stored, supported, platform);
  }

  // The page script: a toggle labelled with the list's name shows its fields; the live status.
  c = start({});
  page = await c.open();
  const scriptPage = fakePage([true, true, true], false);
  const element = child => [{querySelector: () => child, classList: {add() {}}, ownerDocument: {
    createElement: () => ({}), head: {appendChild() {}}}}];
  [['Winter', '', false], ['', '', false], ['Mine', 'M31', true], ['', '', false]]
    .forEach(([name, text, on], i) => {
      const line = {textContent: ''}, label = {textContent: ''};
      const box = new scriptPage.Item(encodeText(text)), toggle = new scriptPage.Item(on);
      box.$element = element(line);
      box.line = line;
      toggle.$element = element(label);
      toggle.label = label;
      scriptPage.items['list-name-' + (i + 1)] = new scriptPage.Item(encodeText(name));
      scriptPage.items['list-shown-' + (i + 1)] = toggle;
      scriptPage.items['list-text-' + (i + 1)] = box;
    });
  // The guide link leaves the page through Pebble.openUrl; a failure shows the address.
  const guide = {href: 'https://example.com/guide', textContent: 'Guide',
                 addEventListener(name, handler) { this[name] = handler; }};
  scriptPage.items['lists-note'] = {$element: element(guide)};
  scriptPage.config.meta.userData = {lastFix: null, lists: {
    count: 4, parse: parseList, context: page.meta.userData.lists.context,
    reports: [[], [], [encodeText('1 object')], []]}};
  page.customFn.call(scriptPage.config);
  scriptPage.build();
  const part = (name, n) => scriptPage.items[`list-${name}-${n}`];
  const shown = name => [1, 2, 3, 4].map(n => part(name, n).visible);
  let prevented = 0;
  const click = () => guide.click({preventDefault() { ++prevented; }});
  click();
  assert.equal(prevented, 0, 'an older Pebble app follows the link');
  const opened = [];
  c.pebble.openUrl = url => { opened.push(url); return Promise.resolve(true); };
  click();
  await new Promise(resolve => setImmediate(resolve));
  assert.deepEqual([opened, prevented, guide.textContent], [[guide.href], 1, 'Guide']);
  c.pebble.openUrl = () => Promise.reject(new Error('no'));
  click();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(guide.textContent, guide.href);
  assert.deepEqual([1, 2, 3, 4].map(n => part('shown', n).label.textContent),
                   ['Winter', 'List 2', 'Mine', 'List 4']);
  assert.deepEqual(shown('shown'), [true, true, true, true]);
  assert.deepEqual(shown('name'), [false, false, true, false]);
  assert.deepEqual(shown('text'), [false, false, true, false]);
  part('shown', 1).set(true);
  part('shown', 3).set(false);
  assert.deepEqual(shown('text'), [true, false, false, false]);
  part('name', 1).set(encodeText('<b>A</b>'));
  assert.equal(part('shown', 1).label.textContent, '<b>A</b>');
  assert.equal(part('text', 3).line.textContent, '1 object', 'the stored report');
  part('text', 1).set(encodeText('A\n<b>nope</b>'));
  assert.equal(part('text', 1).line.textContent,
               '1 object, 1 line skipped\nline 2: unknown object "<b>nope</b>"');
  part('text', 1).set('');
  assert.equal(part('text', 1).line.textContent, '');
}

async function main() {
  const listeners = {};
  const sent = [];
  const gps = [];
  const subscriptions = [];
  const storage = {
    'astroslop.settings.v1': JSON.stringify({useWeather: 1}),
    'astroslop.lastGpsFix.v1': JSON.stringify({latitude: 51.5, longitude: -0.1, elevation: 0})
  };
  let permission = 'granted';
  const opened = [];
  let clay;
  class FakeClay {
    constructor(config, customFn, options) {
      assert.equal(options.autoHandleEvents, false);
      this.config = config;
      this.customFn = customFn;
      this.meta = {userData: {}};
      clay = this;
    }
    setSettings(settings) { this.settings = settings; }
    generateUrl() { return 'data:clay'; }
    registerComponent() {}
    getSettings(response, convert) {
      assert.equal(convert, false);
      return JSON.parse(response);
    }
  }
  const context = {
    console: {log() {}},
    require(id) {
      if (id === '@rebble/clay') return FakeClay;
      if (id.startsWith('./')) return require(path.join(__dirname, '../../src/pkjs', id));
      if (id.endsWith('catalog_index.json')) return TEST_INDEX;
      if (id.endsWith('ngc.json')) return TEST_NGC;
      assert.equal(id, '../../resources/generated/catalog_credits.json');
      return TEST_CREDITS;
    },
    setTimeout,
    localStorage: {
      getItem(key) { return storage[key] || null; },
      setItem(key, value) { storage[key] = value; }
    },
    navigator: {geolocation: {
      getCurrentPosition(success, failure, options) { gps.push({success, failure, options}); }
    }},
    Pebble: {
      addEventListener(name, callback) { listeners[name] = callback; },
      openURL(url) { opened.push(url); },
      getActiveWatchInfo() { return {platform: 'emery'}; },
      sendAppMessage(message, success) { sent.push(message); success(); },
      permissions: {query() { return Promise.resolve(permission); }},
      subscribeToSource(options) {
        const sub = {options, unsubscribed: false, unsubscribe() { this.unsubscribed = true; }};
        subscriptions.push(sub);
        return sub;
      }
    }
  };
  vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../../src/pkjs/index.js'), 'utf8'),
                     context);
  listeners.ready({});
  assert.equal(JSON.parse(storage['pebble-pushto-tool.settings.v1']).useWeather, 1);
  assert.deepEqual(JSON.parse(storage['pebble-pushto-tool.lastGpsFix.v1']),
                   {latitude: 51.5, longitude: -0.1, elevation: 0});
  assert.equal(sent[0].JS_READY, 1);
  assert.equal(sent[1].CFG_USE_WEATHER, 1);
  assert.equal(sent[1].CFG_REFRACTION, 1);
  assert.equal(sent[1].CFG_FLASHLIGHT_ENABLED, 1);
  assert.equal(sent[1].CFG_ANIMATIONS, 1);
  // Legacy settings from before catalogs could be hidden: only the v0.6.1 catalogs are kept
  // shown, so the test pack's other catalogs follow their defaults.
  assert.deepEqual(Array.from(sent[1].CFG_HIDDEN_CATALOGS), [0x34, 0x12]);
  assert.deepEqual(JSON.parse(storage[SETTINGS_KEY]).catalogs,
                   {0x7db1: 1, 0x6431: 1, 0x26c5: 1, 0x2a1b: 1, 0x3391: 1});
  listeners.appmessage({payload: {REQ_LOCATION: 2}});
  assert.equal(gps[0].options.maximumAge, 0);
  gps[0].success({coords: {latitude: 51.5, longitude: -0.1, altitude: null, accuracy: 5}});
  let fix = sent.at(-1);
  assert.equal(fix.LOC_LAT_E6, 51500000);
  assert.equal(fix.LOC_LON_E6, -100000);
  assert.equal(fix.LOC_ALT_VALID, 0);
  assert.equal(fix.LOC_ALT_M, 0);
  listeners.appmessage({payload: {REQ_LOCATION: 1}});
  gps.at(-1).failure(undefined);
  await new Promise(resolve => setTimeout(resolve, 0));
  assert.equal(sent.at(-1).LOC_ERROR, 3);

  function latest(category, item) {
    return subscriptions.filter(sub => sub.options.category === category &&
                                       sub.options.item === item).at(-1);
  }
  function page(values) {
    const response = {};
    Object.keys(values).forEach(key => { response[key] = {value: values[key]}; });
    listeners.webviewclosed({response: JSON.stringify(response)});
    return new Promise(resolve => setTimeout(resolve, 0));
  }
  async function open() {
    listeners.showConfiguration({});
    await new Promise(resolve => setTimeout(resolve, 0));
    return clay;
  }
  let shown = await open();
  assert.equal(opened.length, 1);
  assert.equal(shown.settings.CFG_MIN_ELEV, 0);
  assert.equal(shown.settings.CFG_SHOW_TIME, true);
  assert.equal(shown.settings.CFG_USE_WEATHER, true);
  assert.equal(shown.settings.CFG_REFRACTION, true);
  assert.equal(shown.settings.CFG_LABEL_MODE, '2');
  assert.equal(shown.settings.LATITUDE, '51.4778');
  assert.deepEqual(Array.from(shown.settings.CATALOGS), [true, false, true]);
  assert.equal(shown.settings.ADVANCED, false);
  assert.equal(shown.settings.USE_GPS, true);
  assert.equal('MANUAL' in shown.settings, false);
  assert.equal(shown.meta.userData.lastFix.latitude, 51.5);
  const configText = JSON.stringify(shown.config);
  const { pebble, version } = require('../../package.json');
  assert.ok(configText.includes(`<strong>${pebble.displayName} ${version}</strong>`));
  assert.match(configText, /Minor-planet elements are valid from 2026 through 2036/);
  assert.match(configText, /Sonia Keys \(MIT\)/);
  assert.match(configText, /Pebble iconography, Apache-2\.0/);
  assert.match(configText, /<strong>Test catalog<\/strong><br>Source: Test source<br>Terms: CC0-1\.0/);
  assert.match(configText, /<strong>Algorithms and data<\/strong>/);
  assert.match(configText, /<strong>Catalog sources and terms<\/strong>/);
  assert.match(configText, /personal and scientific use only/);
  assert.match(configText, /assumes 10°C when weather is unavailable/);
  assert.match(configText, /Larger magnitudes are fainter/);
  assert.match(configText, /Coordinate precision/);
  assert.match(configText, /larger than the last digit, e\.g\. AZ \(±0\.025\)/);

  const buildConfig = require('../../src/pkjs/config.js');
  for (const platform of ['basalt', 'chalk', 'diorite', 'flint']) {
    const lowMemoryConfig = JSON.stringify(buildConfig({platform, catalogCredits: []}));
    assert.doesNotMatch(lowMemoryConfig, /CFG_PRECISION/);
  }
  for (const platform of ['emery', 'gabbro']) {
    assert.match(JSON.stringify(buildConfig({platform, catalogCredits: []})),
                 /CFG_PRECISION/);
  }
  for (const platform of ['basalt', 'chalk', 'diorite', 'emery', 'flint', 'gabbro']) {
    assert.match(JSON.stringify(buildConfig({platform, catalogCredits: []})),
                 /CFG_ANIMATIONS/);
  }

  // Chalk's main screen has no footer and no temperature, so their settings are left out.
  for (const platform of ['basalt', 'chalk', 'diorite', 'emery', 'flint', 'gabbro']) {
    const layout = JSON.stringify(buildConfig({platform, catalogCredits: []}));
    const full = platform !== 'chalk';
    assert.equal(/CFG_SHOW_EVENT/.test(layout), full, platform);
    assert.equal(/CFG_SHOW_MAG/.test(layout), full, platform);
    assert.equal(/Temperature in the status bar/.test(layout), full, platform);
    assert.match(layout, /CFG_USE_WEATHER/);
    assert.match(layout, /CFG_MAX_MAG_ENABLED/);
  }

  let count = sent.length;
  await page({CFG_MIN_ELEV: 61, CFG_LABEL_MODE: '1', CFG_SHOW_TIME: true, LATITUDE: ''});
  assert.equal(sent.length, count + 1);
  assert.deepEqual({...sent.at(-1)}, {CFG_LABEL_MODE: 1});
  count = sent.length;
  await page({CFG_LABEL_MODE: '1'});
  assert.equal(sent.length, count);

  await page({CFG_USE_WEATHER: true});
  let weatherSubs = subscriptions.length;
  assert.ok(weatherSubs >= 2);
  const expiry = Date.now() + 1800000;
  // Nothing is sent until both the readings and the locations have arrived.
  count = sent.length;
  latest('weather', 'location').options.onData({
    validUntilMs: expiry,
    instances: [{instanceId: 'a', properties: {temperature: {numericValue: {value: 68, unit: '\u00b0F'}}}}]
  });
  assert.equal(sent.length, count);
  latest('preferences', 'weather_location').options.onData({instances: [CURRENT('a')]});
  let weather = sent.at(-1);
  assert.equal(weather.WX_TEMP_DC, 200);
  assert.equal(weather.WX_TEMP_UNIT, 1);
  assert.equal(weather.WX_EXPIRES, Math.floor(expiry / 1000));
  listeners.appmessage({payload: {REQ_LOCATION: 1}});
  assert.equal(subscriptions.at(-1).unsubscribed, true);
  assert.equal(subscriptions.at(-2).unsubscribed, true);
  await new Promise(resolve => setTimeout(resolve, 0));
  assert.equal(subscriptions.length, weatherSubs + 2);
  latest('preferences', 'weather_location').options.onData({instances: [CURRENT('a')]});
  latest('weather', 'location').options.onData({
    instances: [{instanceId: 'a', properties: {temperature: {numericValue: {value: 10, unit: '\u00b0C'}}}}]
  });
  weather = sent.at(-1);
  assert.ok(weather.WX_EXPIRES >= Math.floor(Date.now() / 1000) + 10799);
  latest('weather', 'location').options.onError(undefined);
  assert.equal(sent.at(-1).WX_CLEAR, 1);

  await page({CFG_USE_WEATHER: false});
  permission = 'denied';
  shown = await open();
  assert.match(JSON.stringify(shown.config), /permission is off/);
  assert.match(JSON.stringify(shown.config), /standard 10\u00b0C/);
  weatherSubs = subscriptions.length;
  await page({CFG_USE_WEATHER: true});
  assert.equal(sent.at(-2).CFG_USE_WEATHER, 1);
  assert.equal(sent.at(-1).WX_CLEAR, 1);
  assert.equal(subscriptions.length, weatherSubs);
  listeners.appmessage({payload: {REQ_LOCATION: 1}});
  await new Promise(resolve => setTimeout(resolve, 0));
  assert.equal(subscriptions.length, weatherSubs);
  assert.equal(JSON.parse(storage['pebble-pushto-tool.settings.v1']).useWeather, 1);
  listeners.ready({});
  await new Promise(resolve => setTimeout(resolve, 0));
  assert.equal(sent.at(-1).WX_CLEAR, 1);
  assert.equal(subscriptions.length, weatherSubs);
  permission = 'granted';
  await page({CFG_USE_WEATHER: false});
  delete context.Pebble.permissions;
  await page({CFG_USE_WEATHER: true});
  assert.equal(sent.at(-1).CFG_USE_WEATHER, 1);
  await new Promise(resolve => setTimeout(resolve, 0));
  assert.equal(subscriptions.length, weatherSubs + 2);

  await page({USE_GPS: false, LATITUDE: '10.5', LONGITUDE: '-20.25', ELEVATION: '100'});
  fix = sent.at(-1);
  assert.equal(fix.LOC_SOURCE, 1);
  assert.equal(fix.LOC_LAT_E6, 10500000);
  assert.equal(fix.LOC_LON_E6, -20250000);
  assert.equal(fix.LOC_ALT_M, 100);
  const pendingGps = gps.at(-1);
  pendingGps.success({coords: {latitude: 0, longitude: 0, altitude: 0, accuracy: 5}});
  assert.equal(sent.at(-1).LOC_SOURCE, 1);
  await page({ELEVATION: '200'});
  assert.equal(sent.at(-1).LOC_ALT_M, 200);
  // "Use phone GPS" is the stored manual flag, inverted.
  assert.equal(JSON.parse(storage['pebble-pushto-tool.settings.v1']).manual, 1);
  assert.equal((await open()).settings.USE_GPS, false);
  await page({USE_GPS: true});
  assert.equal(JSON.parse(storage['pebble-pushto-tool.settings.v1']).manual, 0);
  assert.equal((await open()).settings.USE_GPS, true);
  await page({USE_GPS: false});
  assert.equal(sent.at(-1).LOC_SOURCE, 1);

  // Hiding catalogs from the page sends the hidden IDs as little-endian uint16 bytes.
  count = sent.length;
  await page({CATALOGS: [true, true, true]});
  assert.deepEqual(Array.from(sent.at(-1).CFG_HIDDEN_CATALOGS), [0, 0]);
  assert.equal(sent.length, count + 1);
  count = sent.length;
  await page({CATALOGS: [true, false, true]});
  assert.deepEqual(Array.from(sent.at(-1).CFG_HIDDEN_CATALOGS), [0x34, 0x12]);
  assert.equal(sent.length, count + 1);
  assert.deepEqual(JSON.parse(storage[SETTINGS_KEY]).catalogs, {100: 1, 4660: 0, 300: 1});
  count = sent.length;
  await page({CATALOGS: [true, false, true]});
  assert.equal(sent.length, count);
  // A list that would hide every catalog is ignored.
  await page({CATALOGS: [false, false, false]});
  assert.equal(sent.length, count);
  assert.deepEqual(JSON.parse(storage[SETTINGS_KEY]).catalogs, {100: 1, 4660: 0, 300: 1});
  await page({CATALOGS: [true]});
  assert.equal(sent.length, count);
  await page({CATALOGS: [false, true, false]});
  assert.deepEqual(Array.from(sent.at(-1).CFG_HIDDEN_CATALOGS), [100, 0, 0x2c, 0x01]);
  shown = await open();
  assert.deepEqual(Array.from(shown.settings.CATALOGS), [false, true, false]);
  await page({ADVANCED: true});
  assert.equal(JSON.parse(storage[SETTINGS_KEY]).advanced, 1);
  shown = await open();
  assert.equal(shown.settings.ADVANCED, true);
  // The hidden list is sent again when the watch app starts.
  listeners.ready({});
  assert.deepEqual(Array.from(sent.at(-1).CFG_HIDDEN_CATALOGS), [100, 0, 0x2c, 0x01]);

  // New install: header defaults apply and nothing is stored until the user changes something.
  let fresh = startCompanion({}, TEST_CREDITS);
  assert.deepEqual(Array.from(fresh.sent[1].CFG_HIDDEN_CATALOGS), [0x34, 0x12]);
  assert.equal(fresh.storage[SETTINGS_KEY], undefined);
  assert.deepEqual(Array.from((await fresh.open()).settings.CATALOGS), [true, false, true]);
  // Saving the page unchanged keeps following the defaults.
  fresh.page({CATALOGS: [true, false, true]});
  assert.equal(fresh.storage[SETTINGS_KEY], undefined);
  // The real pack: Finest NGC, Caldwell and Constellations are hidden on a new install, all else shown.
  // Built here: CI runs these tests without a pebble build, so resources/generated may be absent.
  const creditsDir = fs.mkdtempSync(path.join(os.tmpdir(), 'pushto-credits-'));
  const creditsPath = path.join(creditsDir, 'catalog_credits.json');
  childProcess.execFileSync('python3', [
    path.join(__dirname, '../../tools/build_catalogs.py'),
    '--output', path.join(creditsDir, 'catalogs.bin'), '--credits-json', creditsPath
  ], {stdio: 'pipe'});
  const realCredits = JSON.parse(fs.readFileSync(creditsPath, 'utf8'));
  fs.rmSync(creditsDir, {recursive: true, force: true});
  fresh = startCompanion({}, realCredits);
  const bytes = Array.from(fresh.sent[1].CFG_HIDDEN_CATALOGS);
  const hiddenIds = [];
  for (let i = 0; i < bytes.length; i += 2) hiddenIds.push(bytes[i] | (bytes[i + 1] << 8));
  assert.deepEqual(hiddenIds.sort(), realCredits
    .filter(c => ['Finest NGC', 'Caldwell', 'Constellations'].includes(c.short_title))
    .map(c => c.id).sort());
  assert.equal(hiddenIds.length, 3);

  // Upgrade from the current key and from the legacy key keeps the v0.6.1 catalogs shown
  // (even the two hidden by default on a new install); a later catalog follows its default.
  const LEGACY = [0x7db1, 0x6431, 0x26c5, 0x2a1b, 0x3391];
  const upgradePack = LEGACY.map((id, i) => ({
    id, title: 'Legacy ' + i, short_title: 'L' + i, source: 'Test source', license: 'CC0-1.0',
    default_shown: i < 3
  })).concat([{id: 0x5555, title: 'New hidden', short_title: 'New', default_shown: false,
               source: 'Test source', license: 'CC0-1.0'}]);
  for (const key of [SETTINGS_KEY, 'astroslop.settings.v1']) {
    const upgraded = startCompanion({[key]: JSON.stringify({labelMode: 1})}, upgradePack);
    assert.deepEqual(Array.from(upgraded.sent[1].CFG_HIDDEN_CATALOGS), [0x55, 0x55]);
    assert.deepEqual(JSON.parse(upgraded.storage[SETTINGS_KEY]).catalogs,
                     {0x7db1: 1, 0x6431: 1, 0x26c5: 1, 0x2a1b: 1, 0x3391: 1});
    assert.deepEqual(Array.from((await upgraded.open()).settings.CATALOGS),
                     [true, true, true, true, true, false]);
  }
  // A catalog with no stored choice (added by a later release) uses its default.
  const later = startCompanion({[SETTINGS_KEY]: JSON.stringify({catalogs: {100: 1}})},
                               TEST_CREDITS);
  assert.deepEqual(Array.from(later.sent[1].CFG_HIDDEN_CATALOGS), [0x34, 0x12]);
  const stale = startCompanion({[SETTINGS_KEY]: JSON.stringify({catalogs: {100: 0, 4660: 1}})},
                               TEST_CREDITS);
  assert.deepEqual(Array.from(stale.sent[1].CFG_HIDDEN_CATALOGS), [100, 0]);
  // Invalid stored choices are ignored.
  const broken = startCompanion({[SETTINGS_KEY]: JSON.stringify({catalogs: {100: 7}})},
                                TEST_CREDITS);
  assert.deepEqual(Array.from(broken.sent[1].CFG_HIDDEN_CATALOGS), [0x34, 0x12]);

  // Settings page layout: section order, catalog checklist, advanced items.
  const layout = buildConfig({platform: 'emery', catalogCredits: TEST_CREDITS});
  const headings = layout.filter(item => item.type === 'section')
    .map(section => section.items[0].defaultValue);
  assert.deepEqual(headings, ['Catalogs', 'Favorites', 'Filters', 'Display', 'Backlight',
                              'Location', 'Advanced', 'About']);
  // Save comes before About; the catalog credits are collapsed.
  const order = layout.map(item => item.type === 'section' ? item.items[0].defaultValue : item.type);
  assert.deepEqual(order.slice(-3), ['Advanced', 'submit', 'About']);
  assert.match(JSON.stringify(layout), /<details><summary><strong>Catalog sources and terms<\/strong><\/summary>/);
  const list = JSON.stringify(layout).match(/"type":"checkboxgroup"[^}]*}/)[0];
  assert.match(list, /"messageKey":"CATALOGS"/);
  assert.match(list, /"label":"Enabled catalogs"/);
  assert.match(list, /"options":\["Test catalog","Hidden by default","Another"\]/);
  assert.match(list, /"defaultValue":\[true,false,true\]/);
  // Favorites is a switch in its own section, not a checkbox.
  const favoritesCredit = {id: require('../../src/pkjs/favorites').CATALOG_ID, title: 'Favorites'};
  const switched = buildConfig({platform: 'emery', catalogCredits: TEST_CREDITS.concat([favoritesCredit])})
    .filter(item => item.type === 'section').map(section => section.items);
  assert.equal(switched[0][1].options.length, 3);
  assert.deepEqual([switched[1][1].type, switched[1][1].messageKey, switched[1][1].defaultValue],
                   ['toggle', 'FAVORITES_SHOWN', true]);
  const sections = layout.filter(item => item.type === 'section');
  const keysIn = name => JSON.stringify(sections.find(section =>
    section.items[0].defaultValue === name).items);
  assert.match(keysIn('Advanced'), /ADVANCED/);
  assert.match(keysIn('Advanced'), /CFG_PRECISION/);
  assert.match(keysIn('Advanced'), /CFG_REFRACTION/);
  assert.doesNotMatch(keysIn('Display'), /CFG_PRECISION|CFG_REFRACTION/);
  assert.doesNotMatch(keysIn('Display'), /CFG_USE_WEATHER/);
  assert.match(keysIn('Display'), /CFG_ANIMATIONS[^{]*{[^{]*CFG_INVERT[^{]*$/);
  assert.match(keysIn('Location'), /USE_GPS[\s\S]*LATITUDE[\s\S]*CFG_USE_WEATHER/);
  assert.doesNotMatch(keysIn('Location'), /MANUAL/);
  const lowMemory = buildConfig({platform: 'flint', catalogCredits: TEST_CREDITS});
  assert.doesNotMatch(JSON.stringify(lowMemory), /CFG_PRECISION/);
  assert.match(JSON.stringify(lowMemory), /CFG_REFRACTION/);

  // The page script: Advanced toggle shows and hides the right items.
  const clayPage = fakePage([true, false, true], false);
  fresh.fakes.clay.customFn.call(clayPage.config);
  clayPage.build();
  const advancedIds = ['advanced-precision', 'advanced-refraction', 'advanced-filter-lists'];
  advancedIds.forEach(id => assert.equal(clayPage.items[id].visible, false, id));
  assert.equal(clayPage.items.ADVANCED.visible, true);
  clayPage.items.ADVANCED.set(true);
  advancedIds.forEach(id => assert.equal(clayPage.items[id].visible, true, id));
  clayPage.items.ADVANCED.set(false);
  advancedIds.forEach(id => assert.equal(clayPage.items[id].visible, false, id));
  // Starting with it on shows them straight away.
  const onPage = fakePage([true, true, true], true);
  fresh.fakes.clay.customFn.call(onPage.config);
  onPage.build();
  advancedIds.forEach(id => assert.equal(onPage.items[id].visible, true, id));
  // Low-memory pages have no precision item.
  const noPrecision = fakePage([true, true, true], false);
  delete noPrecision.items['advanced-precision'];
  fresh.fakes.clay.customFn.call(noPrecision.config);
  noPrecision.build();
  assert.equal(noPrecision.items['advanced-refraction'].visible, false);

  // Filter sliders, flashlight duration and manual location follow their toggles.
  const visible = ids => ids.map(id => clayPage.items[id].visible);
  const manualIds = ['manual-latitude', 'manual-longitude', 'manual-elevation', 'last-fix'];
  assert.deepEqual(visible(['min-elevation', 'max-magnitude', 'flashlight-duration']),
                   [true, false, false]);
  assert.deepEqual(visible(['gps-note', ...manualIds]), [true, false, false, false, false]);
  clayPage.items.CFG_MIN_ELEV_ENABLED.set(false);
  clayPage.items.CFG_MAX_MAG_ENABLED.set(true);
  clayPage.items.CFG_FLASHLIGHT_ENABLED.set(true);
  assert.deepEqual(visible(['min-elevation', 'max-magnitude', 'flashlight-duration']),
                   [false, true, true]);
  clayPage.items.USE_GPS.set(false);
  assert.deepEqual(visible(['gps-note', ...manualIds]), [false, true, true, true, true]);
  clayPage.items.USE_GPS.set(true);
  assert.deepEqual(visible(['gps-note', ...manualIds]), [true, false, false, false, false]);
  assert.equal(clayPage.items['last-fix-note'].visible, false);
  assert.equal(clayPage.items['last-fix'].disabled, true);

  // Copying a fix without altitude keeps the elevation and shows a note until GPS is back on.
  const fixPage = fakePage([true, true, true], false);
  fixPage.config.meta.userData.lastFix = {latitude: 1.5, longitude: 2.5, elevation: 0,
                                          altitudeKnown: false};
  fixPage.items.LATITUDE = new fixPage.Item('0');
  fixPage.items.LONGITUDE = new fixPage.Item('0');
  fixPage.items.ELEVATION = new fixPage.Item('46');
  fresh.fakes.clay.customFn.call(fixPage.config);
  fixPage.build();
  const altitudeNote = fixPage.items['last-fix-note'];
  assert.equal(altitudeNote.visible, false);
  fixPage.items.USE_GPS.set(false);
  assert.equal(altitudeNote.visible, false);
  fixPage.items['last-fix'].handlers.click.forEach(fn => fn());
  assert.deepEqual([fixPage.items.LATITUDE.get(), fixPage.items.LONGITUDE.get(),
                    fixPage.items.ELEVATION.get()], ['1.5', '2.5', '46']);
  assert.equal(altitudeNote.visible, true);
  fixPage.items.USE_GPS.set(true);
  assert.equal(altitudeNote.visible, false);

  // The last catalog cannot be unchecked: the box is restored and a note appears.
  const boxes = clayPage.items.CATALOGS;
  const note = clayPage.items['catalogs-note'];
  assert.equal(note.visible, false);
  boxes.toggleBox(0);
  assert.deepEqual(boxes.get(), [false, false, true]);
  assert.equal(note.visible, false);
  boxes.toggleBox(2);
  assert.deepEqual(boxes.get(), [false, false, true]);
  assert.equal(note.visible, true);
  boxes.toggleBox(1);
  assert.deepEqual(boxes.get(), [false, true, true]);
  assert.equal(note.visible, false);

  // Favorites counts as a catalog: with it on every box can be cleared, and with every box clear
  // its switch goes back on.
  const both = fakePage([true, false], false);
  both.items.FAVORITES_SHOWN = new both.Item(true);
  both.items['favorites-shown-note'] = new both.Item('');
  const sectionClasses = new Set();
  both.items.FAVORITES_SHOWN.$element = [{parentNode: {
    classList: {add: name => sectionClasses.add(name), remove: name => sectionClasses.delete(name)},
    ownerDocument: {createElement: () => ({}), head: {appendChild() {}}}}}];
  shown.customFn.call(both.config);
  both.build();
  const notes = () => [both.items['catalogs-note'].visible, both.items['favorites-shown-note'].visible];
  assert.deepEqual(notes(), [false, false]);
  both.items.CATALOGS.toggleBox(0);
  assert.deepEqual([both.items.CATALOGS.get(), notes()], [[false, false], [false, false]]);
  both.items.FAVORITES_SHOWN.set(false);
  assert.deepEqual([both.items.FAVORITES_SHOWN.get(), notes()], [true, [false, true]]);
  assert.equal(sectionClasses.has('collapsed'), false, 'put back on, so still open');
  both.items.CATALOGS.toggleBox(1);
  both.items.FAVORITES_SHOWN.set(false);
  assert.deepEqual([both.items.FAVORITES_SHOWN.get(), notes()], [false, [false, false]]);
  assert.equal(sectionClasses.has('collapsed'), true, 'the section collapses');
  both.items.CATALOGS.toggleBox(1);
  assert.deepEqual([both.items.CATALOGS.get(), notes()], [[false, true], [true, false]]);

  // The Favorites switch: its own page key, the same hidden list and storage as the checkboxes.
  const favoritesId = require('../../src/pkjs/favorites').CATALOG_ID;
  const withFavorites = startCompanion({}, TEST_CREDITS.concat(
    [{id: favoritesId, title: 'Favorites', short_title: 'Favorites', default_shown: true}]));
  const favoritesPage = await withFavorites.open();
  assert.deepEqual(Array.from(favoritesPage.settings.CATALOGS), [true, false, true]);
  assert.equal(favoritesPage.settings.FAVORITES_SHOWN, true);
  const hiddenIds16 = () => Array.from(withFavorites.sent.at(-1).CFG_HIDDEN_CATALOGS);
  withFavorites.page({CATALOGS: [true, false, true], FAVORITES_SHOWN: false});
  assert.deepEqual(hiddenIds16(), [0x34, 0x12, favoritesId & 0xFF, favoritesId >> 8]);
  assert.equal((await withFavorites.open()).settings.FAVORITES_SHOWN, false);
  withFavorites.page({CATALOGS: [false, false, false], FAVORITES_SHOWN: true});
  assert.deepEqual(hiddenIds16(), [100, 0, 0x34, 0x12, 0x2c, 0x01]);
  const sentCount = withFavorites.sent.length;
  withFavorites.page({CATALOGS: [false, false, false], FAVORITES_SHOWN: false});
  assert.equal(withFavorites.sent.length, sentCount, 'something stays on');

  // Test hook: a page response with phone catalogs stores them and sends the directory; the
  // watch's request then starts a transfer.
  const phone = startCompanion({}, TEST_CREDITS);
  const csv = fs.readFileSync(path.join(__dirname, 'fixtures', 'phone_catalog.csv'), 'utf8');
  phone.listeners.webviewclosed({response: encodeURIComponent(
    JSON.stringify({phoneCatalogs: [{id: 0x8001, csv}]}))});
  assert.equal(phone.sent.at(-1).CAT_DIRECTORY[0], 1);
  phone.listeners.appmessage({payload: {CAT_REQUEST: [1, 0x80, 1]}});
  assert.deepEqual(phone.sent.at(-1).CAT_BEGIN.slice(0, 3), [1, 0x80, 0]);
  const reloaded = startCompanion(phone.storage, TEST_CREDITS);
  assert.equal(reloaded.sent.filter(m => m.CAT_DIRECTORY).length, 1);
  // The platform list matches wscript's PHONE_CATALOG_PLATFORMS.
  const wscript = fs.readFileSync(path.join(__dirname, '../../wscript'), 'utf8');
  const listed = wscript.match(/PHONE_CATALOG_PLATFORMS = \(([^)]*)\)/)[1].match(/\w+/g);
  for (const platform of ['flint', 'basalt', 'chalk', 'diorite', 'emery', 'gabbro']) {
    const other = startCompanion({...phone.storage}, TEST_CREDITS, false, platform);
    assert.equal(other.sent.some(m => m.CAT_DIRECTORY), listed.includes(platform), platform);
  }
  // A watch without phone catalogs (flint, basalt, chalk, diorite) is sent no directory and no
  // catalog, even if catalogs are stored or a page response tries to add them.
  for (const platform of ['flint', 'basalt', 'chalk', 'diorite', 'gabbro']) {
    const other = startCompanion({...phone.storage}, TEST_CREDITS, false, platform);
    other.listeners.webviewclosed({response: encodeURIComponent(
      JSON.stringify({phoneCatalogs: [{id: 0x8002, csv}]}))});
    other.listeners.appmessage({payload: {CAT_REQUEST: [1, 0x80, 1]}});
    const catalogMessages = other.sent.filter(m => Object.keys(m).some(k => k.startsWith('CAT_')));
    assert.equal(catalogMessages.length > 0, platform === 'gabbro', platform);
  }

  await weatherSelectionTests();
  await require('./favorites.test.js').run();
  await satelliteTests();
  await ngcTests();
  await listTests();
  console.log('PebbleKit JS companion tests passed');
}

main().catch(error => { console.error(error); process.exitCode = 1; });
