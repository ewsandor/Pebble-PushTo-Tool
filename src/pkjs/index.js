/* PebbleKit JS: location, optional weather, and the Clay settings page. */
'use strict';

var Clay = require('@rebble/clay');
var buildConfig = require('./config');
var catalogCredits = require('../../resources/generated/catalog_credits.json');
var catalogIndex = require('../../resources/generated/catalog_index.json');
var createPhoneCatalogs = require('./catalog_phone').createPhoneCatalogs;
var favoritesModule = require('./favorites');
var listFields = require('./list_fields');
var listParser = require('./list_parser');
var listsModule = require('./lists');
var ngcData = require('../../resources/generated/ngc.json');
var ngcModule = require('./ngc');
var satelliteModule = require('./satellites');

var SETTINGS_KEY = 'pebble-pushto-tool.settings.v1';
var LAST_FIX_KEY = 'pebble-pushto-tool.lastGpsFix.v1';
var LEGACY_SETTINGS_KEY = 'astroslop.settings.v1';
var LEGACY_LAST_FIX_KEY = 'astroslop.lastGpsFix.v1';
var WATCH_KEYS = {
  labelMode: 'CFG_LABEL_MODE', showTime: 'CFG_SHOW_TIME',
  showEvent: 'CFG_SHOW_EVENT', showMagnitude: 'CFG_SHOW_MAG',
  useWeather: 'CFG_USE_WEATHER', precision: 'CFG_PRECISION',
  banner: 'CFG_BANNER', inverted: 'CFG_INVERT',
  minElevationEnabled: 'CFG_MIN_ELEV_ENABLED', minElevation: 'CFG_MIN_ELEV',
  maxMagnitudeEnabled: 'CFG_MAX_MAG_ENABLED', maxMagnitude: 'CFG_MAX_MAG',
  refraction: 'CFG_REFRACTION', redTint: 'CFG_TINT',
  flashlightEnabled: 'CFG_FLASHLIGHT_ENABLED', flashlightMinutes: 'CFG_FLASHLIGHT_MIN',
  animations: 'CFG_ANIMATIONS', filterLists: 'CFG_FILTER_LISTS', passAlerts: 'CFG_PASS_ALERTS'
};
/* The page shows 'manual' inverted, as "Use phone GPS"; storage keeps 'manual'. */
var PHONE_KEYS = {manual: 'USE_GPS', latitude: 'LATITUDE', longitude: 'LONGITUDE', elevation: 'ELEVATION',
                  advanced: 'ADVANCED', favoritesSort: 'FAVORITES_SORT', satellites: 'SATELLITES',
                  satelliteIds: 'SATELLITE_IDS', ngc: 'NGC', ngcIds: 'NGC_IDS'};
var INVERTED_ON_PAGE = ['manual'];
var MAX_HIDDEN_CATALOGS = 16;
/* Watches that hold catalogs from the phone: PHONE_CATALOG_PLATFORMS in wscript. The others get
 * no directory and no catalogs. */
var PHONE_CATALOG_PLATFORMS = ['emery', 'gabbro'];
/* Watches that have satellites: SATELLITE_PLATFORMS in wscript (test/pkjs/companion.test.js checks
 * it). The phone does nothing satellite-related for the others. */
var SATELLITE_PLATFORMS = ['emery', 'gabbro'];
/* Farthest a saved weather location may be from the observer and still be used. */
var WEATHER_MATCH_KM = 50;
var EARTH_RADIUS_KM = 6371;
var LOCATION_SETTINGS = ['latitude', 'longitude', 'elevation'];
var BOOLEAN_SETTINGS = [
  'showTime', 'showEvent', 'showMagnitude', 'useWeather', 'precision', 'banner',
  'inverted', 'minElevationEnabled', 'maxMagnitudeEnabled', 'refraction', 'redTint',
  'flashlightEnabled', 'manual', 'animations', 'advanced', 'filterLists', 'satellites',
  'passAlerts', 'ngc'
];
var ALLOWED = {
  labelMode: [0, 1, 2], favoritesSort: [0, 1, 2], flashlightMinutes: [1, 2, 5, 10]
};
var RANGES = {
  minElevation: [-10, 60], maxMagnitude: [-2, 15],
  latitude: [-90, 90], longitude: [-180, 180], elevation: [-500, 12000]
};
var settings;
var lastFix = null;
var platform = '';
var weatherSub = null;
var placesSub = null;
var weatherUpdate = null;
var places = null;
var weatherGeneration = 0;
var requestGeneration = 0;
var queue = [];
var sending = false;
var phoneCatalogs = null;
var phoneMuted = false;
var favorites = null;
var satellites = null;
var ngc = null;
var lists = null;

function defaults() {
  return {
    labelMode: 2, showTime: 1, showEvent: 1, showMagnitude: 1, useWeather: 1,
    precision: 0, banner: 1, inverted: 0,
    minElevationEnabled: 1, minElevation: 0, maxMagnitudeEnabled: 0, maxMagnitude: 8,
    refraction: 1, redTint: 1, flashlightEnabled: platform === 'emery' ? 1 : 0,
    flashlightMinutes: 5, animations: 1, advanced: 0, filterLists: 0, passAlerts: 1, favoritesSort: 0, satellites: 0,
    satelliteIds: satelliteModule.defaultIds(), ngc: 0, ngcIds: [], catalogs: {}, manual: 0, latitude: 51.4778, longitude: -0.0015, elevation: 46
  };
}

function validSetting(name, value) {
  if (name === 'satelliteIds') return satelliteModule.validIdList(value);
  if (name === 'ngcIds') return ngcModule.validIdList(value);
  if (BOOLEAN_SETTINGS.indexOf(name) !== -1) return value === 0 || value === 1;
  if (ALLOWED[name]) return ALLOWED[name].indexOf(value) !== -1;
  if (RANGES[name]) {
    return typeof value === 'number' && isFinite(value) &&
      value >= RANGES[name][0] && value <= RANGES[name][1] &&
      (name === 'latitude' || name === 'longitude' || Math.floor(value) === value);
  }
  return false;
}

function readStorage(key) {
  var text = localStorage.getItem(key);
  if (!text) return null;
  try {
    return JSON.parse(text);
  } catch (error) {
    console.log('Invalid saved ' + key + ': ' + error.message);
    return null;
  }
}

function readMigratedStorage(key, legacyKey) {
  var value = readStorage(key);
  if (value !== null) return value;
  value = readStorage(legacyKey);
  if (value !== null) localStorage.setItem(key, JSON.stringify(value));
  return value;
}

/* Per-catalog choices are keyed by permanent catalog ID: {"<id>": 0|1}. A catalog without a
 * choice uses its header default (default_shown in catalog_credits.json). */
function catalogShown(id) {
  var choice = settings.catalogs[id];
  if (choice === 0 || choice === 1) return choice === 1;
  for (var i = 0; i < catalogCredits.length; ++i) {
    if (catalogCredits[i].id === id) return catalogCredits[i].default_shown !== false;
  }
  return true;
}

function hiddenCatalogIds() {
  return catalogCredits.filter(function(credit) { return !catalogShown(credit.id); })
    .map(function(credit) { return credit.id; }).slice(0, MAX_HIDDEN_CATALOGS);
}

/* Little-endian uint16 IDs as a byte array. Nothing hidden is sent as the invalid ID 0,
 * because a phone may drop an empty array. */
function hiddenCatalogBytes() {
  var bytes = [];
  hiddenCatalogIds().forEach(function(id) { bytes.push(id & 0xFF, (id >> 8) & 0xFF); });
  return bytes.length ? bytes : [0, 0];
}

function validCatalogChoices(value) {
  if (!value || typeof value !== 'object' || Array.isArray(value)) return false;
  return Object.keys(value).every(function(id) {
    return /^[0-9]+$/.test(id) && (value[id] === 0 || value[id] === 1);
  });
}

/* Catalog IDs of the v0.6.1 registry, the only catalogs that existed before catalogs could be
 * hidden. Fixed forever, like s_legacy_ids in src/c/services/selection.c (both are checked
 * against tools/build_catalogs.py by test/tools/test_build_catalogs.py). */
var LEGACY_CATALOG_IDS = [
  0x7db1,  // sol_system
  0x6431,  // brightest_stars
  0x26c5,  // messier
  0x2a1b,  // rasc_finest_ngc
  0x3391   // constellations
];

function loadSettings() {
  var result = defaults();
  var stored = readMigratedStorage(SETTINGS_KEY, LEGACY_SETTINGS_KEY);
  if (stored && typeof stored === 'object') {
    // Settings saved before catalogs could be hidden: keep every catalog the user had. Catalogs
    // added since follow their header default.
    if (!Object.prototype.hasOwnProperty.call(stored, 'catalogs')) {
      LEGACY_CATALOG_IDS.forEach(function(id) { result.catalogs[id] = 1; });
      localStorage.setItem(SETTINGS_KEY, JSON.stringify(result));
    } else if (validCatalogChoices(stored.catalogs)) {
      result.catalogs = stored.catalogs;
    } else {
      console.log('Ignoring invalid saved setting: catalogs');
    }
    Object.keys(result).forEach(function(name) {
      if (name === 'catalogs') return;
      if (Object.prototype.hasOwnProperty.call(stored, name)) {
        if (validSetting(name, stored[name])) result[name] = stored[name];
        else console.log('Ignoring invalid saved setting: ' + name);
      }
    });
  }
  return result;
}

function saveSettings() {
  localStorage.setItem(SETTINGS_KEY, JSON.stringify(settings));
}

function pump() {
  if (sending || queue.length === 0) return;
  sending = true;
  var item = queue[0];
  Pebble.sendAppMessage(item.message, function() {
    queue.shift();
    sending = false;
    if (item.done) item.done(true);
    pump();
  }, function(error) {
    sending = false;
    item.attempts += 1;
    console.log('AppMessage failed: ' + JSON.stringify(error));
    if (item.attempts >= 3 && !item.ready) {
      queue.shift();
      if (item.done) item.done(false);
      pump();
    } else {
      setTimeout(pump, item.ready ? 10000 : 1000 * item.attempts);
    }
  });
}

function send(message, ready, done) {
  queue.push({message: message, attempts: 0, ready: !!ready, done: done});
  pump();
}

function sendSettings() {
  var message = {};
  Object.keys(WATCH_KEYS).forEach(function(name) { message[WATCH_KEYS[name]] = settings[name]; });
  message.CFG_HIDDEN_CATALOGS = hiddenCatalogBytes();
  send(message);
}

function permissionState() {
  if (!Pebble.permissions || typeof Pebble.permissions.query !== 'function') {
    console.log('Location permission API unavailable');
    return Promise.resolve(typeof Pebble.subscribeToSource === 'function' ? 'unknown' : 'unavailable');
  }
  return Pebble.permissions.query('Location').catch(function(error) {
    console.log('Could not query Location permission: ' + error);
    return 'unavailable';
  });
}

function clearWeather() {
  send({WX_CLEAR: 1});
}

function errorDescription(error) {
  if (!error) return 'unknown error';
  return (error.code === undefined ? 'unknown' : error.code) +
    (error.message ? ' ' + error.message : '');
}

function unsubscribeWeather() {
  if (weatherSub) weatherSub.unsubscribe();
  if (placesSub) placesSub.unsubscribe();
  weatherSub = null;
  placesSub = null;
  weatherUpdate = null;
  places = null;
}

function subscribeWeather() {
  unsubscribeWeather();
  var generation = ++weatherGeneration;
  if (!settings.useWeather) {
    clearWeather();
    return;
  }
  if (typeof Pebble.subscribeToSource !== 'function') {
    console.log('Weather plugin API unavailable');
    clearWeather();
    return;
  }
  permissionState().then(function(state) {
    if (generation !== weatherGeneration) return;
    // The setting stays on; the watch falls back to standard temperature until access returns.
    if (state === 'denied') {
      console.log('Weather unavailable; Location permission is denied');
      clearWeather();
      return;
    }
    startWeather();
  });
}

/* Both sources share instanceIds: weather/location has the readings and
 * preferences/weather_location says where each one is. */
function startWeather() {
  weatherSub = Pebble.subscribeToSource({
    category: 'weather',
    item: 'location',
    properties: ['temperature'],
    onData: function(update) {
      weatherUpdate = update || null;
      selectWeather();
    },
    onError: function(error) {
      console.log('Weather unavailable: ' + errorDescription(error));
      weatherUpdate = null;
      clearWeather();
    }
  });
  placesSub = Pebble.subscribeToSource({
    category: 'preferences',
    item: 'weather_location',
    properties: ['latitude', 'longitude', 'current'],
    onData: function(update) {
      places = update && Array.isArray(update.instances) ? update.instances : [];
      selectWeather();
    },
    onError: function(error) {
      console.log('Weather locations unavailable: ' + errorDescription(error));
      places = null;
      clearWeather();
    }
  });
}

function numberProperty(properties, name) {
  var value = properties[name] && properties[name].numericValue &&
    properties[name].numericValue.value;
  return typeof value === 'number' && isFinite(value) ? value : null;
}

/* {id, current, latitude, longitude} for a weather location, or null if it can't be used. */
function parsePlace(instance) {
  if (!instance || instance.instanceId === undefined || instance.instanceId === null) return null;
  var properties = instance.properties || {};
  var current = !!(properties.current && properties.current.boolean &&
                   properties.current.boolean.value === true);
  var latitude = numberProperty(properties, 'latitude');
  var longitude = numberProperty(properties, 'longitude');
  if (latitude === null || longitude === null || latitude < -90 || latitude > 90 ||
      longitude < -180 || longitude > 180) {
    latitude = null;
    longitude = null;
  }
  return {id: String(instance.instanceId), current: current, latitude: latitude, longitude: longitude};
}

/* Great-circle distance on a sphere (haversine formula). */
function distanceKm(lat1, lon1, lat2, lon2) {
  var rad = Math.PI / 180;
  var dLat = (lat2 - lat1) * rad;
  var dLon = (lon2 - lon1) * rad;
  var a = Math.sin(dLat / 2) * Math.sin(dLat / 2) +
    Math.cos(lat1 * rad) * Math.cos(lat2 * rad) * Math.sin(dLon / 2) * Math.sin(dLon / 2);
  return 2 * EARTH_RADIUS_KM * Math.asin(Math.min(1, Math.sqrt(a)));
}

/* The saved location nearest the point within WEATHER_MATCH_KM, as {place, km}, or null.
 * The current-location entry is never a saved location. */
function nearestPlace(list, latitude, longitude) {
  var best = null;
  list.forEach(function(place) {
    if (place.current || place.latitude === null) return;
    var km = distanceKm(latitude, longitude, place.latitude, place.longitude);
    if (km <= WEATHER_MATCH_KM && (!best || km < best.km)) best = {place: place, km: km};
  });
  return best;
}

/* Chooses the weather location for the observer: GPS mode takes the current-location entry,
 * else (and in manual mode) the nearest saved location within WEATHER_MATCH_KM. Sends its
 * reading, or WX_CLEAR when nothing matches. Waits until both sources have answered. */
function selectWeather() {
  if (!settings.useWeather || !weatherUpdate || !places) return;
  var list = places.map(parsePlace).filter(function(place) { return place; });
  var chosen = null;
  if (!settings.manual) {
    chosen = list.filter(function(place) { return place.current; })[0] || null;
    if (chosen) console.log('Weather from the current location');
  }
  if (!chosen) {
    var observer = settings.manual ? {latitude: settings.latitude, longitude: settings.longitude}
                                   : lastFix;
    var nearest = observer ? nearestPlace(list, observer.latitude, observer.longitude) : null;
    if (nearest) {
      chosen = nearest.place;
      console.log('Weather from a saved location ' + Math.round(nearest.km) + ' km away');
    }
  }
  if (!chosen) {
    console.log('No weather location within ' + WEATHER_MATCH_KM + ' km of the observer');
    clearWeather();
    return;
  }
  var instances = Array.isArray(weatherUpdate.instances) ? weatherUpdate.instances : [];
  var instance = instances.filter(function(item) {
    return item && item.instanceId !== undefined && item.instanceId !== null &&
      String(item.instanceId) === chosen.id;
  })[0];
  sendReading(weatherUpdate, instance);
}

function sendReading(update, instance) {
  var reading = instance && instance.properties && instance.properties.temperature &&
    instance.properties.temperature.numericValue;
  if (!reading || typeof reading.value !== 'number' || !isFinite(reading.value) ||
      (reading.unit !== '\u00b0C' && reading.unit !== '\u00b0F')) {
    console.log('Weather update has no usable temperature');
    clearWeather();
    return;
  }
  var fahrenheit = reading.unit === '\u00b0F';
  var celsius = fahrenheit ? (reading.value - 32) * 5 / 9 : reading.value;
  if (celsius < -100 || celsius > 80) {
    console.log('Weather temperature is outside supported range');
    clearWeather();
    return;
  }
  var expires = typeof update.validUntilMs === 'number' &&
    isFinite(update.validUntilMs) ? update.validUntilMs : Date.now() + 3 * 60 * 60 * 1000;
  if (expires <= Date.now()) {
    console.log('Weather update has already expired');
    clearWeather();
    return;
  }
  send({
    WX_TEMP_DC: Math.round(celsius * 10),
    WX_TEMP_UNIT: fahrenheit ? 1 : 0,
    WX_EXPIRES: Math.floor(expires / 1000)
  });
}

function sendFix(fix, source) {
  send({
    LOC_LAT_E6: Math.round(fix.latitude * 1000000),
    LOC_LON_E6: Math.round(fix.longitude * 1000000),
    LOC_ALT_M: Math.round(fix.elevation),
    LOC_ALT_VALID: fix.altitudeKnown ? 1 : 0,
    LOC_ACC_M: source ? 0 : fix.accuracy,
    LOC_SOURCE: source,
    LOC_TIME: Math.floor(Date.now() / 1000)
  });
}

function manualFix() {
  return {
    latitude: settings.latitude, longitude: settings.longitude,
    elevation: settings.elevation, altitudeKnown: true, accuracy: 0
  };
}

function requestLocation(forced) {
  var generation = ++requestGeneration;
  subscribeWeather();
  if (settings.manual) {
    sendFix(manualFix(), 1);
    return;
  }
  if (!navigator.geolocation || typeof navigator.geolocation.getCurrentPosition !== 'function') {
    console.log('Phone geolocation is unavailable');
    send({LOC_ERROR: 3});
    return;
  }
  navigator.geolocation.getCurrentPosition(function(position) {
    if (generation !== requestGeneration) return;
    var coords = position.coords || {};
    if (typeof coords.latitude !== 'number' || !isFinite(coords.latitude) ||
        typeof coords.longitude !== 'number' || !isFinite(coords.longitude) ||
        coords.latitude < -90 || coords.latitude > 90 ||
        coords.longitude < -180 || coords.longitude > 180) {
      console.log('Phone supplied invalid GPS coordinates');
      send({LOC_ERROR: 3});
      return;
    }
    var altitudeKnown = typeof coords.altitude === 'number' && isFinite(coords.altitude) &&
      coords.altitude >= -500 && coords.altitude <= 12000;
    if (!altitudeKnown) console.log('GPS altitude unavailable; watch will use sea level');
    var accuracy = typeof coords.accuracy === 'number' && isFinite(coords.accuracy) &&
      coords.accuracy >= 0 ? Math.min(Math.round(coords.accuracy), 2147483647) : 2147483647;
    var fix = {
      latitude: coords.latitude, longitude: coords.longitude,
      elevation: altitudeKnown ? coords.altitude : 0,
      altitudeKnown: altitudeKnown, accuracy: accuracy
    };
    lastFix = fix;
    localStorage.setItem(LAST_FIX_KEY, JSON.stringify(fix));
    sendFix(fix, 0);
    selectWeather();
  }, function(error) {
    if (generation !== requestGeneration) return;
    console.log('Phone geolocation failed: ' + errorDescription(error));
    permissionState().then(function(state) {
      if (generation !== requestGeneration) return;
      send({LOC_ERROR: state === 'denied' ? 2 : state === 'prompt' ? 1 : 3});
    });
  }, {enableHighAccuracy: true, timeout: 30000, maximumAge: forced ? 0 : 60000});
}

function pageKey(name) {
  return WATCH_KEYS[name] || PHONE_KEYS[name];
}

/* Clay toggles hold booleans, selects and inputs hold strings, sliders hold numbers. */
function toPage(name) {
  var value = settings[name];
  if (INVERTED_ON_PAGE.indexOf(name) !== -1) return value !== 1;
  if (BOOLEAN_SETTINGS.indexOf(name) !== -1 && name !== 'precision') return value === 1;
  if (name === 'minElevation' || name === 'maxMagnitude') return value;
  if (name === 'satelliteIds' || name === 'ngcIds') return value.join(', ');
  return String(value);
}

function fromPage(value) {
  if (typeof value === 'boolean') return value ? 1 : 0;
  if (typeof value === 'string') return value.trim() === '' ? NaN : Number(value);
  return value;
}

/* Runs inside the Clay page; it cannot reference anything outside its own body. */
function settingsPageScript() {
  var clayConfig = this;
  clayConfig.on(clayConfig.EVENTS.AFTER_BUILD, function() {
    // Items shown only while a toggle is on (or, with off: true, off). Hidden items stay in
    // the page, so their values are still saved and come back when the toggle does.
    var REVEALED_BY = [
      {toggle: 'ADVANCED', ids: ['advanced-precision', 'advanced-refraction',
                                       'advanced-filter-lists']},
      {toggle: 'NGC', ids: ['ngc-ids']},
      {toggle: 'SATELLITES', ids: ['satellite-ids', 'satellite-pass-alerts', 'satellite-status']},
      {toggle: 'CFG_MIN_ELEV_ENABLED', ids: ['min-elevation']},
      {toggle: 'CFG_MAX_MAG_ENABLED', ids: ['max-magnitude']},
      {toggle: 'CFG_FLASHLIGHT_ENABLED', ids: ['flashlight-duration']},
      {toggle: 'USE_GPS', ids: ['gps-note']},
      {toggle: 'USE_GPS', off: true, ids: ['manual-latitude', 'manual-longitude',
                                           'manual-elevation', 'last-fix']}
    ];
    REVEALED_BY.forEach(function(rule) {
      var toggle = clayConfig.getItemByMessageKey(rule.toggle);
      if (!toggle) return;
      function update() {
        var shown = !toggle.get() === !!rule.off;
        rule.ids.forEach(function(id) {
          var item = clayConfig.getItemById(id);
          if (!item) return;
          if (shown) item.show();
          else item.hide();
        });
      }
      toggle.on('change', update);
      update();
    });

    // Custom lists: each is one toggle labelled with its name; the fields and the live status show
    // while it is on.
    var listData = clayConfig.meta.userData.lists;
    var listJoined = [];
    var setUpList = function(slot) {
      var toggle = clayConfig.getItemById('list-shown-' + slot);
      var name = clayConfig.getItemById('list-name-' + slot);
      var box = clayConfig.getItemById('list-text-' + slot);
      var label = toggle.$element[0].querySelector('.label');
      var line = box.$element[0].querySelector('.list-status');
      var initial = box.get();
      var updateName = function() {
        label.textContent = decodeURIComponent(name.get()).trim() || 'List ' + slot;
      };
      var updateShown = function() {
        [name, box].forEach(function(item) {
          if (toggle.get()) item.show();
          else item.hide();
        });
      };
      var updateStatus = function() {
        var value = box.get();
        var text = decodeURIComponent(value);
        var status = [];
        // Unchanged text: the phone's report from the last start or Save, which knows which
        // NGC/IC numbers exist and how large the list is.
        if (value === initial) status = listData.reports[slot - 1].map(decodeURIComponent);
        if (!status.length && text.trim()) status = listData.parse(text, listData.context).status;
        line.textContent = status.join('\n');
      };
      listJoined.push('list-name-' + slot, 'list-text-' + slot);
      name.on('change', updateName);
      name.on('input', updateName);
      toggle.on('change', updateShown);
      box.on('change', updateStatus);
      box.on('input', updateStatus);
      updateName();
      updateShown();
      updateStatus();
    };
    for (var slot = 1; listData && slot <= listData.count; ++slot) setUpList(slot);

    // The page can only load the domains of the app's Internet permission. Pebble.openUrl shows the
    // user the address and opens it in their browser instead; an older Pebble app follows the link.
    var guide = listData && clayConfig.getItemById('lists-note').$element[0].querySelector('a');
    if (guide) {
      guide.addEventListener('click', function(event) {
        if (typeof Pebble === 'undefined' || typeof Pebble.openUrl !== 'function') return;
        event.preventDefault();
        Promise.resolve(Pebble.openUrl(guide.href)).catch(function() {
          guide.textContent = guide.href;   // to copy or type
        });
      });
    }

    // Items that belong to the control above them: no separator line between (Clay draws one above
    // each item). The Advanced items are unrelated settings, so they keep theirs.
    var joined = ['last-fix-note', 'favorites-shown-note', 'favorites-add-button', 'favorites-added', 'favorites-add-undo',
                  'favorites-add-note'].concat(clayConfig.meta.userData.favoritesAddIds || [],
                                               listJoined);
    REVEALED_BY.forEach(function(rule) {
      if (rule.toggle !== 'ADVANCED') joined = joined.concat(rule.ids);
    });
    var style = null;
    joined.forEach(function(id) {
      var item = clayConfig.getItemById(id);
      if (!item || !item.$element) return;
      var node = item.$element[0];
      if (!style) {
        style = node.ownerDocument.createElement('style');
        style.textContent = '.component.joined:after{display:none !important}';
        node.ownerDocument.head.appendChild(style);
      }
      node.classList.add('joined');
    });

    // Help that matters only once the feature is on.
    ['SATELLITES', 'CFG_FLASHLIGHT_ENABLED'].forEach(function(key) {
      var toggle = clayConfig.getItemByMessageKey(key);
      if (!toggle || !toggle.$element) return;
      var help = toggle.$element[0].querySelector('.description');
      function update() { help.style.display = toggle.get() ? '' : 'none'; }
      toggle.on('change', update);
      update();
    });

    // At least one catalog, Favorites included, stays on: put back the one just turned off.
    var catalogs = clayConfig.getItemByMessageKey('CATALOGS');
    var note = clayConfig.getItemById('catalogs-note');
    var favoritesShown = clayConfig.getItemByMessageKey('FAVORITES_SHOWN');
    var favoritesNote = clayConfig.getItemById('favorites-shown-note');
    var last = catalogs.get().slice();
    var restoring = false;
    var checkShown = function(changed) {
      if (restoring) return;
      var current = catalogs.get();
      var listed = current.some(function(on) { return on; });
      note.hide();
      if (favoritesNote) favoritesNote.hide();
      if (listed || (favoritesShown && favoritesShown.get())) {
        last = current.slice();
        return;
      }
      restoring = true;
      if (changed === favoritesShown) {
        favoritesShown.set(true);
        favoritesNote.show();
      } else {
        catalogs.set(last.some(function(on) { return on; }) ? last : [true]);
        note.show();
      }
      restoring = false;
    };
    note.hide();
    if (favoritesNote) favoritesNote.hide();
    catalogs.on('change', function() { checkShown(catalogs); });
    if (favoritesShown) favoritesShown.on('change', function() { checkShown(favoritesShown); });

    // The rest of the Favorites section shows only while its switch is on. A class on the section
    // hides it, so the add controls below keep their own shown state.
    if (favoritesShown && favoritesShown.$element) {
      var section = favoritesShown.$element[0].parentNode;
      var rule = section.ownerDocument.createElement('style');
      rule.textContent = '.collapsed .component-toggle ~ .component{display:none !important}';
      section.ownerDocument.head.appendChild(rule);
      var collapse = function() {
        if (favoritesShown.get()) section.classList.remove('collapsed');
        else section.classList.add('collapsed');
      };
      favoritesShown.on('change', collapse);
      collapse();
    }

    // Add favorites: choose a catalog, choose an object, tap Add. Each addition is staged in the
    // hidden FAVORITES_ADD_LIST input ("catalogId:index,..."), which Save returns to the phone.
    var picker = clayConfig.getItemById('favorites-add-catalog');
    var addButton = clayConfig.getItemById('favorites-add-button');
    if (picker && addButton) {
      var data = clayConfig.meta.userData;
      var addIds = data.favoritesAddIds || [];
      var shownKeys = data.favoritesKeys || [];
      var limit = data.favoritesLimit || 0;
      var list = clayConfig.getItemById('favorites-add-list');
      var added = clayConfig.getItemById('favorites-added');
      var undo = clayConfig.getItemById('favorites-add-undo');
      var message = clayConfig.getItemById('favorites-add-note');
      var boxes = clayConfig.getItemByMessageKey('FAVORITES');
      var staged = [];
      var escape = function(text) {
        return String(text).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
      };
      var wrap = function(text) {
        return text ? '<span class="description" style="padding:0">' + escape(text) + '</span>' : '';
      };
      var chosen = function() {
        return clayConfig.getItemById('favorites-add-' + picker.get());
      };
      var labelOf = function(item, value) {
        var option = item.config.options[Number(value) + 1];
        return option ? option.label : value;
      };
      var ticked = function() {
        var keys = [];
        var on = boxes ? boxes.get() : [];
        shownKeys.forEach(function(key, i) { if (on[i]) keys.push(key); });
        return keys;
      };
      var refresh = function() {
        var item = chosen();
        list.set(staged.map(function(entry) { return entry.key; }).join(','));
        added.set(wrap(staged.length ? 'Added on save (' + staged.length + '): ' +
                       staged.map(function(entry) { return entry.label; }).join(', ') : ''));
        if (staged.length) {
          added.show();
          undo.show();
        } else {
          added.hide();
          undo.hide();
        }
        if (item && item.get()) addButton.enable();
        else addButton.disable();
      };
      var say = function(text) {
        message.set(wrap(text));
        if (text) message.show();
        else message.hide();
      };
      var fullText = 'Favorites is full (' + limit + '). Uncheck some to add more.';
      var showChosen = function() {
        addIds.forEach(function(id) {
          var item = clayConfig.getItemById(id);
          if (!item) return;
          if (id === 'favorites-add-' + picker.get()) item.show();
          else item.hide();
        });
        say('');
        refresh();
      };
      addIds.forEach(function(id) {
        var item = clayConfig.getItemById(id);
        if (item) item.on('change', refresh);
      });
      picker.on('change', showChosen);
      addButton.on('click', function() {
        var item = chosen();
        if (!item || !item.get()) return;
        var key = picker.get() + ':' + item.get();
        var label = labelOf(item, item.get());
        var taken = staged.map(function(entry) { return entry.key; }).concat(ticked());
        if (taken.indexOf(key) !== -1) {
          say(label + ' is already a favorite.');
        } else if (taken.length >= limit) {
          say(fullText);
        } else {
          staged.push({key: key, label: label});
          say('');
        }
        item.set('');
        refresh();
      });
      undo.on('click', function() {
        staged.pop();
        say('');
        refresh();
      });
      // Ticking boxes back on can leave too many: drop the newest staged entries.
      if (boxes) {
        boxes.on('change', function() {
          var room = limit - ticked().length;
          if (staged.length > Math.max(room, 0)) {
            staged = staged.slice(0, Math.max(room, 0));
            say(fullText);
          } else {
            say('');
          }
          refresh();
        });
      }
      list.hide();
      message.hide();
      showChosen();
    }

    var fix = clayConfig.meta.userData.lastFix;
    var button = clayConfig.getItemById('last-fix');
    // Shown only after copying a fix without altitude, until GPS is turned back on.
    var altitudeNote = clayConfig.getItemById('last-fix-note');
    altitudeNote.hide();
    clayConfig.getItemByMessageKey('USE_GPS').on('change', function() { altitudeNote.hide(); });
    if (!fix) {
      button.disable();
      return;
    }
    button.on('click', function() {
      clayConfig.getItemByMessageKey('LATITUDE').set(String(fix.latitude));
      clayConfig.getItemByMessageKey('LONGITUDE').set(String(fix.longitude));
      if (fix.altitudeKnown) {
        clayConfig.getItemByMessageKey('ELEVATION').set(String(Math.round(fix.elevation)));
        altitudeNote.hide();
      } else {
        altitudeNote.show();
      }
    });
  });
}

/* One CelesTrak request. done(status, text); status 0 means no answer (network error, timeout). */
function satelliteRequest(url, timeoutMs, done) {
  var finished = false;
  function end(status, text) {
    if (finished) return;
    finished = true;
    done(status, text);
  }
  try {
    var xhr = new XMLHttpRequest();
    xhr.open('GET', url);
    xhr.timeout = timeoutMs;
    xhr.onload = function() { end(xhr.status, xhr.responseText || ''); };
    xhr.onerror = function() { end(0, ''); };
    xhr.ontimeout = function() { end(0, ''); };
    xhr.onabort = function() { end(0, ''); };
    xhr.send();
  } catch (error) {
    console.log('Satellite request failed: ' + error.message);
    end(0, '');
  }
}

var clay = new Clay(buildConfig({catalogCredits: catalogCredits}), settingsPageScript,
                    {autoHandleEvents: false});
listFields.components.forEach(function(component) { clay.registerComponent(component); });

function permissionNotice(state) {
  if (state === 'denied') {
    return 'Location permission is off for this app; GPS and local weather are unavailable. ' +
      'Refraction correction uses a standard 10\u00b0C until Location is allowed.';
  }
  if (state === 'prompt') return 'Allow Location in the Pebble app if prompted.';
  return '';
}

function shortTitles() {
  var titles = {};
  catalogCredits.forEach(function(credit) { titles[credit.id] = credit.short_title; });
  return titles;
}

function showSettings() {
  if (satellites) satellites.trigger();
  var timeout = new Promise(function(resolve) { setTimeout(resolve, 2000, 'unknown'); });
  Promise.race([permissionState(), timeout]).then(function(state) {
    var stored = {};
    Object.keys(settings).forEach(function(name) {
      if (pageKey(name)) stored[pageKey(name)] = toPage(name);
    });
    var addCatalogs = favorites.addChoices();
    clay.config = buildConfig({
      notice: permissionNotice(state),
      catalogCredits: catalogCredits,
      platform: platform,
      favorites: favorites.pageItems(),
      favoritesLimit: favoritesModule.limitFor(platform),
      favoritesAdd: addCatalogs,
      satellites: satellites ? {status: satellites.statusLines()} : null,
      ngc: !!ngc,
      lists: lists ? listsModule.LIST_COUNT : 0
    });
    stored.CATALOGS = listedCredits().map(function(credit) { return catalogShown(credit.id); });
    stored.FAVORITES_SHOWN = catalogShown(favoritesModule.CATALOG_ID);
    // The page keeps no memory of what was ticked or chosen: Clay saves every value it gets back
    // and would restore it, so the list is all ticked and the add pickers are back on "None".
    stored.FAVORITES = favorites.pageItems().map(function() { return true; });
    stored.FAVORITES_ADD_LIST = '';
    var listView = lists ? lists.view() : [];
    listView.forEach(function(list, i) {
      stored['LIST_NAME_' + (i + 1)] = listFields.encodeText(list.name);
      stored['LIST_SHOWN_' + (i + 1)] = list.shown === 1;
      stored['LIST_TEXT_' + (i + 1)] = listFields.encodeText(list.text);
    });
    clay.meta.userData = {
      lists: lists ? {
        count: listView.length,
        // The status texts quote the list, so they are encoded like the text.
        reports: listView.map(function(list) { return list.status.map(listFields.encodeText); }),
        parse: listParser,
        context: listsModule.parserContext(catalogIndex)
      } : null,
      lastFix: lastFix,
      favoritesLimit: favoritesModule.limitFor(platform),
      favoritesKeys: favorites.view().map(function(item) { return item.catalogId + ':' + item.index; }),
      favoritesAddIds: addCatalogs.map(function(catalog) { return 'favorites-add-' + catalog.id; })
    };
    clay.setSettings(stored);
    Pebble.openURL(clay.generateUrl());
  });
}

function applyChanges(changes) {
  var names = Object.keys(changes);
  if (names.length === 0) return;
  var message = {};
  names.forEach(function(name) {
    settings[name] = changes[name];
    if (WATCH_KEYS[name]) message[WATCH_KEYS[name]] = changes[name];
    if (name === 'catalogs') message.CFG_HIDDEN_CATALOGS = hiddenCatalogBytes();
  });
  saveSettings();
  if (Object.keys(message).length) send(message);
  var moved = names.some(function(name) { return LOCATION_SETTINGS.indexOf(name) !== -1; });
  if (names.indexOf('manual') !== -1) {
    requestLocation(true);
  } else {
    if (settings.manual && moved) {
      requestGeneration += 1;
      sendFix(manualFix(), 1);
    }
    if (names.indexOf('useWeather') !== -1) subscribeWeather();
    else if (settings.manual && moved) selectWeather();
  }
  if (ngc && (names.indexOf('ngc') !== -1 || names.indexOf('ngcIds') !== -1)) {
    ngc.configure(settings.ngc === 1, settings.ngcIds);
  }
  if (satellites && (names.indexOf('satellites') !== -1 || names.indexOf('satelliteIds') !== -1)) {
    satellites.configure(settings.satellites === 1, settings.satelliteIds);
  }
}

/* The catalogs of the checkbox list: all but Favorites, which has a switch in its own section. */
function listedCredits() {
  return catalogCredits.filter(function(credit) { return credit.id !== favoritesModule.CATALOG_ID; });
}

/* New choices for every catalog from the checkbox list and the Favorites switch, or null if the
 * page value is unusable, unchanged, or would hide every catalog. */
function catalogChoicesFromPage(entry, favoritesEntry) {
  if (!entry || !Array.isArray(entry.value)) return null;
  var listed = listedCredits();
  if (entry.value.length !== listed.length ||
      !entry.value.every(function(on) { return typeof on === 'boolean'; })) {
    console.log('Ignoring invalid setting: catalogs');
    return null;
  }
  var shown = catalogCredits.map(function(credit) {
    var at = listed.indexOf(credit);
    if (at !== -1) return entry.value[at];
    return favoritesEntry && typeof favoritesEntry.value === 'boolean' ? favoritesEntry.value :
      catalogShown(credit.id);
  });
  if (!shown.some(function(on) { return on; })) {
    console.log('Ignoring catalog choices that would hide every catalog');
    return null;
  }
  var changed = false;
  var choices = {};
  catalogCredits.forEach(function(credit, i) {
    choices[credit.id] = shown[i] ? 1 : 0;
    if (shown[i] !== catalogShown(credit.id)) changed = true;
  });
  return changed ? choices : null;
}

/* The additions staged on the page: "catalogId:index,catalogId:index" in the order added. Parts
 * that are not two numbers are ignored, and at most `limit` are read. */
function stagedFavorites(value, limit) {
  if (typeof value !== 'string') return [];
  var found = [];
  value.split(',').slice(0, limit).forEach(function(part) {
    var match = /^([0-9]{1,5}):([0-9]{1,3})$/.exec(part);
    if (match) found.push([Number(match[1]), Number(match[2])]);
  });
  return found;
}

/* The custom lists as the page returns them. A field that is missing or unreadable is left out,
 * which keeps what is stored. */
function listUpdates(values) {
  var updates = [];
  for (var list = 1; list <= listsModule.LIST_COUNT; ++list) {
    var update = {};
    var name = values['LIST_NAME_' + list], text = values['LIST_TEXT_' + list];
    var shown = values['LIST_SHOWN_' + list];
    if (name && listFields.decodeText(name.value) !== null) update.name = listFields.decodeText(name.value);
    if (text && listFields.decodeText(text.value) !== null) update.text = listFields.decodeText(text.value);
    if (shown && typeof shown.value === 'boolean') update.shown = shown.value ? 1 : 0;
    updates.push(update);
  }
  return updates;
}

function saveSettingsPage(response) {
  var values;
  try {
    values = clay.getSettings(response, false);
  } catch (error) {
    console.log('Ignoring settings page response: ' + error.message);
    return;
  }
  var changes = {};
  Object.keys(settings).forEach(function(name) {
    var entry = values[pageKey(name)];
    if (!entry || typeof entry !== 'object') return;
    var value;
    if (name === 'satelliteIds') value = satelliteModule.parseIdList(entry.value);
    else if (name === 'ngcIds') {
      if (!ngc) return;
      value = ngc.parseList(entry.value);
    } else value = fromPage(entry.value);
    if (INVERTED_ON_PAGE.indexOf(name) !== -1 && typeof entry.value === 'boolean') value = 1 - value;
    if (!validSetting(name, value)) console.log('Ignoring invalid setting: ' + name);
    else if (JSON.stringify(value) !== JSON.stringify(settings[name])) changes[name] = value;
  });
  var catalogChange = catalogChoicesFromPage(values.CATALOGS, values.FAVORITES_SHOWN);
  if (catalogChange) changes.catalogs = catalogChange;
  // The checkbox list follows the sort order the page was opened with, so it is applied before
  // the new order takes effect (applyChanges). The watch gets a list only if its view changed.
  var limit = favoritesModule.limitFor(platform);
  var before = favorites.snapshot(limit);
  if (values.FAVORITES && !favorites.applyPage(values.FAVORITES.value)) {
    console.log('Ignoring favorites: the list changed while the page was open');
  }
  stagedFavorites(values.FAVORITES_ADD_LIST && values.FAVORITES_ADD_LIST.value, limit)
    .forEach(function(entry) { favorites.add(entry[0], entry[1], limit); });
  applyChanges(changes);
  if (lists) lists.save(listUpdates(values));
  if (favorites.snapshot(limit) !== before) favorites.onRequest(limit);
}

Pebble.addEventListener('ready', function() {
  var watch = Pebble.getActiveWatchInfo();
  platform = watch && watch.platform ? watch.platform : '';
  settings = loadSettings();
  lastFix = readMigratedStorage(LAST_FIX_KEY, LEGACY_LAST_FIX_KEY);
  send({JS_READY: 1}, true);
  sendSettings();
  // Favorites serve every platform. The watch asks for its list (FAV_REQUEST); nothing is pushed.
  favorites = favoritesModule.createFavorites({
    storage: localStorage,
    index: catalogIndex,
    sortMode: function() { return settings.favoritesSort; },
    shortTitles: shortTitles,
    send: function(message, done) { send(message, false, done); },
    log: function(text) { console.log(text); }
  });
  favorites.remap();
  var later = function(fn, ms) { var timer = setTimeout(fn, ms); return function() { clearTimeout(timer); }; };
  satellites = null;
  phoneCatalogs = PHONE_CATALOG_PLATFORMS.indexOf(platform) === -1 ? null : createPhoneCatalogs({
    storage: localStorage,
    send: function(message, done) { send(message, false, done); },
    log: function(text) { console.log(text); },
    later: later,
    onElementsRequest: function(all) { if (satellites) satellites.trigger(all); }
  });
  ngc = phoneCatalogs && ngcModule.createNgc({
    data: ngcData,
    catalogs: phoneCatalogs,
    log: function(text) { console.log(text); }
  });
  // Installs or removes the catalog quietly: the directory goes out once, below.
  if (ngc) ngc.configure(settings.ngc === 1, settings.ngcIds, true);
  lists = phoneCatalogs && listsModule.createLists({
    storage: localStorage,
    catalogs: phoneCatalogs,
    index: catalogIndex,
    ngcData: ngcData,
    log: function(text) { console.log(text); }
  });
  var listsChanged = !!lists && lists.apply(true);
  if (phoneCatalogs && SATELLITE_PLATFORMS.indexOf(platform) !== -1) {
    satellites = satelliteModule.createSatellites({
      storage: localStorage,
      request: satelliteRequest,
      now: function() { return Date.now(); },
      later: later,
      permission: Pebble.permissions && typeof Pebble.permissions.query === 'function' ?
        function(name) { return Pebble.permissions.query(name); } : undefined,
      log: function(text) { console.log(text); },
      catalogs: phoneCatalogs
    });
    // Installs the catalog quietly (the directory goes out once, below), then fetches if due.
    satellites.configure(settings.satellites === 1, settings.satelliteIds, true);
  }
  if (phoneCatalogs && (phoneCatalogs.count() || listsChanged)) phoneCatalogs.sendDirectory();
  if (settings.useWeather) subscribeWeather();
  console.log('Pebble PushTo Tool phone companion ready');
});

Pebble.addEventListener('appmessage', function(event) {
  if (event.payload && event.payload.REQ_LOCATION) {
    requestLocation(event.payload.REQ_LOCATION === 2);
  }
  if (favorites && event.payload) {
    var limit = favoritesModule.limitFor(platform);
    if (event.payload.FAV_SET) favorites.onSet(event.payload.FAV_SET, limit);
    if (event.payload.FAV_REQUEST) favorites.onRequest(limit);
  }
  if (phoneCatalogs && event.payload) {
    if (event.payload.CAT_REQUEST && !phoneMuted) phoneCatalogs.onRequest(event.payload.CAT_REQUEST);
    if (event.payload.CAT_ACK) phoneCatalogs.onAck(event.payload.CAT_ACK);
  }
});

/* Test hook: a settings-page response that holds {"phoneCatalogs": [{"id", "csv"}]} replaces the
 * stored phone catalogs with those and sends the directory; "mute": true also makes the phone
 * ignore catalog requests, as if it were out of reach. It lets the emulator tests place a catalog
 * on the phone (test/emulator/run.py); the settings page never produces such a response. A custom
 * list takes its ID (0x8001 to 0x8004) back at the next start or list change; the IDs of unused
 * lists are left to the hook. */
function phoneCatalogsFromResponse(response) {
  var parsed;
  try {
    parsed = JSON.parse(decodeURIComponent(response));
  } catch (error) {
    return false;
  }
  if (!parsed || !Array.isArray(parsed.phoneCatalogs)) return false;
  if (!phoneCatalogs) {
    console.log('This watch does not hold phone catalogs');
    return true;
  }
  phoneCatalogs.clear();
  phoneMuted = parsed.mute === true;
  parsed.phoneCatalogs.forEach(function(item) {
    var problem = item.id === ngcModule.CATALOG_ID ? 'catalog id is reserved' :
      phoneCatalogs.add(item.id, item.csv);
    if (problem) console.log('Phone catalog ' + item.id + ' refused: ' + problem);
  });
  phoneCatalogs.sendDirectory();
  return true;
}

/* Test hook: a settings-page response that holds {"favorites": [{"catalogId", "objectId"}]}
 * replaces the favorites list; "mute": true also makes the phone ignore FAV_SET and FAV_REQUEST
 * until a hook response without it (test/emulator/run.py). The settings page never produces one. */
function favoritesFromResponse(response) {
  var parsed;
  try {
    parsed = JSON.parse(decodeURIComponent(response));
  } catch (error) {
    return false;
  }
  if (!parsed || !Array.isArray(parsed.favorites)) return false;
  favorites.replace(parsed.favorites);
  favorites.mute(parsed.mute === true);
  return true;
}

/* Test hook: a settings-page response that holds {"satellitesTest": {"omm": [OMM objects], "mute":
 * bool}} turns satellites on with those satellites, cached as if fetched now (no CelesTrak
 * request: the emulator's phone cannot reach it), and sends the directory. An empty "omm" list
 * turns satellites off again. "mute": true makes the phone ignore catalog requests (until the
 * next start). The enabled state and list are saved as the settings page would. Used only by
 * test/emulator/run.py; the settings page never produces such a response. */
function satellitesFromResponse(response) {
  var parsed;
  try {
    parsed = JSON.parse(decodeURIComponent(response));
  } catch (error) {
    return false;
  }
  if (!parsed || !parsed.satellitesTest || typeof parsed.satellitesTest !== 'object') return false;
  if (!satellites) {
    console.log('This watch does not hold satellites');
    return true;
  }
  phoneMuted = parsed.satellitesTest.mute === true;
  var accepted = satellites.seedForTest(parsed.satellitesTest.omm);
  console.log('Satellites test hook: ' + accepted.length + ' satellites');
  // Saved like the settings page would, so that the satellites survive an app restart.
  settings.satellites = accepted.length ? 1 : 0;
  if (accepted.length) settings.satelliteIds = accepted;
  saveSettings();
  return true;
}

Pebble.addEventListener('showConfiguration', showSettings);

Pebble.addEventListener('webviewclosed', function(event) {
  if (!event || !event.response) return;
  var catalogsHook = phoneCatalogsFromResponse(event.response);
  var satellitesHook = satellitesFromResponse(event.response);
  var favoritesHook = favoritesFromResponse(event.response);
  if (!catalogsHook && !satellitesHook && !favoritesHook) saveSettingsPage(event.response);
});
