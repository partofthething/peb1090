// Settings live here on the phone, in localStorage. Only the two the watch
// needs for its own drawing (units and the default label) are forwarded to it.

var STORAGE_KEY = 'peb1090-settings';

var DEFAULTS = {
  serverUrl: '',
  dataPath: '', // blank means "probe the usual places"
  refreshSec: 10,
  maxAircraft: 30,
  units: 'mi', // 'nm' | 'mi' | 'km'
  labelMode: 'flight',
  theme: 'dark', // 'dark' | 'light'
  locationSource: 'gps', // 'gps' | 'fixed'
  fixedLat: '',
  fixedLon: '',
  hideGround: true,
  maxRange: 0, // in the selected unit, 0 = no limit
  minAltitude: 0, // feet
  staleAfterSec: 60 // drop aircraft whose position is older than this
};

// Keep these in step with DistanceUnits, LabelMode and Theme in src/c/model.h.
var UNIT_CODES = { nm: 0, mi: 1, km: 2 };
var METRES_PER_UNIT = { nm: 1852, mi: 1609.344, km: 1000 };
var LABEL_CODES = {
  none: 0,
  flight: 1,
  altitude: 2,
  speed: 3,
  distance: 4,
  type: 5,
  registration: 6,
  flightalt: 7
};
var THEME_CODES = { dark: 0, light: 1 };

function load() {
  var stored = {};
  try {
    stored = JSON.parse(localStorage.getItem(STORAGE_KEY)) || {};
  } catch (e) {
    console.log('peb1090: could not read settings, using defaults: ' + e);
  }

  var settings = {};
  Object.keys(DEFAULTS).forEach(function (key) {
    settings[key] = stored[key] === undefined ? DEFAULTS[key] : stored[key];
  });
  return settings;
}

function save(settings) {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(settings));
}

// Coerce whatever the config page posted back into the right types, so a
// hand-edited or partial response can never poison the running config.
function merge(current, incoming) {
  var merged = {};
  Object.keys(DEFAULTS).forEach(function (key) {
    var value = incoming[key];
    if (value === undefined) {
      merged[key] = current[key];
      return;
    }
    if (typeof DEFAULTS[key] === 'number') {
      var number = parseFloat(value);
      merged[key] = isNaN(number) ? current[key] : number;
    } else if (typeof DEFAULTS[key] === 'boolean') {
      merged[key] = value === true || value === 'true' || value === 1 || value === '1';
    } else {
      merged[key] = String(value).trim();
    }
  });
  return merged;
}

function unitCode(settings) {
  var code = UNIT_CODES[settings.units];
  return code === undefined ? UNIT_CODES.mi : code;
}

function labelCode(settings) {
  var code = LABEL_CODES[settings.labelMode];
  return code === undefined ? LABEL_CODES.flight : code;
}

function themeCode(settings) {
  var code = THEME_CODES[settings.theme];
  return code === undefined ? THEME_CODES.dark : code;
}

function metresPerUnit(settings) {
  return METRES_PER_UNIT[settings.units] || METRES_PER_UNIT.mi;
}

module.exports = {
  DEFAULTS: DEFAULTS,
  load: load,
  save: save,
  merge: merge,
  unitCode: unitCode,
  labelCode: labelCode,
  themeCode: themeCode,
  metresPerUnit: metresPerUnit
};
