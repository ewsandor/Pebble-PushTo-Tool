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

/* A companion with its own storage; returns what the tests need to drive it. */
function startCompanion(storage, credits) {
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
    console: {log(message) { (fakes.logs = fakes.logs || []).push(message); }},
    require(id) {
      if (id === '@rebble/clay') return FakeClay;
      if (id === './config') return require(path.join(__dirname, '../../src/pkjs/config.js'));
      return credits;
    },
    setTimeout,
    localStorage: {
      getItem(key) { return storage[key] || null; },
      setItem(key, value) { storage[key] = value; }
    },
    navigator: {},
    Pebble: {
      addEventListener(name, callback) { listeners[name] = callback; },
      openURL() {},
      getActiveWatchInfo() { return {platform: 'emery'}; },
      sendAppMessage(message, success) { sent.push(message); success(); }
    }
  };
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
  return {listeners, sent, fakes, storage, page, open};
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
    getSettings(response, convert) {
      assert.equal(convert, false);
      return JSON.parse(response);
    }
  }
  const context = {
    console: {log() {}},
    require(id) {
      if (id === '@rebble/clay') return FakeClay;
      if (id === './config') {
        return require(path.join(__dirname, '../../src/pkjs/config.js'));
      }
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
  // Legacy settings from before catalogs could be hidden: every catalog stays shown.
  assert.deepEqual(Array.from(sent[1].CFG_HIDDEN_CATALOGS), [0, 0]);
  assert.deepEqual(JSON.parse(storage[SETTINGS_KEY]).catalogs, {100: 1, 4660: 1, 300: 1});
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
  assert.deepEqual(Array.from(shown.settings.CATALOGS), [true, true, true]);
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
  assert.match(configText, /<strong>Algorithms and code<\/strong>/);
  assert.match(configText, /<strong>Catalog sources and terms<\/strong>/);
  assert.match(configText, /personal and scientific use only/);
  assert.match(configText, /bending of light near the horizon/);
  assert.match(configText, /Larger magnitudes are dimmer/);
  assert.match(configText, /Coordinate precision/);
  assert.match(configText, /it is shown next to AZ or EL, for example AZ \(±0\.025\)/);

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

  let count = sent.length;
  await page({CFG_MIN_ELEV: 61, CFG_LABEL_MODE: '1', CFG_SHOW_TIME: true, LATITUDE: ''});
  assert.equal(sent.length, count + 1);
  assert.deepEqual({...sent.at(-1)}, {CFG_LABEL_MODE: 1});
  count = sent.length;
  await page({CFG_LABEL_MODE: '1'});
  assert.equal(sent.length, count);

  await page({CFG_USE_WEATHER: true});
  let weatherSubs = subscriptions.length;
  assert.ok(weatherSubs >= 1);
  const expiry = Date.now() + 1800000;
  subscriptions.at(-1).options.onData({
    validUntilMs: expiry,
    instances: [{properties: {temperature: {numericValue: {value: 68, unit: '\u00b0F'}}}}]
  });
  let weather = sent.at(-1);
  assert.equal(weather.WX_TEMP_DC, 200);
  assert.equal(weather.WX_TEMP_UNIT, 1);
  assert.equal(weather.WX_EXPIRES, Math.floor(expiry / 1000));
  listeners.appmessage({payload: {REQ_LOCATION: 1}});
  assert.equal(subscriptions.at(-1).unsubscribed, true);
  await new Promise(resolve => setTimeout(resolve, 0));
  assert.equal(subscriptions.length, weatherSubs + 1);
  subscriptions.at(-1).options.onData({
    instances: [{properties: {temperature: {numericValue: {value: 10, unit: '\u00b0C'}}}}]
  });
  weather = sent.at(-1);
  assert.ok(weather.WX_EXPIRES >= Math.floor(Date.now() / 1000) + 10799);
  subscriptions.at(-1).options.onError(undefined);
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
  assert.equal(subscriptions.length, weatherSubs + 1);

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
  // The real pack: Finest NGC and Constellations are hidden on a new install, all else shown.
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
    .filter(c => ['Finest NGC', 'Constellations'].includes(c.short_title))
    .map(c => c.id).sort());
  assert.equal(hiddenIds.length, 2);

  // Upgrade from the current key and from the legacy key shows every catalog.
  for (const key of [SETTINGS_KEY, 'astroslop.settings.v1']) {
    const upgraded = startCompanion({[key]: JSON.stringify({labelMode: 1})}, TEST_CREDITS);
    assert.deepEqual(Array.from(upgraded.sent[1].CFG_HIDDEN_CATALOGS), [0, 0]);
    assert.deepEqual(JSON.parse(upgraded.storage[SETTINGS_KEY]).catalogs,
                     {100: 1, 4660: 1, 300: 1});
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
  assert.deepEqual(headings, ['Catalogs', 'Filters', 'Display', 'Backlight',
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
  const sections = layout.filter(item => item.type === 'section');
  const keysIn = name => JSON.stringify(sections.find(section =>
    section.items[0].defaultValue === name).items);
  assert.match(keysIn('Advanced'), /ADVANCED/);
  assert.match(keysIn('Advanced'), /CFG_PRECISION/);
  assert.match(keysIn('Advanced'), /CFG_REFRACTION/);
  assert.doesNotMatch(keysIn('Display'), /CFG_PRECISION|CFG_REFRACTION/);
  assert.doesNotMatch(keysIn('Display'), /CFG_USE_WEATHER/);
  assert.match(keysIn('Location'), /USE_GPS[\s\S]*LATITUDE[\s\S]*CFG_USE_WEATHER/);
  assert.doesNotMatch(keysIn('Location'), /MANUAL/);
  const lowMemory = buildConfig({platform: 'flint', catalogCredits: TEST_CREDITS});
  assert.doesNotMatch(JSON.stringify(lowMemory), /CFG_PRECISION/);
  assert.match(JSON.stringify(lowMemory), /CFG_REFRACTION/);

  // The page script: Advanced toggle shows and hides the right items.
  const clayPage = fakePage([true, false, true], false);
  fresh.fakes.clay.customFn.call(clayPage.config);
  clayPage.build();
  const advancedIds = ['advanced-precision', 'advanced-refraction'];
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

  console.log('PebbleKit JS companion tests passed');
}

main().catch(error => { console.error(error); process.exitCode = 1; });
