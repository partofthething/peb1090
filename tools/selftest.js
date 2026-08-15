// Checks on the phone-side logic that is otherwise only exercised by running
// the whole app against a real receiver.
//
//     node tools/selftest.js
//
// The record layout check is the important one: the watch casts the payload
// straight onto a struct, so a field that moves here silently corrupts every
// reading on the wrist.

var assert = require('assert');

var feed = require('../src/pkjs/feed');
var settings = require('../src/pkjs/settings');
var configPage = require('../src/pkjs/config_page');

var failures = 0;

function check(name, fn) {
  try {
    fn();
    console.log('  ok   ' + name);
  } catch (e) {
    failures++;
    console.log('  FAIL ' + name + '\n       ' + e.message);
  }
}

function u16(bytes, offset) {
  return bytes[offset] | (bytes[offset + 1] << 8);
}

function i16(bytes, offset) {
  var value = u16(bytes, offset);
  return value >= 0x8000 ? value - 0x10000 : value;
}

function u32(bytes, offset) {
  return (bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16) |
    (bytes[offset + 3] << 24)) >>> 0;
}

function ascii(bytes, offset, length) {
  return bytes.slice(offset, offset + length)
    .map(function (b) { return String.fromCharCode(b); })
    .join('')
    .replace(/ +$/, '');
}

console.log('record layout');

// One aircraft, due east of us and climbing, with every optional field present.
var ORIGIN = { lat: 47.6062, lon: -122.3321 };
var SAMPLE = {
  now: 1700000000,
  aircraft: [{
    hex: 'a1b2c3',
    flight: 'UAL123  ',
    r: 'N801UA',
    t: 'B739',
    lat: 47.6062,
    lon: -122.0,           // due east
    alt_baro: 31000,
    gs: 452,
    track: 271,
    baro_rate: 1216,
    squawk: '4517',
    seen_pos: 1.4
  }]
};

var picked = feed.selectAircraft(SAMPLE, ORIGIN, settings.DEFAULTS, 10);
var bytes = feed.pack(picked.visible);

check('one aircraft survives the filters', function () {
  assert.strictEqual(picked.visible.length, 1);
  assert.strictEqual(picked.total, 1);
});

check('record is exactly 48 bytes', function () {
  assert.strictEqual(bytes.length, feed.RECORD_SIZE);
  assert.strictEqual(feed.RECORD_SIZE, 48);
});

check('icao at offset 0', function () {
  assert.strictEqual(u32(bytes, 0), 0xa1b2c3);
});

check('east offset is positive, north is ~zero', function () {
  var east = i16(bytes, 4);   // decametres
  var north = i16(bytes, 6);
  assert.ok(east > 2000 && east < 2600, 'east was ' + east + ' dam');
  assert.ok(Math.abs(north) < 5, 'north was ' + north + ' dam');
});

check('altitude in tens of feet at offset 8', function () {
  assert.strictEqual(i16(bytes, 8), 3100);
});

check('speed, track and vertical rate', function () {
  assert.strictEqual(i16(bytes, 10), 452);
  assert.strictEqual(u16(bytes, 12), 271);
  assert.strictEqual(i16(bytes, 14), 1216);
});

check('squawk, distance, bearing and age', function () {
  assert.strictEqual(u16(bytes, 16), 4517);
  var distance = u16(bytes, 18); // decametres
  assert.ok(distance > 2000 && distance < 2600, 'distance was ' + distance + ' dam');
  assert.strictEqual(u16(bytes, 20), 90, 'due east should bear 090');
  assert.strictEqual(u16(bytes, 22), 14, 'age is in tenths of a second');
});

check('text fields are space padded in place', function () {
  assert.strictEqual(ascii(bytes, 24, 8), 'UAL123');
  assert.strictEqual(ascii(bytes, 32, 8), 'N801UA');
  assert.strictEqual(ascii(bytes, 40, 5), 'B739');
});

check('flags mark every field as valid', function () {
  var flags = bytes[45];
  assert.strictEqual(flags & 0x01, 0, 'not on the ground');
  assert.strictEqual(flags & 0x02, 0x02, 'altitude valid');
  assert.strictEqual(flags & 0x04, 0x04, 'speed valid');
  assert.strictEqual(flags & 0x08, 0x08, 'track valid');
  assert.strictEqual(flags & 0x10, 0x10, 'vertical rate valid');
  assert.strictEqual(flags & 0x20, 0x20, 'squawk valid');
});

console.log('feed handling');

check('aircraft on the ground are hidden by default', function () {
  var onGround = JSON.parse(JSON.stringify(SAMPLE));
  onGround.aircraft[0].alt_baro = 'ground';
  var result = feed.selectAircraft(onGround, ORIGIN, settings.DEFAULTS, 10);
  assert.strictEqual(result.visible.length, 0);
});

check('a stale position is dropped', function () {
  var stale = JSON.parse(JSON.stringify(SAMPLE));
  stale.aircraft[0].seen_pos = 600;
  var result = feed.selectAircraft(stale, ORIGIN, settings.DEFAULTS, 10);
  assert.strictEqual(result.visible.length, 0);
});

check('an aircraft with no position is dropped', function () {
  var noFix = JSON.parse(JSON.stringify(SAMPLE));
  delete noFix.aircraft[0].lat;
  delete noFix.aircraft[0].lon;
  var result = feed.selectAircraft(noFix, ORIGIN, settings.DEFAULTS, 10);
  assert.strictEqual(result.visible.length, 0);
});

check('emergency squawks are flagged', function () {
  var mayday = JSON.parse(JSON.stringify(SAMPLE));
  mayday.aircraft[0].squawk = '7700';
  var picked = feed.selectAircraft(mayday, ORIGIN, settings.DEFAULTS, 10);
  assert.strictEqual(feed.pack(picked.visible)[45] & 0x40, 0x40);
});

check('results come back sorted by distance', function () {
  var many = { now: 0, aircraft: [] };
  [0.9, 0.1, 0.5].forEach(function (offset, index) {
    many.aircraft.push({
      hex: '00000' + index, lat: ORIGIN.lat + offset, lon: ORIGIN.lon,
      alt_baro: 10000, seen_pos: 1
    });
  });
  var order = feed.selectAircraft(many, ORIGIN, settings.DEFAULTS, 10)
    .visible.map(function (item) { return item.entry.hex; });
  assert.deepStrictEqual(order, ['000001', '000002', '000000']);
});

check('the limit keeps the nearest, not the first seen', function () {
  var many = { now: 0, aircraft: [] };
  [0.9, 0.1, 0.5].forEach(function (offset, index) {
    many.aircraft.push({
      hex: '00000' + index, lat: ORIGIN.lat + offset, lon: ORIGIN.lon,
      alt_baro: 10000, seen_pos: 1
    });
  });
  var result = feed.selectAircraft(many, ORIGIN, settings.DEFAULTS, 1);
  assert.strictEqual(result.visible.length, 1);
  assert.strictEqual(result.visible[0].entry.hex, '000001');
  assert.strictEqual(result.total, 3, 'total counts everything in range');
});

console.log('server URL handling');

check('a bare host gains a scheme', function () {
  assert.strictEqual(feed.normaliseBase('192.168.1.50:8080'), 'http://192.168.1.50:8080');
  assert.strictEqual(feed.normaliseBase('http://pi.local/'), 'http://pi.local');
  assert.strictEqual(feed.normaliseBase('  '), '');
});

console.log('settings');

check('config page values are coerced back to their types', function () {
  var merged = settings.merge(settings.DEFAULTS, {
    serverUrl: '  http://pi.local:8080  ',
    refreshSec: '30',
    hideGround: 'false',
    maxRange: 'not a number'
  });
  assert.strictEqual(merged.serverUrl, 'http://pi.local:8080');
  assert.strictEqual(merged.refreshSec, 30);
  assert.strictEqual(merged.hideGround, false);
  assert.strictEqual(merged.maxRange, settings.DEFAULTS.maxRange);
});

check('unit and label codes match src/c/model.h', function () {
  assert.strictEqual(settings.unitCode({ units: 'nm' }), 0);
  assert.strictEqual(settings.unitCode({ units: 'mi' }), 1);
  assert.strictEqual(settings.unitCode({ units: 'km' }), 2);
  assert.strictEqual(settings.labelCode({ labelMode: 'none' }), 0);
  assert.strictEqual(settings.labelCode({ labelMode: 'flight' }), 1);
  assert.strictEqual(settings.labelCode({ labelMode: 'flightalt' }), 7);
  assert.strictEqual(settings.labelCode({ labelMode: 'nonsense' }), 1, 'falls back to flight');
});

console.log('config page');

var html = configPage.render(settings.DEFAULTS, settings.DEFAULTS);

check('every setting has a control on the page', function () {
  Object.keys(settings.DEFAULTS).forEach(function (key) {
    assert.ok(html.indexOf('id="' + key + '"') !== -1, key + ' has no control');
  });
});

check('the page ends in a comment so the emulator can append to it', function () {
  assert.ok(/<!--$/.test(html));
});

check('the return URL is recovered from the emulator query', function () {
  // The same expression the page uses, against a URL shaped like the one the
  // pebble tool builds when it appends its callback to the data URI.
  var href = 'data:text/html;charset=utf-8,%3Chtml%3E%3C!--' +
    '?return_to=http%3A%2F%2Flocalhost%3A51234%2Fclose%3F';
  var match = /[?&]return_to=([^&]+)/.exec(href);
  assert.ok(match, 'no return_to found');
  assert.strictEqual(decodeURIComponent(match[1]), 'http://localhost:51234/close?');

  var phone = 'data:text/html;charset=utf-8,%3Chtml%3E%3C!--';
  assert.strictEqual(/[?&]return_to=([^&]+)/.exec(phone), null, 'phones get no return_to');
});

console.log(failures ? '\n' + failures + ' failing' : '\nall good');
process.exit(failures ? 1 : 0);
