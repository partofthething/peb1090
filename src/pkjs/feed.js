// Fetching aircraft.json from readsb / tar1090, projecting it into a local
// east/north frame around the user, and packing the nearest few into the fixed
// stride byte array the watch expects.

var settingsModule = require('./settings');

var EARTH_RADIUS_M = 6371000;
var DEG_TO_RAD = Math.PI / 180;

// east_dam and north_dam are int16 decametres, so nothing beyond 327 km can be
// represented. Cap well inside that even when the user asks for no range limit.
var HARD_RANGE_CAP_M = 300000;

// Where different receiver front-ends put aircraft.json, relative to whatever
// base URL the user typed in. Probed in order, and the winner is remembered.
var CANDIDATE_PATHS = [
  '/data/aircraft.json',
  '/tar1090/data/aircraft.json',
  '/skyaware/data/aircraft.json',
  '/dump1090-fa/data/aircraft.json',
  '/dump1090/data/aircraft.json',
  '/adsb/data/aircraft.json'
];

var PATH_CACHE_KEY = 'peb1090-path-cache';
var RECEIVER_CACHE_KEY = 'peb1090-receiver-cache';

// --- flags, mirroring AircraftFlags in src/c/model.h -----------------------
var FLAG_ON_GROUND = 1 << 0;
var FLAG_ALT_VALID = 1 << 1;
var FLAG_SPEED_VALID = 1 << 2;
var FLAG_TRACK_VALID = 1 << 3;
var FLAG_VERT_RATE_VALID = 1 << 4;
var FLAG_SQUAWK_VALID = 1 << 5;
var FLAG_EMERGENCY = 1 << 6;
var FLAG_ROTORCRAFT = 1 << 7;

// ICAO type designators for helicopters common enough to be worth knowing about
// when the aircraft does not transmit an emitter category. Nothing about the
// designator itself says "helicopter", so it has to be a list.
var HELICOPTER_TYPES = (
  'A109 A119 A129 A139 A149 A169 A189 A339 ' +
  'AS32 AS3B AS50 AS55 AS65 A600 ' +
  'B06 B06T B47G B105 B212 B222 B230 B407 B412 B427 B429 B430 B505 BK17 ' +
  'CABR ' +
  'EC20 EC25 EC30 EC35 EC45 EC55 EC75 EH10 EN28 EN48 ' +
  'G2CA H500 H60 H47 H53 H64 ' +
  'KA32 LYNX MD52 MD60 MD90 MI2 MI8 MI17 MI24 MI26 NH90 ' +
  'R22 R44 R66 S52 S61 S64 S70 S76 S92 S269 S300 S330 ' +
  'TIGR UH1 W3 ZA30'
).split(' ').reduce(function (set, code) {
  set[code] = true;
  return set;
}, {});

var RECORD_SIZE = 48;

// ---------------------------------------------------------------------------
// URL handling
// ---------------------------------------------------------------------------

function normaliseBase(url) {
  var base = String(url || '').trim();
  if (!base) {
    return '';
  }
  if (!/^https?:\/\//i.test(base)) {
    base = 'http://' + base;
  }
  return base.replace(/\/+$/, '');
}

// Swap the filename on a URL that points at aircraft.json. receiver.json is
// always served from the same directory.
function siblingUrl(url, filename) {
  return url.replace(/[^/]*(\?.*)?$/, filename);
}

function candidateUrls(settings, filename) {
  var base = normaliseBase(settings.serverUrl);
  if (!base) {
    return [];
  }
  filename = filename || 'aircraft.json';

  // An explicit path wins outright; so does a URL that already points at a
  // .json file, which is how you reach a non-standard setup.
  var explicit = String(settings.dataPath || '').trim();
  if (explicit) {
    return [siblingUrl(base + (explicit.charAt(0) === '/' ? '' : '/') + explicit, filename)];
  }
  if (/\.json(\?.*)?$/i.test(base)) {
    return [siblingUrl(base, filename)];
  }

  var urls = [];
  var remembered = null;
  try {
    var cache = JSON.parse(localStorage.getItem(PATH_CACHE_KEY)) || {};
    remembered = cache[base] || null;
  } catch (e) {
    remembered = null;
  }
  if (remembered) {
    urls.push(siblingUrl(base + remembered, filename));
  }
  CANDIDATE_PATHS.forEach(function (path) {
    if (path !== remembered) {
      urls.push(siblingUrl(base + path, filename));
    }
  });
  return urls;
}

function rememberPath(settings, url) {
  var base = normaliseBase(settings.serverUrl);
  var path = url.slice(base.length);
  try {
    var cache = JSON.parse(localStorage.getItem(PATH_CACHE_KEY)) || {};
    if (cache[base] !== path) {
      cache[base] = path;
      localStorage.setItem(PATH_CACHE_KEY, JSON.stringify(cache));
    }
  } catch (e) {
    console.log('peb1090: could not cache data path: ' + e);
  }
}

// The receiver never moves, so remembering where it is makes it available the
// instant the app opens rather than one round trip later.
function readCachedReceiver(base) {
  try {
    var cache = JSON.parse(localStorage.getItem(RECEIVER_CACHE_KEY)) || {};
    var entry = cache[base];
    if (entry && isFinite(entry.lat) && isFinite(entry.lon)) {
      return { lat: entry.lat, lon: entry.lon };
    }
  } catch (e) {
    console.log('peb1090: could not read the receiver cache: ' + e);
  }
  return null;
}

function cacheReceiver(base, position) {
  try {
    var cache = JSON.parse(localStorage.getItem(RECEIVER_CACHE_KEY)) || {};
    cache[base] = position;
    localStorage.setItem(RECEIVER_CACHE_KEY, JSON.stringify(cache));
  } catch (e) {
    console.log('peb1090: could not cache the receiver position: ' + e);
  }
}

// ---------------------------------------------------------------------------
// Fetching
// ---------------------------------------------------------------------------

// Every outcome funnels through settle(), and completion is taken from
// `loadend` as well as `load` and `error`. Not every host fires the event you
// would expect - the emulator's XHR reports a refused connection with nothing
// but `loadend` - and a request that never reports back would wedge polling for
// the rest of the session.
function fetchJson(url, timeoutMs, isWanted, onSuccess, onError) {
  var request = new XMLHttpRequest();
  var settled = false;

  function fail(reason) {
    if (!settled) {
      settled = true;
      onError(reason);
    }
  }

  function succeed(parsed) {
    if (!settled) {
      settled = true;
      onSuccess(parsed);
    }
  }

  function finish() {
    if (settled) {
      return;
    }
    if (!request.status) {
      fail('unreachable');
      return;
    }
    if (request.status < 200 || request.status >= 300) {
      fail('HTTP ' + request.status);
      return;
    }
    var parsed;
    try {
      parsed = JSON.parse(request.responseText);
    } catch (e) {
      fail('not JSON');
      return;
    }
    if (!parsed || !isWanted(parsed)) {
      fail('unexpected content');
      return;
    }
    succeed(parsed);
  }

  request.open('GET', url, true);
  request.timeout = timeoutMs;
  request.onload = finish;
  request.onloadend = finish;
  request.onerror = function () {
    fail('unreachable');
  };
  request.ontimeout = function () {
    fail('timed out');
  };

  try {
    request.send();
  } catch (e) {
    fail(String(e).slice(0, 30));
  }
}

// Walk the candidate list until one of them answers with what we asked for.
function fetchFirstMatch(urls, isWanted, onSuccess, onError) {
  var index = 0;
  var firstError = null;

  function attempt() {
    if (index >= urls.length) {
      onError(firstError || 'unreachable', 'network');
      return;
    }
    var url = urls[index++];
    fetchJson(url, 8000, isWanted, function (json) {
      onSuccess(json, url);
    }, function (reason) {
      if (!firstError) {
        firstError = reason;
      }
      attempt();
    });
  }

  attempt();
}

function looksLikeAircraft(json) {
  return Array.isArray(json.aircraft);
}

function fetchAircraft(settings, onSuccess, onError) {
  var urls = candidateUrls(settings);
  if (urls.length === 0) {
    onError('no server URL', 'noServer');
    return;
  }
  fetchFirstMatch(urls, looksLikeAircraft, function (json, url) {
    rememberPath(settings, siblingUrl(url, 'aircraft.json'));
    onSuccess(json, url);
  }, onError);
}

// The receiver's own position, from the receiver.json that sits next to
// aircraft.json. Most setups publish it; those that do not simply yield null.
//
// onDone(position, settled) - `settled` distinguishes "the receiver answered,
// and it has no position to give" from "could not reach it". Only the first is
// a final answer; treating a network blip as final would leave the app with no
// fallback for the rest of the session.
function fetchReceiverPosition(settings, onDone) {
  var base = normaliseBase(settings.serverUrl);
  if (!base) {
    onDone(null, true);
    return;
  }

  var cached = readCachedReceiver(base);
  if (cached) {
    onDone(cached, true);
    return;
  }

  fetchFirstMatch(candidateUrls(settings, 'receiver.json'), function (json) {
    // Anything that parses as a JSON object at this path is receiver.json; a
    // receiver with no position still serves one, just without coordinates.
    return typeof json === 'object';
  }, function (json) {
    if (typeof json.lat === 'number' && typeof json.lon === 'number' &&
        isFinite(json.lat) && isFinite(json.lon)) {
      var position = { lat: json.lat, lon: json.lon };
      cacheReceiver(base, position);
      onDone(position, true);
    } else {
      onDone(null, true);
    }
  }, function () {
    onDone(null, false);
  });
}

// ---------------------------------------------------------------------------
// Projection and filtering
// ---------------------------------------------------------------------------

function toNumber(value) {
  return typeof value === 'number' && isFinite(value) ? value : null;
}

// readsb reports altitude as a number of feet, or the string "ground".
function readAltitude(raw) {
  if (raw === 'ground') {
    return { feet: 0, onGround: true, valid: true };
  }
  var feet = toNumber(raw);
  if (feet === null) {
    return { feet: 0, onGround: false, valid: false };
  }
  return { feet: feet, onGround: false, valid: true };
}

// Emitter category A7 is the authoritative answer, when the aircraft bothers to
// send one. Falling back to the type designator catches the rest, as long as
// the receiver has an aircraft database to look types up in.
function isRotorcraft(entry) {
  if (String(entry.category || '').toUpperCase() === 'A7') {
    return true;
  }
  return HELICOPTER_TYPES[String(entry.t || '').toUpperCase().trim()] === true;
}

function isEmergency(entry) {
  if (entry.emergency && entry.emergency !== 'none') {
    return true;
  }
  var squawk = String(entry.squawk || '');
  return squawk === '7500' || squawk === '7600' || squawk === '7700';
}

function project(entry, origin) {
  var lat = toNumber(entry.lat);
  var lon = toNumber(entry.lon);
  if (lat === null || lon === null) {
    return null;
  }

  // Equirectangular is exact enough over the couple of hundred kilometres a
  // ground station can actually see, and costs two trig calls instead of six.
  var north = (lat - origin.lat) * DEG_TO_RAD * EARTH_RADIUS_M;
  var east =
    (lon - origin.lon) * DEG_TO_RAD * EARTH_RADIUS_M * Math.cos(origin.lat * DEG_TO_RAD);
  var distance = Math.sqrt(east * east + north * north);
  var bearing = (Math.atan2(east, north) / DEG_TO_RAD + 360) % 360;

  return { east: east, north: north, distance: distance, bearing: bearing };
}

function selectAircraft(json, origin, settings, limit) {
  var maxRangeM = settings.maxRange > 0
    ? settings.maxRange * settingsModule.metresPerUnit(settings)
    : HARD_RANGE_CAP_M;
  if (maxRangeM > HARD_RANGE_CAP_M) {
    maxRangeM = HARD_RANGE_CAP_M;
  }

  var selected = [];
  json.aircraft.forEach(function (entry) {
    var position = project(entry, origin);
    if (!position || position.distance > maxRangeM) {
      return;
    }

    var age = toNumber(entry.seen_pos);
    if (age === null) {
      age = toNumber(entry.seen) || 0;
    }
    if (age > settings.staleAfterSec) {
      return;
    }

    var altitude = readAltitude(entry.alt_baro !== undefined ? entry.alt_baro : entry.alt_geom);
    if (settings.hideGround && altitude.onGround) {
      return;
    }
    if (settings.minAltitude > 0 && altitude.valid && !altitude.onGround &&
        altitude.feet < settings.minAltitude) {
      return;
    }

    selected.push({ entry: entry, position: position, altitude: altitude, age: age });
  });

  selected.sort(function (a, b) {
    return a.position.distance - b.position.distance;
  });

  return { visible: selected.slice(0, limit), total: selected.length };
}

// ---------------------------------------------------------------------------
// Packing
// ---------------------------------------------------------------------------

function clamp(value, low, high) {
  value = Math.round(value);
  if (isNaN(value)) {
    return 0;
  }
  return value < low ? low : (value > high ? high : value);
}

function pushU16(out, value) {
  value = value & 0xffff;
  out.push(value & 0xff, (value >> 8) & 0xff);
}

function pushI16(out, value) {
  pushU16(out, value < 0 ? value + 0x10000 : value);
}

function pushU32(out, value) {
  out.push(value & 0xff, (value >>> 8) & 0xff, (value >>> 16) & 0xff, (value >>> 24) & 0xff);
}

// Fixed-width, space padded, ASCII only. The watch trims the padding.
function pushPadded(out, text, length) {
  var value = String(text === undefined || text === null ? '' : text).toUpperCase();
  for (var i = 0; i < length; i++) {
    var code = i < value.length ? value.charCodeAt(i) : 32;
    out.push(code >= 32 && code < 127 ? code : 32);
  }
}

function packAircraft(item) {
  var entry = item.entry;
  var out = [];
  var flags = 0;

  var hex = String(entry.hex || '').replace(/^~/, '');
  pushU32(out, parseInt(hex, 16) || 0);

  pushI16(out, clamp(item.position.east / 10, -32768, 32767));
  pushI16(out, clamp(item.position.north / 10, -32768, 32767));

  if (item.altitude.onGround) {
    flags |= FLAG_ON_GROUND | FLAG_ALT_VALID;
    pushI16(out, 0);
  } else if (item.altitude.valid) {
    flags |= FLAG_ALT_VALID;
    pushI16(out, clamp(item.altitude.feet / 10, -32768, 32767));
  } else {
    pushI16(out, 0);
  }

  var speed = toNumber(entry.gs);
  if (speed !== null) {
    flags |= FLAG_SPEED_VALID;
  }
  pushI16(out, clamp(speed || 0, -32768, 32767));

  var track = toNumber(entry.track);
  if (track === null) {
    track = toNumber(entry.true_heading);
  }
  if (track === null) {
    track = toNumber(entry.mag_heading);
  }
  if (track !== null) {
    flags |= FLAG_TRACK_VALID;
  }
  pushU16(out, clamp(((track || 0) % 360 + 360) % 360, 0, 359));

  var vertRate = toNumber(entry.baro_rate);
  if (vertRate === null) {
    vertRate = toNumber(entry.geom_rate);
  }
  if (vertRate !== null) {
    flags |= FLAG_VERT_RATE_VALID;
  }
  pushI16(out, clamp(vertRate || 0, -32768, 32767));

  var squawk = parseInt(entry.squawk, 10);
  if (!isNaN(squawk)) {
    flags |= FLAG_SQUAWK_VALID;
  }
  pushU16(out, clamp(isNaN(squawk) ? 0 : squawk, 0, 7777));

  pushU16(out, clamp(item.position.distance / 10, 0, 65535));
  pushU16(out, clamp(item.position.bearing, 0, 359));
  pushU16(out, clamp(item.age * 10, 0, 65535));

  pushPadded(out, entry.flight, 8);
  pushPadded(out, entry.r, 8);
  pushPadded(out, entry.t, 5);

  if (isEmergency(entry)) {
    flags |= FLAG_EMERGENCY;
  }
  if (isRotorcraft(entry)) {
    flags |= FLAG_ROTORCRAFT;
  }
  out.push(flags & 0xff);
  pushU16(out, 0); // reserved, keeps the record 4-byte aligned

  return out;
}

function pack(items) {
  var bytes = [];
  items.forEach(function (item) {
    var record = packAircraft(item);
    if (record.length !== RECORD_SIZE) {
      throw new Error('record is ' + record.length + ' bytes, expected ' + RECORD_SIZE);
    }
    bytes = bytes.concat(record);
  });
  return bytes;
}

module.exports = {
  RECORD_SIZE: RECORD_SIZE,
  normaliseBase: normaliseBase,
  candidateUrls: candidateUrls,
  project: project,
  fetchAircraft: fetchAircraft,
  fetchReceiverPosition: fetchReceiverPosition,
  selectAircraft: selectAircraft,
  pack: pack
};
