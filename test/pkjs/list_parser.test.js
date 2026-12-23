'use strict';

/* The custom list parser (issue #8): formats, coordinates, references and bad rows. */
const assert = require('node:assert/strict');
const childProcess = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const parseList = require('../../src/pkjs/list_parser.js');
const {parserContext} = require('../../src/pkjs/lists.js');
const sampleLists = require('../../src/pkjs/sample_lists.js');
const {lookup} = require('../../src/pkjs/ngc.js');

const ROOT = path.join(__dirname, '../..');

/* The catalog index and NGC/IC data, built here: CI runs these tests without a pebble build. */
function build(tool) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'lists-'));
  const output = path.join(dir, 'out.json');
  childProcess.execFileSync('python3', [path.join(ROOT, 'tools', tool), '--output', output],
                            {stdio: 'pipe'});
  const data = JSON.parse(fs.readFileSync(output, 'utf8'));
  fs.rmSync(dir, {recursive: true, force: true});
  return data;
}

const index = build('build_catalog_index.py');
const ngc = build('build_ngc.py');
const context = parserContext(index);
context.ngc = (prefix, number) => lookup(ngc, prefix, number);
const parse = (text, using = context) => parseList(text, using);

/* "catalog/object ID" of a reference row. */
function target(row) {
  const [id, at] = row.ref.split(':').map(Number);
  const catalog = index.catalogs.find(entry => entry.id === id);
  return catalog.slug + '/' + catalog.objects[at][0];
}
const targets = text => parse(text).objects.map(target);
const errors = text => parse(text).status.slice(1);
const near = (a, b) => assert.ok(Math.abs(a - b) < 1e-9, `${a} != ${b}`);

// The sample list: every row is accepted.
const sample = parse(fs.readFileSync(path.join(__dirname, 'fixtures/winter_showpieces.csv'), 'utf8'));
assert.deepEqual(sample.status, ['13 objects']);
assert.equal(sample.objects.length, 13);
assert.equal(target(sample.objects[0]), 'sol_system/Jupiter');
assert.equal(sample.objects[3].id, 'NGC 869');
near(sample.objects[3].ra, 34.744);

// A plain list of names and IDs: case, spaces, leading zeros, ID before name.
assert.deepEqual(targets('m 031\nJUPITER\n  sirius\nNGC0891\n# note\n\n'),
                 ['messier/M31', 'sol_system/Jupiter', 'brightest_stars/alf CMa',
                  'rasc_finest_ngc/NGC 891']);
assert.deepEqual(targets('alfCMa\nandromeda  galaxy'), ['brightest_stars/alf CMa', 'messier/M31']);
assert.deepEqual(errors('m31\nAndromeda Galaxy'), ['line 2: duplicate of line 1']);
assert.deepEqual(errors('Sirius\nalf CMa'), ['line 2: duplicate of line 1']);
// The same object in several catalogs is not ambiguous; the first catalog wins.
assert.deepEqual(targets('NGC 891'), ['rasc_finest_ngc/NGC 891']);
assert.deepEqual(targets('Blue Snowball Nebula'), ['rasc_finest_ngc/NGC 7662']);
assert.deepEqual(targets('Iris Nebula'), ['caldwell/NGC 7023']);
// A name of several different objects is refused.
assert.deepEqual(errors('Spindle Galaxy\nsilver needle galaxy'), [
  'line 1: "Spindle Galaxy" is ambiguous: use M102 or NGC 3115',
  'line 2: "silver needle galaxy" is ambiguous: use NGC 891 or NGC 4244']);
// Curly apostrophes in names.
assert.equal(parse('Barnard\u2019s Galaxy').objects.length, 1);
// Caldwell and Messier numbers.
const caldwell = index.catalogs.find(entry => entry.slug === 'caldwell');
assert.deepEqual(targets('C14\nCaldwell 1\nMessier 42\nmessier013'),
                 ['caldwell/' + caldwell.objects[13][0], 'caldwell/' + caldwell.objects[0][0],
                  'messier/M42', 'messier/M13']);
assert.deepEqual(errors('C110\nC0'), ['line 1: no Caldwell object 110', 'line 2: no Caldwell object 0']);
assert.deepEqual(errors('C14\nCaldwell 14'), ['line 2: duplicate of line 1']);

// NGC/IC objects outside the built-in catalogs become own records.
const [flame, ic] = parse('IC 434,a name that is ignored\nngc 0001').objects;
assert.equal(flame.id, 'IC 434');
assert.equal(flame.name, 'Flame Nebula');
assert.ok(Math.abs(flame.dec + 2.46) < 0.1);
assert.equal(ic.id, 'NGC 1');
assert.equal(ic.type, 'galaxy');
assert.deepEqual(errors('891\nNGC 7841\nIC 0\nfoo'), [
  'line 1: write NGC 891 or IC 891, not a bare number',
  'line 2: NGC 7841 is not in the NGC/IC catalog',
  'line 3: IC 0 is not in the NGC/IC catalog', 'line 4: unknown object "foo"']);
// The settings page has no NGC/IC data: every number in range counts.
const page = parserContext(index);
assert.deepEqual(parse('NGC 7840\nIC 5386\nNGC 7841', page).status,
                 ['2 objects, 1 line skipped', 'line 3: NGC 7841 is not in the NGC/IC catalog']);

// Sexagesimal RA is hours, decimal RA degrees; curly quotes, primes, degree signs, Unicode minus.
for (const ra of ['5h35m17s', '5h 35m 17s', '5:35:17', '5 35 17', '05h35m17.0s', '"5 35 17"']) {
  near(parse(`x,,${ra},0`).objects[0].ra, (5 + 35 / 60 + 17 / 3600) * 15);
}
near(parse('x,,5h,0').objects[0].ra, 75);
near(parse('x,,5h35.5m,0').objects[0].ra, (5 + 35.5 / 60) * 15);
near(parse('x,,83.8,0').objects[0].ra, 83.8);
near(parse('x,,83.8\u00b0,0').objects[0].ra, 83.8);
const dec = -(5 + 23 / 60 + 28 / 3600);
for (const value of ['-05\u00b023\'28"', '\u221205\u00b023\u203228\u2033', '-05\u00b0 23\u2019 28\u201d',
                     '-5 23 28', '-05:23:28', '-5d23m28s', '"-05\u00b023\'28"""']) {
  near(parse(`x,,1,${value}`).objects[0].dec, dec);
}
near(parse('x,,1,+41 16').objects[0].dec, 41 + 16 / 60);
near(parse('x,,1,\u22125.39\u00b0').objects[0].dec, -5.39);
near(parse('x,,1,-0 30').objects[0].dec, -0.5);
for (const [row, message] of [
  ['x,,24h,0', 'RA out of range'], ['x,,360,0', 'RA out of range'], ['x,,-1,0', 'RA out of range'],
  ['x,,5 60,0', 'RA out of range'], ['x,,535m,0', 'RA not understood'],
  ['x,,abc,0', 'RA not understood'], ['x,,1,91', 'Dec out of range'], ['x,,1,-90 1', 'Dec out of range'],
  ['x,,1,north', 'Dec not understood'], ['x,,1,', 'RA without Dec'], ['x,,,1', 'Dec without RA'],
  [',,1,1', 'no ID or name'], [',', 'no ID or name'], ['x,,1,1,400', 'magnitude out of range'],
  ['x,,1,1,a', 'magnitude out of range'], ['x,,1,1,1,quasar', 'unknown type "quasar"'],
  ['x,,1,1,1,constructor', 'unknown type "constructor"'], ['x,,1,1,1,star,more', 'too many columns'],
  ['"x,,1,1', 'unmatched quote'], ['y'.repeat(32) + ',,1,1', 'ID too long'],
  [',' + '\u00e9'.repeat(32) + ',1,1', 'name too long']
]) {
  assert.deepEqual(errors(row), ['line 1: ' + message], row);
}

// Own objects: a missing type is "other", a missing magnitude is fine, ID or name may be empty; a
// name equal to a type label counts as no name.
const own = parse('a,,1,2\n,Only name,1,2,3.5,STAR\nb,Galaxy,1,2').objects;
assert.equal(own[0].type, 'other');
assert.equal(own[0].mag, undefined);
assert.deepEqual([own[1].id, own[1].name, own[1].mag, own[1].type], ['', 'Only name', 3.5, 'star']);
assert.equal(own[2].name, '');
assert.deepEqual(errors(',Galaxy,1,2'), ['line 1: no ID or name']);
assert.deepEqual(errors('M31,,1,2\nm 31'), ['line 2: duplicate of line 1']);

// Header: optional, any order, case-insensitive, ra/dec aliases, extra columns ignored; tabs.
for (const header of ['ID,Name,RA,DEC,Mag,Type', 'name,dec_deg,ra_deg,id,type,mag',
                      'id\tname\tra_deg\tdec_deg\tmag\ttype\tnotes']) {
  const names = header.split(/[,\t]/);
  const values = {id: 'z', name: 'Zed', ra: '10', dec: '20', mag: '5', type: 'star'};
  const delimiter = header.includes('\t') ? '\t' : ',';
  const row = names.map(name => values[name.toLowerCase().replace('_deg', '')] || '').join(delimiter);
  const [object] = parse(header + '\n' + row).objects;
  assert.deepEqual([object.id, object.ra, object.dec, object.mag, object.type],
                   ['z', 10, 20, 5, 'star'], header);
}
const full = parse('id,name,ra_deg,dec_deg,pm_ra_mas_yr,pm_dec_mas_yr,mag,type,hide_type\n' +
                   'p,Proper,1,2,-100,50,3,star,1\nM1').objects;
assert.deepEqual([full[0].pmRa, full[0].pmDec, full[0].hideType], [-100, 50, '1']);
assert.equal(target(full[1]), 'messier/M1');
assert.deepEqual(parse('name\nJupiter').status, ['1 object']);
// Tab or comma is decided per line; quoted fields keep their commas.
assert.equal(parse('a,,1,2\r\nb\t\t3\t4\rc,"One, two",5,6').objects.length, 3);
assert.equal(parse('c,"One, ""two""",5,6').objects[0].name, 'One, "two"');
assert.deepEqual(parse('\ufeff').status, ['0 objects']);

// At most 250 objects, and 20 error texts.
const many = count => Array.from({length: count}, (unused, i) => `o${i},,${i / 10},0`).join('\n');
assert.deepEqual(parse(many(250)).status, ['250 objects']);
assert.deepEqual(parse(many(251)).status,
                 ['250 objects', 'line 251: only the first 250 objects are used']);
assert.equal(parse(many(251)).objects.length, 250);
const bad = parse(Array(30).fill('nope').join('\n')).status;
assert.equal(bad.length, 22);
assert.equal(bad[0], '0 objects, 30 lines skipped');
assert.equal(bad[21], 'and 10 more');

// Lists of other programs. Known objects become references whatever position they come with;
// the others need a position. The rows follow the formats section 8.8 names.
const skySafari = object => 'SkyObject=BeginObject\n\tObjectID=4,0,1\n' +
  object.map(line => '\t' + line + '\n').join('') + 'EndObject=SkyObject\n';
let list = parse('SkySafariObservingListVersion=3.0\r\nSortedBy=Default Order\r\n' + [
  ['CommonName=Andromeda Galaxy', 'CatalogNumber=M 31', 'CatalogNumber=NGC 224', 'DefaultIndex=1'],
  ['CommonName=Jupiter'],
  ['CatalogNumber=PGC 1', 'CatalogNumber=NGC 1'],
  ['CommonName=McNaught', 'CommonName=220P', 'CatalogNumber=220'],
  ['CommonName=My star', 'CatalogNumber=$h Cas', 'CatalogNumber=HD 1', 'EndObjectRA=5.5', 'EndObjectDec=-10.25']
].map(skySafari).join(''));
assert.deepEqual(list.status, ['4 objects (SkySafari list), 1 line skipped',
                               'line 19: unknown object "McNaught"']);
assert.deepEqual(list.objects.slice(0, 2).map(target), ['messier/M31', 'sol_system/Jupiter']);
assert.equal(list.objects[2].id, 'NGC 1');
assert.deepEqual([list.objects[3].id, list.objects[3].name, list.objects[3].ra, list.objects[3].dec],
                 ['HD 1', 'My star', 82.5, -10.25], 'the RA is in hours');

const telescopius = 'Catalogue Entry,Familiar Name,Alternative Entries,Type,Constellation,' +
  'Right Ascension (j2000),Declination (j2000),Magnitude,Size,Notes,Right Ascension (jNow),' +
  'Declination (jNow),Label\r\n';
list = parse(telescopius +
  'M 33,Triangulum Galaxy,"NGC 598,MCG +05-04-069",Spiral Galaxy,Triangulum,01h 33\' 51"",' +
  '30\u00ba 39\' 37"",5.70,1.2\u00ba,"one; two; three\r\nfour",01h 35\' 20"",30\u00ba 47\' 40"",\r\n' +
  'CR 399,Coathanger,"MEL 0",Open Cluster,Vulpecula,19h 25\' 24"",-00\u00ba 11\' 00"",3.6,,,,,\r\n' +
  'SH 2-1,,,Emission Nebula,Scorpius,15h 58\' 0"",-26\u00ba 0\' 0"",,,,,,\r\n');
assert.deepEqual(list.status, ['3 objects (Telescopius list)']);
assert.equal(target(list.objects[0]), 'messier/M33');
near(list.objects[1].ra, (19 + 25.4 / 60) * 15);
near(list.objects[1].dec, -11 / 60);
assert.deepEqual([list.objects[1].type, list.objects[1].mag, list.objects[2].type, list.objects[2].mag],
                 ['open_cluster', 3.6, 'nebula', undefined]);
// The older export: every header quoted, no "(j2000)", single quote marks.
list = parse('"Catalogue Entry","Familiar Name","Alternative Entries","Type","Right Ascension","Declination"\n' +
             'X 1,,,Galaxy,03h 46\' 24",24\u00ba 06\' 50"\n');
near(list.objects[0].dec, 24 + 6 / 60 + 50 / 3600);

const stellarium = objects => JSON.stringify({version: '2.1', observingLists: {'{a}': {objects}}});
list = parse(stellarium([
  {designation: 'M 31', type: 'Nebula', objtype: 'galaxy', ra: '', dec: '', magnitude: '3.44'},
  {designation: 'Jupiter', type: 'Planet'},
  {designation: 'Mine', objtype: 'planetary nebula', ra: '0h42m44.3s', dec: '+41\u00b016\'09"',
   magnitude: '\u2014'},
  {designation: 'Nowhere', ra: '', dec: ''}, null]));
assert.deepEqual(list.status, ['3 objects (Stellarium list), 2 lines skipped',
                               'object 4: unknown object "Nowhere"', 'object 5: no ID or name']);
near(list.objects[2].ra, (42 / 60 + 44.3 / 3600) * 15);
assert.equal(list.objects[2].type, 'planetary_nebula');
assert.deepEqual(parse('{"a": 1}').status, ['0 objects', 'not a Stellarium observing list']);
assert.deepEqual(parse('{broken').status, ['0 objects', 'not a Stellarium observing list']);

// Tables: common column names, hours by column name, semicolons with decimal commas, and
// AstroHopper's name,ra,dec.
near(parse('Object,RAJ2000,DEJ2000,Vmag\nx,10.5,-3,4').objects[0].dec, -3);
near(parse('name,ra_hours,dec\nx,5.5,1').objects[0].ra, 82.5);
near(parse('Name,RA (deg),Dec (deg)\nx,5.5,1').objects[0].ra, 5.5);
near(parse('Name,RA (hours),Dec (deg)\nx,5.5,1').objects[0].ra, 82.5);
near(parse('id;name;ra;dec\nx;;10,5;-3,25').objects[0].dec, -3.25);
near(parse('x,5:30:00,-1.5').objects[0].ra, 82.5);
assert.deepEqual(errors('x,My name,5'), ['line 1: RA without Dec']);
// A spreadsheet pasted from another source: titles above the header, extra columns, several names and
// magnitudes in a cell, and degree signs and apostrophes of the old Mac encoding read as other letters.
const sheet = degree => ['', '\t\tMy objects', '\tMade up\t\t\tCoordinates',
  '\tName\tNotes\tObject Type\tMagnitudes\tRight Ascension\tDeclination', '\t\t\t\t\t\t',
  `\t"Beta Test, Jupiter"\tx\tDouble Star\t"1.0, 2.0"\t1 H 2 min.\t3${degree} 4'`,
  `\t"Gamma Test, Other"\ta; b, c\tTriple Star\t"4.7, 5.5"\t5 H 30.6 min.\t-0${degree} 30\u0150'`,
  `\tP 1\t\tVariable\t7.9-8.7; 6 days\t5 H 35 min.\t9${degree} 0'`,
  `\tP 2\t\tDiffuse Nebula\t7.95.3\t5 H 61 min.\t9${degree} 0'`,
  `\tP 3\t\tDiffuse Nebula\t7.95.3\t5 H 6 min.\t9${degree} 0'`].join('\r\n');
for (const degree of ['\u00b0', '\u0104', '\u00a1', '\ufffd']) {
  list = parse(sheet(degree));
  assert.deepEqual(list.status, ['4 objects, 1 line skipped', 'line 9: RA out of range'], degree);
  assert.equal(target(list.objects[0]), 'sol_system/Jupiter');
  assert.equal(list.objects[1].name, 'Gamma Test, Other');
  near(list.objects[1].ra, (5 + 30.6 / 60) * 15);
  near(list.objects[1].dec, -0.5);
  assert.deepEqual(list.objects.slice(1).map(object => object.mag),
                   [4.7, 7.9, undefined]);
  assert.deepEqual(list.objects.slice(2).map(object => object.type), ['variable_star', 'nebula']);
}
assert.match(list.objects[1].type, /_star$/);
// Rows after the first object are never taken for a header.
assert.deepEqual(errors('M31\nname,ra,dec'), ['line 2: RA without Dec']);
// Decimal hours in a plain RA column are read as degrees, with a warning.
const low = Array.from({length: 5}, (unused, i) => `o${i},,${i * 4},0`).join('\n');
assert.match(parse(low).status[1], /^Every RA is below 24/);
assert.equal(parse('id,name,ra_deg,dec_deg\n' + low).status.length, 1);

// The sample lists of the user guide: every line is used, on the phone and on the page.
const SAMPLES = path.join(ROOT, 'docs/custom-lists');
const samples = fs.readdirSync(SAMPLES).filter(name => name.endsWith('.csv'));
assert.deepEqual(samples.sort(), ['fall', 'spring', 'summer', 'winter'].map(s => s + '-showpieces.csv'));
// The app starts with the same four lists.
assert.deepEqual(sampleLists.map(list => list.name),
                 ['Example: Winter', 'Example: Spring', 'Example: Summer', 'Example: Fall']);
sampleLists.forEach(list => assert.equal(
  list.text, fs.readFileSync(path.join(SAMPLES, `${list.name.split(' ')[1].toLowerCase()}-showpieces.csv`), 'utf8')));
const guide = fs.readFileSync(path.join(SAMPLES, 'index.html'), 'utf8');
samples.forEach(name => {
  assert.ok(guide.includes(`data-file="${name}"`), name + ' is on the guide page');
  const text = fs.readFileSync(path.join(SAMPLES, name), 'utf8');
  const rows = text.split('\n').filter(line => line && line[0] !== '#').length - 1;
  assert.deepEqual(parse(text).status, [rows + ' objects'], name);
  assert.deepEqual(parseList(text, page).status, [rows + ' objects'], name);
});

// Self-contained: the settings page rebuilds it from its source, which Clay puts into the page
// with String.replace.
const source = parseList.toString();
assert.doesNotMatch(source, /\$[$&'`]|<\/script|\(\?<[=!]|=>|\b(const|let)\b/);
const rebuilt = new Function('return ' + source)();
assert.deepEqual(rebuilt('M31\nx,,1,2', page), parseList('M31\nx,,1,2', page));

console.log('Custom list parser tests passed');
