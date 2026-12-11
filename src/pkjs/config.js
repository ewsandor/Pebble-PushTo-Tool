/* Clay settings page layout. Keys without a CFG_ prefix are phone-only settings. */
'use strict';

var appMetadata = require('../../package.json');
var appVersion = appMetadata.version;
var appName = appMetadata.pebble.displayName;

function options(values) {
  return values.map(function(pair) { return {label: pair[1], value: String(pair[0])}; });
}

function escapeHtml(text) {
  return String(text).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}

/* Help text that is not tied to one control, styled like a control's description. */
function note(id, text) {
  return {type: 'text', id: id,
          defaultValue: '<span class="description" style="padding:0">' + text + '</span>'};
}

function toggle(key, label, description) {
  return {type: 'toggle', messageKey: key, label: label, description: description};
}

/* page: {notice, catalogCredits, platform} supplied when the page opens. Items that depend on a
 * toggle carry an id and are shown only while it allows them (REVEALED_BY in index.js). */
function buildConfig(page) {
  var credits = (page.catalogCredits || []).map(function(credit) {
    return '<strong>' + escapeHtml(credit.title) + '</strong><br>Source: ' +
      escapeHtml(credit.source).replace(/; /g, ';<br>') + '<br>Terms: ' +
      escapeHtml(credit.license).replace(/; /g, ';<br>');
  }).join('<br><br>');
  var lowMemoryPlatforms = ['basalt', 'chalk', 'diorite', 'flint'];
  var displayItems = [
    {type: 'heading', defaultValue: 'Display'},
    {type: 'select', messageKey: 'CFG_LABEL_MODE', label: 'Object label',
     options: options([[0, 'ID'], [1, 'Name'], [2, 'ID + name']])},
    toggle('CFG_SHOW_TIME', 'Show local time'),
    toggle('CFG_SHOW_EVENT', 'Show next rise or set'),
    toggle('CFG_SHOW_MAG', 'Show magnitude')
  ];
  // The toggle itself stays visible; the items after it are revealed by it.
  var advancedItems = [
    {type: 'toggle', messageKey: 'ADVANCED', label: 'Show advanced settings'}
  ];
  if (lowMemoryPlatforms.indexOf(page.platform) === -1) {
    advancedItems.push({
      type: 'select', id: 'advanced-precision', messageKey: 'CFG_PRECISION',
      label: 'Coordinate precision',
      description: 'The number of decimals shown. When the estimated error is larger than the last ' +
        'digit, it is shown next to AZ or EL, for example AZ (±0.025).',
      options: options([[0, '0.1 degrees'], [1, '0.01 degrees']])
    });
  }
  advancedItems.push({
    type: 'toggle', id: 'advanced-refraction', messageKey: 'CFG_REFRACTION',
    label: 'Atmospheric refraction',
    description: 'Corrects apparent elevation for bending of light by the atmosphere, most ' +
      'noticeable near the horizon. Uses elevation-based pressure and, when local weather is ' +
      'enabled, its temperature; otherwise assumes 10 C.'
  });
  displayItems.push(
    toggle('CFG_BANNER', 'Show object banner',
           'Briefly shows the object name or ID when you switch objects.'),
    toggle('CFG_INVERT', 'Invert colors')
  );
  // Every target platform has room for screen transitions.
  displayItems.push(toggle('CFG_ANIMATIONS', 'Animations',
                           'Slides between objects and catalogs, and opens the banner with ' +
                           'a short transition.'));
  var config = [{type: 'heading', defaultValue: appName}];
  if (page.notice) config.push({type: 'text', defaultValue: page.notice});
  var catalogs = page.catalogCredits || [];
  return config.concat([
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'Catalogs'},
      {type: 'checkboxgroup', messageKey: 'CATALOGS', label: 'Enabled catalogs',
       description: 'Select and long-press Select skip catalogs that are off. Your place in ' +
         'each catalog is kept.',
       options: catalogs.map(function(credit) { return credit.title; }),
       defaultValue: catalogs.map(function(credit) { return credit.default_shown !== false; })},
      {type: 'text', id: 'catalogs-note', defaultValue: 'At least one catalog must stay on.'}
    ]},
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'Filters'},
      toggle('CFG_MIN_ELEV_ENABLED', 'Skip objects below elevation',
             "Uses each object's current elevation above the horizon."),
      {type: 'slider', id: 'min-elevation', messageKey: 'CFG_MIN_ELEV', label: 'Minimum elevation (degrees)',
       description: 'Objects lower than this are skipped when moving through the catalog.',
       min: -10, max: 60, step: 1},
      toggle('CFG_MAX_MAG_ENABLED', 'Limit faintest magnitude',
             'Magnitude is inverse: larger numbers are dimmer.'),
      {type: 'slider', id: 'max-magnitude', messageKey: 'CFG_MAX_MAG', label: 'Faintest magnitude',
       description: 'Objects dimmer than this limit are skipped when browsing.',
       min: -2, max: 15, step: 1}
    ]},
    {type: 'section', items: displayItems},
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'Backlight'},
      {type: 'toggle', messageKey: 'CFG_TINT', label: 'Red backlight',
       capabilities: ['PLATFORM_EMERY']},
      toggle('CFG_FLASHLIGHT_ENABLED', 'Flashlight on long-press Select',
             'Hold Select to turn on; hold again to turn off.'),
      {type: 'text', capabilities: ['NOT_PLATFORM_EMERY'],
       defaultValue: 'This watch has a white backlight, which can affect night vision.'},
      {type: 'select', id: 'flashlight-duration', messageKey: 'CFG_FLASHLIGHT_MIN', label: 'Flashlight duration',
       options: options([[1, '1 minute'], [2, '2 minutes'], [5, '5 minutes'], [10, '10 minutes']])}
    ]},
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'Location'},
      toggle('USE_GPS', 'Use phone GPS',
             'Turn off to enter the observing location yourself.'),
      note('gps-note', 'Long-press Down on the watch to refresh location. If GPS altitude is ' +
           'unavailable, the watch assumes sea level and shows a warning.'),
      {type: 'input', id: 'manual-latitude', messageKey: 'LATITUDE', label: 'Latitude (degrees, +N)',
       description: 'North is positive; south is negative.',
       attributes: {type: 'number', min: -90, max: 90, step: 'any'}},
      {type: 'input', id: 'manual-longitude', messageKey: 'LONGITUDE', label: 'Longitude (degrees, +E)',
       description: 'East is positive; west is negative.',
       attributes: {type: 'number', min: -180, max: 180, step: 'any'}},
      {type: 'input', id: 'manual-elevation', messageKey: 'ELEVATION', label: 'Elevation (meters)',
       description: 'Above sea level; also sets estimated air pressure for refraction.',
       attributes: {type: 'number', min: -500, max: 12000, step: 1}},
      {type: 'button', id: 'last-fix', defaultValue: 'Use last phone GPS fix'},
      note('last-fix-note', 'Elevation is copied only when that fix has a GPS altitude.'),
      toggle('CFG_USE_WEATHER', 'Use local weather',
             'Uses the temperature of the first location in the Pebble app\'s weather list for ' +
             'the status bar and refraction correction. Requires plugins to be enabled.')
    ]},
    {type: 'section', items: [{type: 'heading', defaultValue: 'Advanced'}].concat(advancedItems)},
    {type: 'submit', defaultValue: 'Save'},
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'About'},
      {type: 'text', defaultValue:
       '<strong>' + appName + ' ' + escapeHtml(appVersion) +
       '</strong><hr><br>' +
       '<strong>Algorithms and code</strong><br>' +
       '&bull; J. Meeus, Astronomical Algorithms.<br>' +
       '&bull; VSOP87, Bretagnon &amp; Francou / IMCCE.<br>' +
       '&bull; NASA/JPL Horizons and SBDB.<br>' +
       '&bull; Sonia Keys (MIT).<br><br>' +
       '<strong>Icons</strong><br>Pebble iconography, Apache-2.0.<br><br>' +
       '<details><summary><strong>Catalog sources and terms</strong></summary><br>' + credits +
       '</details><hr><br>' +
       'Catalog data are for personal and scientific use only; review each ' +
       'source\'s terms.<br><br>Minor-planet elements are valid from 2026 through 2036.<br><br>' +
       'Source and complete credits: https://github.com/ewsandor/Pebble-PushTo-Tool'}
    ]}
  ]);
}

module.exports = buildConfig;
