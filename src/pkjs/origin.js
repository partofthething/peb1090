// Deciding what the middle of the map is.
//
// A GPS fix is the right answer, but it can take half a minute to arrive and
// the app should not sit on a "Finding you..." screen until it does. So there
// is a fallback chain, and whatever it picks is labelled, because a map centred
// somewhere other than you is only useful if it says so.

// Keep in step with OriginKind in src/c/model.h.
var ORIGIN_GPS = 0;
var ORIGIN_FIXED = 1;
var ORIGIN_RECEIVER = 2;

function usable(lat, lon) {
  return typeof lat === 'number' && typeof lon === 'number' &&
    isFinite(lat) && isFinite(lon) &&
    lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180;
}

// The position typed into the settings page, if it is a position at all.
function configuredPosition(settings) {
  var lat = parseFloat(settings.fixedLat);
  var lon = parseFloat(settings.fixedLon);
  return usable(lat, lon) ? { lat: lat, lon: lon } : null;
}

function at(position, kind) {
  return { lat: position.lat, lon: position.lon, kind: kind };
}

/**
 * @param {Object} settings   the user's settings
 * @param {Object|null} fix   the phone's current GPS position, if it has one
 * @param {Object|null} receiver  the receiver's own position, if it publishes one
 * @returns {Object|null} {lat, lon, kind}, or null when there is nothing to go on
 */
function chooseOrigin(settings, fix, receiver) {
  var configured = configuredPosition(settings);

  // Asking for a fixed centre means exactly that, with no falling back to a
  // GPS the user has deliberately opted out of.
  if (settings.locationSource === 'fixed') {
    return configured ? at(configured, ORIGIN_FIXED) : null;
  }

  if (fix && usable(fix.lat, fix.lon)) {
    return at(fix, ORIGIN_GPS);
  }
  // Until the fix lands: what the user typed, else where the receiver says it
  // is. Either beats showing an empty screen.
  if (configured) {
    return at(configured, ORIGIN_FIXED);
  }
  if (receiver && usable(receiver.lat, receiver.lon)) {
    return at(receiver, ORIGIN_RECEIVER);
  }
  return null;
}

module.exports = {
  ORIGIN_GPS: ORIGIN_GPS,
  ORIGIN_FIXED: ORIGIN_FIXED,
  ORIGIN_RECEIVER: ORIGIN_RECEIVER,
  chooseOrigin: chooseOrigin,
  configuredPosition: configuredPosition
};
