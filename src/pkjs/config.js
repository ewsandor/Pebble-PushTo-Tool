/* Clay settings page layout. Keys without a CFG_ prefix are phone-only settings. */
'use strict';

var appMetadata = require('../../package.json');
var favoritesModule = require('./favorites');
var appVersion = appMetadata.version;
var appName = appMetadata.pebble.displayName;

function options(values) {
  return values.map(function(pair) { return {label: pair[1], value: String(pair[0])}; });
}

function escapeHtml(text) {
  return String(text).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}

/* Help text that is not tied to one control, styled like a control's description. Help is one short
 * phrase without a full stop; messages that answer an action are sentences. */
/* docs/custom-lists/index.html, served by GitHub Pages from docs/ on main. */
var LISTS_GUIDE = 'https://ewsandor.github.io/Pebble-PushTo-Tool/custom-lists/';

function note(id, text) {
  return {type: 'text', id: id,
          defaultValue: '<span class="description" style="padding:0">' + text + '</span>'};
}

function toggle(key, label, description) {
  return {type: 'toggle', messageKey: key, label: label, description: description};
}

/* page: {notice, catalogCredits, platform, favorites, favoritesLimit, favoritesAdd, satellites}
 * supplied when the page opens; favoritesAdd is [{id, title, objects: [label]}], the built-in
 * catalogs to add from; satellites is {status: [text per satellite]} on the watches that have
 * satellites and null elsewhere; ngc is true on the watches that hold phone catalogs. Items that
 * depend on a toggle carry an id and are shown only while it allows them (REVEALED_BY in
 * index.js). lists is the number of custom lists on the watches that hold them. */
function buildConfig(page) {
  var credits = (page.catalogCredits || []).map(function(credit) {
    return '<strong>' + escapeHtml(credit.title) + '</strong><br>Source: ' +
      escapeHtml(credit.source).replace(/; /g, ';<br>') + '<br>Terms: ' +
      escapeHtml(credit.license).replace(/; /g, ';<br>');
  }).join('<br><br>');
  var lowMemoryPlatforms = ['basalt', 'chalk', 'diorite', 'flint'];
  // Chalk's main screen has no room for a footer (rise/set and magnitude) or the temperature.
  var smallRound = page.platform === 'chalk';
  var displayItems = [
    {type: 'heading', defaultValue: 'Display'},
    {type: 'select', messageKey: 'CFG_LABEL_MODE', label: 'Object label',
     options: options([[0, 'ID'], [1, 'Name'], [2, 'ID + name']])},
    toggle('CFG_SHOW_TIME', 'Local time')
  ];
  if (!smallRound) {
    displayItems.push(
      toggle('CFG_SHOW_EVENT', 'Next rise or set'),
      toggle('CFG_SHOW_MAG', 'Magnitude')
    );
  }
  // The toggle itself stays visible; the items after it are revealed by it.
  var advancedItems = [
    {type: 'toggle', messageKey: 'ADVANCED', label: 'Show advanced settings'}
  ];
  if (lowMemoryPlatforms.indexOf(page.platform) === -1) {
    advancedItems.push({
      type: 'select', id: 'advanced-precision', messageKey: 'CFG_PRECISION',
      label: 'Coordinate precision',
      description: 'Estimated error is added when it is larger than the last digit, ' +
        'e.g. AZ (±0.025)',
      options: options([[0, '0.1 degrees'], [1, '0.01 degrees']])
    });
  }
  advancedItems.push({
    type: 'toggle', id: 'advanced-refraction', messageKey: 'CFG_REFRACTION',
    label: 'Atmospheric refraction',
    description: 'Corrects elevation near the horizon using local temperature ' +
      '(assumes 10°C when weather is unavailable)'
  });
  advancedItems.push({
    type: 'toggle', id: 'advanced-filter-lists', messageKey: 'CFG_FILTER_LISTS',
    label: 'Apply filters to Favorites and lists',
    description: 'Elevation and magnitude filters also apply to Favorites and custom lists'
  });
  displayItems.push(
    toggle('CFG_BANNER', 'Object banner'),
    // Every target platform has room for screen transitions.
    toggle('CFG_ANIMATIONS', 'Animations'),
    // Last: the only one that is off by default.
    toggle('CFG_INVERT', 'Invert colors')
  );
  var config = [{type: 'heading', defaultValue: appName}];
  if (page.notice) config.push({type: 'text', defaultValue: page.notice});
  var favoritesCredit = null;
  // Favorites has its own switch, in its section.
  var catalogs = (page.catalogCredits || []).filter(function(credit) {
    if (credit.id !== favoritesModule.CATALOG_ID) return true;
    favoritesCredit = credit;
    return false;
  });
  var catalogItems = [
    {type: 'heading', defaultValue: 'Catalogs'},
    {type: 'checkboxgroup', messageKey: 'CATALOGS', label: 'Enabled catalogs',
     options: catalogs.map(function(credit) { return credit.title; }),
     defaultValue: catalogs.map(function(credit) { return credit.default_shown !== false; })},
    note('catalogs-note', 'At least one catalog must stay on.')
  ];
  if (page.ngc) {
    catalogItems.push(
      toggle('NGC', 'Complete NGC/IC Catalog'),
      {type: 'input', id: 'ngc-ids', messageKey: 'NGC_IDS', label: 'NGC/IC numbers',
       description: 'Comma separated (up to 100)',
       attributes: {placeholder: 'NGC 7331, IC 434'}}
    );
  }
  if (page.satellites) {
    catalogItems.push(
      toggle('SATELLITES', 'Satellites',
             'Orbital elements are downloaded from CelesTrak'),
      {type: 'input', id: 'satellite-ids', messageKey: 'SATELLITE_IDS',
       label: 'NORAD catalog numbers',
       description: 'Comma separated (up to 32)',
       attributes: {placeholder: 'Empty restores the default list'}},
      {type: 'toggle', id: 'satellite-pass-alerts', messageKey: 'CFG_PASS_ALERTS',
       label: 'Vibrate for passes',
       description: '5 minutes and 1 minute before AOS, at AOS and at peak elevation'},
      {type: 'text', id: 'satellite-status', defaultValue:
       '<span class="description" style="padding:0">' +
       (page.satellites.status || []).map(escapeHtml).join('<br>') + '</span>'}
    );
  }
  var favorites = page.favorites || [];
  var favoritesItems = [
    {type: 'heading', defaultValue: 'Favorites'}
  ];
  if (favoritesCredit) {
    favoritesItems.push(
      {type: 'toggle', messageKey: 'FAVORITES_SHOWN', label: 'Show on watch',
       defaultValue: favoritesCredit.default_shown !== false},
      note('favorites-shown-note', 'At least one catalog must stay on.')
    );
  }
  favoritesItems.push({type: 'select', messageKey: 'FAVORITES_SORT', label: 'Sort by',
                       options: options([[0, 'Order added'], [1, 'Catalog'], [2, 'Name']])});
  if (favorites.length) {
    favoritesItems.push({
      type: 'checkboxgroup', messageKey: 'FAVORITES', label: 'Uncheck to remove',
      options: favorites.map(escapeHtml), defaultValue: favorites.map(function() { return true; })
    });
  } else if (!(page.favoritesAdd || []).length) {
    favoritesItems.push(note('favorites-empty', 'Hold Up on the watch to add the selected object'));
  }
  // Clay escapes option labels itself (a select's label is raw HTML, so that one is escaped here).
  var addCatalogs = page.favoritesAdd || [];
  if (addCatalogs.length) {
    // The add controls have ids and no message keys, so Clay does not return them; the page script
    // stages each addition in the hidden FAVORITES_ADD_LIST input, which Save returns (index.js).
    favoritesItems.push({
      type: 'select', id: 'favorites-add-catalog', label: 'Add from catalog', defaultValue: '',
      description: 'Or hold Up on the watch to add the selected object',
      options: [{label: 'None', value: ''}].concat(addCatalogs.map(function(catalog) {
        return {label: catalog.title, value: String(catalog.id)};
      }))
    });
    addCatalogs.forEach(function(catalog) {
      favoritesItems.push({
        type: 'select', id: 'favorites-add-' + catalog.id, label: escapeHtml(catalog.title),
        defaultValue: '',
        options: [{label: 'Choose an object', value: ''}].concat(
          catalog.objects.map(function(label, index) {
            return {label: label, value: String(index)};
          }))
      });
    });
    favoritesItems.push(
      {type: 'button', id: 'favorites-add-button', defaultValue: 'Add'},
      note('favorites-added', ''),
      {type: 'button', id: 'favorites-add-undo', defaultValue: 'Undo last add'},
      note('favorites-add-note', ''),
      {type: 'input', id: 'favorites-add-list', messageKey: 'FAVORITES_ADD_LIST', defaultValue: ''}
    );
  }
  if (page.favoritesLimit && favorites.length > page.favoritesLimit) {
    favoritesItems.push(note('favorites-limit-note',
                             'This watch shows only the first ' + page.favoritesLimit + ' favorites.'));
  }
  var listItems = [
    {type: 'heading', defaultValue: 'Custom lists'},
    note('lists-note', 'Turn a list on to edit it and show it on the watch. ' +
                       '<a href="' + LISTS_GUIDE + '" style="color:inherit">Guide and samples</a>')
  ];
  for (var list = 1; list <= (page.lists || 0); ++list) {
    listItems.push(
      {type: 'toggle', id: 'list-shown-' + list, messageKey: 'LIST_SHOWN_' + list,
       label: 'List ' + list},   // the page script shows the list's name here
      {type: 'listname', id: 'list-name-' + list, messageKey: 'LIST_NAME_' + list,
       label: 'Name'},
      {type: 'listbox', id: 'list-text-' + list, messageKey: 'LIST_TEXT_' + list,
       label: 'Objects'}
    );
  }
  return config.concat([
    {type: 'section', items: catalogItems},
    {type: 'section', items: favoritesItems}
  ], page.lists ? [{type: 'section', items: listItems}] : [], [
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'Filters'},
      toggle('CFG_MIN_ELEV_ENABLED', 'Filter by elevation'),
      {type: 'slider', id: 'min-elevation', messageKey: 'CFG_MIN_ELEV', label: 'Minimum elevation (degrees)',
       min: -10, max: 60, step: 1},
      toggle('CFG_MAX_MAG_ENABLED', 'Filter by magnitude'),
      {type: 'slider', id: 'max-magnitude', messageKey: 'CFG_MAX_MAG', label: 'Limiting magnitude',
       description: 'Larger magnitudes are fainter',
       min: -2, max: 15, step: 1}
    ]},
    {type: 'section', items: displayItems},
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'Backlight'},
      {type: 'toggle', messageKey: 'CFG_TINT', label: 'Red backlight',
       capabilities: ['PLATFORM_EMERY']},
      toggle('CFG_FLASHLIGHT_ENABLED', 'Flashlight',
             'Hold Select on the watch to turn on or off'),
      {type: 'select', id: 'flashlight-duration', messageKey: 'CFG_FLASHLIGHT_MIN', label: 'Duration',
       options: options([[1, '1 minute'], [2, '2 minutes'], [5, '5 minutes'], [10, '10 minutes']])}
    ]},
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'Location'},
      toggle('USE_GPS', 'Use phone GPS'),
      note('gps-note', 'Location is refreshed at launch and hourly. Hold Down on the watch to ' +
                       'refresh sooner'),
      {type: 'input', id: 'manual-latitude', messageKey: 'LATITUDE', label: 'Latitude (degrees, +N)',
       attributes: {type: 'number', min: -90, max: 90, step: 'any'}},
      {type: 'input', id: 'manual-longitude', messageKey: 'LONGITUDE', label: 'Longitude (degrees, +E)',
       attributes: {type: 'number', min: -180, max: 180, step: 'any'}},
      {type: 'input', id: 'manual-elevation', messageKey: 'ELEVATION', label: 'Elevation (meters)',
       description: 'Also sets the air pressure used for refraction',
       attributes: {type: 'number', min: -500, max: 12000, step: 1}},
      {type: 'button', id: 'last-fix', defaultValue: 'Use last phone GPS fix'},
      note('last-fix-note', 'That fix has no altitude; elevation was not changed.'),
      toggle('CFG_USE_WEATHER', 'Use local weather',
             (smallRound ? 'Temperature for refraction' :
               'Temperature in the status bar and for refraction') + ' (requires Pebble plugins)')
    ]},
    {type: 'section', items: [{type: 'heading', defaultValue: 'Advanced'}].concat(advancedItems)},
    {type: 'submit', defaultValue: 'Save'},
    {type: 'section', items: [
      {type: 'heading', defaultValue: 'About'},
      {type: 'text', defaultValue:
       '<strong>' + appName + ' ' + escapeHtml(appVersion) +
       '</strong><hr><br>' +
       '<strong>Algorithms and data</strong><br>' +
       '&bull; J. Meeus, Astronomical Algorithms.<br>' +
       '&bull; VSOP87, Bretagnon &amp; Francou / IMCCE.<br>' +
       '&bull; NASA/JPL Horizons and SBDB.<br>' +
       '&bull; Complete NGC/IC catalog: OpenNGC (github.com/mattiaverga/OpenNGC), ' +
       'CC-BY-SA-4.0.<br>' +
       '&bull; Sonia Keys (MIT).<br>' +
       '&bull; Satellite orbits: CelesTrak (celestrak.org), GP data from the US Space Force ' +
       '18th Space Defense Squadron.<br><br>' +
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
