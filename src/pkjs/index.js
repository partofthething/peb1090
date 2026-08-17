// Phone side of Peb1090. Holds the settings, knows where we are, polls the
// receiver and ships a packed snapshot of the nearest traffic to the watch.

var settingsModule = require('./settings');
var configPage = require('./config_page');
var feed = require('./feed');
var originModule = require('./origin');

// Mirrors FeedStatus in src/c/model.h.
var STATUS = {
  ok: 0,
  noServer: 1,
  locating: 2,
  noLocation: 3,
  network: 4,
  badData: 5,
  fetching: 6
};
var MSG_AIRCRAFT = 1;
var MSG_CONFIG = 2;
var MSG_STATUS = 3;
var MSG_DETAIL = 4;
var REQ_HELLO = 1;
var REQ_REFRESH = 2;
var REQ_DETAIL = 3;

// Mirrors AircraftSource in src/c/model.h.
var SOURCE = { unknown: 0, adsb: 1, mlat: 2, tisb: 3, other: 4 };

var state = {
  settings: settingsModule.DEFAULTS,
  position: null,
  receiver: null,
  receiverPending: false,
  receiverChecked: false,
  locating: true,
  locatingSince: 0,
  // Deliberately small until the watch says what its AppMessage inbox can
  // actually hold. Guessing high risks a first message too big to be delivered
  // at all, which on the tighter watches means nothing ever appears.
  maxRecords: 12,
  timer: null,
  watchId: null,
  fetching: false,
  fetchStartedAt: 0,
  entries: {},
  lastStatus: null
};

// ---------------------------------------------------------------------------
// Talking to the watch
// ---------------------------------------------------------------------------

function send(message, description) {
  Pebble.sendAppMessage(message, null, function (error) {
    console.log('peb1090: failed to send ' + description + ': ' + JSON.stringify(error));
  });
}

// Sent only when the settings page changes something or the watch asks. The
// watch persists these and can override the label mode locally, so re-sending
// them with every snapshot would undo the user's choice a few seconds later.
function sendConfig() {
  send({
    MsgType: MSG_CONFIG,
    Units: settingsModule.unitCode(state.settings),
    LabelMode: settingsModule.labelCode(state.settings),
    Theme: settingsModule.themeCode(state.settings)
  }, 'config');
}

function sendStatus(status, detail) {
  // Status is chatty by nature; only bother the watch when it actually changes.
  var signature = status + '|' + (detail || '');
  if (signature === state.lastStatus) {
    return;
  }
  state.lastStatus = signature;
  send({
    MsgType: MSG_STATUS,
    Status: status,
    StatusText: detail || ''
  }, 'status');
}

function sourceCode(entry) {
  var type = String(entry.type || '');
  if (type.indexOf('mlat') === 0) {
    return SOURCE.mlat;
  }
  if (type.indexOf('tisb') === 0) {
    return SOURCE.tisb;
  }
  if (type.indexOf('adsb') === 0 || type.indexOf('adsr') === 0) {
    return SOURCE.adsb;
  }
  return type ? SOURCE.other : SOURCE.unknown;
}

// Everything about one aircraft that is too wordy to carry for all of them.
// Only ever sent in answer to the watch opening a detail view.
function sendDetail(icao) {
  var entry = state.entries[icao];
  if (!entry) {
    return;
  }

  var message = {
    MsgType: MSG_DETAIL,
    Icao: icao,
    Desc: String(entry.desc || '').slice(0, 29),
    Operator: String(entry.ownOp || '').slice(0, 29),
    Year: parseInt(entry.year, 10) || 0,
    Source: sourceCode(entry)
  };

  // The autopilot's target altitude, rounded to something a person would say.
  var selected = entry.nav_altitude_mcp;
  if (selected === undefined) {
    selected = entry.nav_altitude_fms;
  }
  if (typeof selected === 'number' && isFinite(selected)) {
    message.SelAltitude = Math.round(selected / 100) * 10;
  }

  if (typeof entry.rssi === 'number' && isFinite(entry.rssi)) {
    message.Rssi = Math.max(-128, Math.min(127, Math.round(entry.rssi)));
  }

  send(message, 'detail');
}

// Where the receiver sits relative to the centre of the map, in the same
// decametre frame as the aircraft. Everything on screen is only there because
// that receiver heard it, so it is worth marking once the map is centred on you
// instead of on it.
function receiverOffset(here) {
  if (!state.receiver) {
    return null;
  }
  var offset = feed.project(state.receiver, here);
  if (!offset) {
    return null;
  }
  return {
    east: Math.max(-32768, Math.min(32767, Math.round(offset.east / 10))),
    north: Math.max(-32768, Math.min(32767, Math.round(offset.north / 10)))
  };
}

function sendAircraft(bytes, count, total, dataAge, here) {
  state.lastStatus = STATUS.ok + '|';
  var message = {
    MsgType: MSG_AIRCRAFT,
    Payload: bytes,
    Count: count,
    TotalSeen: Math.min(total, 65535),
    DataAgeS: Math.min(Math.round(dataAge), 65535),
    OriginKind: here.kind
  };

  var offset = receiverOffset(here);
  if (offset) {
    message.RxEast = offset.east;
    message.RxNorth = offset.north;
  }

  send(message, 'aircraft');
}

// ---------------------------------------------------------------------------
// Where we are
// ---------------------------------------------------------------------------

function origin() {
  return originModule.chooseOrigin(state.settings, state.position, state.receiver);
}

// Roughly 200 m, past which it is worth redrawing rather than waiting for the
// next scheduled poll.
var SIGNIFICANT_MOVE_DEG = 0.002;

// How long "Finding you..." stays honest before it becomes "No location".
var LOCATING_PATIENCE_MS = 45000;

function movedSignificantly(before, after) {
  return !before || Math.abs(before.lat - after.lat) > SIGNIFICANT_MOVE_DEG ||
    Math.abs(before.lon - after.lon) > SIGNIFICANT_MOVE_DEG;
}

function startLocation() {
  if (state.watchId !== null) {
    navigator.geolocation.clearWatch(state.watchId);
    state.watchId = null;
  }
  if (state.settings.locationSource === 'fixed') {
    return;
  }

  state.locating = state.position === null;
  state.locatingSince = Date.now();
  state.watchId = navigator.geolocation.watchPosition(
    function (fix) {
      var previous = state.position;
      state.position = { lat: fix.coords.latitude, lon: fix.coords.longitude };
      state.locating = false;
      // The first fix replaces a receiver-centred map, so redraw at once
      // instead of leaving the wrong centre up until the next poll.
      if (movedSignificantly(previous, state.position)) {
        poll();
      }
    },
    function (error) {
      console.log('peb1090: location error ' + error.code + ' ' + error.message);
      state.locating = false;
    },
    // Aircraft are miles away, so a coarse fix is plenty and much cheaper.
    { enableHighAccuracy: false, maximumAge: 60000, timeout: 30000 }
  );
}

// Ask the receiver where it is, then retry whatever was waiting on it. Stops
// asking once the receiver has actually answered - a receiver that publishes no
// position never will, and probing every candidate URL on every poll is waste -
// but a failure to reach it is not an answer, so that one gets tried again.
function learnReceiverPosition(andThen) {
  if (state.receiverPending || state.receiverChecked) {
    return;
  }
  state.receiverPending = true;
  feed.fetchReceiverPosition(state.settings, function (position, settled) {
    state.receiverPending = false;
    state.receiverChecked = settled;
    state.receiver = position;
    if (position) {
      andThen();
    } else if (settled) {
      console.log('peb1090: the receiver publishes no position of its own');
    } else {
      console.log('peb1090: could not reach the receiver, will try again');
    }
  });
}

// ---------------------------------------------------------------------------
// Polling
// ---------------------------------------------------------------------------

// Longest a fetch may claim to be in flight before we give up on it and let the
// next poll through. Six candidate URLs at an eight second timeout each is the
// worst honest case; past that something has gone wrong and refusing to poll
// again would leave the watch showing a frozen picture forever.
var FETCH_WATCHDOG_MS = 60000;

function poll() {
  if (state.fetching) {
    if (Date.now() - state.fetchStartedAt < FETCH_WATCHDOG_MS) {
      return;
    }
    console.log('peb1090: previous fetch never finished, starting another');
    state.fetching = false;
  }

  if (!feed.normaliseBase(state.settings.serverUrl)) {
    sendStatus(STATUS.noServer, '');
    return;
  }

  var here = origin();
  if (!here) {
    // Nothing to centre on yet. Go and ask the receiver where it is, and draw
    // from there as soon as it answers rather than sitting on the GPS.
    // "Finding you..." stops being true after a while: some hosts never call
    // the geolocation callbacks back at all, and a screen that says it is still
    // looking forever tells the user nothing they can act on.
    var stillLooking = state.locating &&
      (Date.now() - state.locatingSince) < LOCATING_PATIENCE_MS;
    sendStatus(stillLooking ? STATUS.locating : STATUS.noLocation, '');
    learnReceiverPosition(poll);
    return;
  }

  state.fetching = true;
  state.fetchStartedAt = Date.now();
  feed.fetchAircraft(state.settings, function (json) {
    state.fetching = false;
    var limit = Math.min(state.settings.maxAircraft, state.maxRecords);
    var result = feed.selectAircraft(json, here, state.settings, limit);
    var age = json.now ? Math.max(0, Date.now() / 1000 - json.now) : 0;

    // Keep the raw entries for the aircraft the watch can actually select, so a
    // detail request can be answered without going back to the server.
    state.entries = {};
    result.visible.forEach(function (item) {
      var hex = String(item.entry.hex || '').replace(/^~/, '');
      var icao = parseInt(hex, 16);
      if (icao) {
        state.entries[icao] = item.entry;
      }
    });

    sendAircraft(feed.pack(result.visible), result.visible.length, result.total, age, here);
  }, function (reason, kind) {
    state.fetching = false;
    if (kind === 'noServer') {
      sendStatus(STATUS.noServer, '');
    } else {
      sendStatus(STATUS.network, String(reason).slice(0, 40));
    }
  });
}

function restartPolling() {
  if (state.timer !== null) {
    clearInterval(state.timer);
  }
  var interval = Math.max(5, state.settings.refreshSec) * 1000;
  state.timer = setInterval(poll, interval);

  // Asked for up front rather than only when there is no fix to fall back on:
  // the receiver's position is also what puts its marker on the map, and that
  // is wanted most when the GPS is working and the centre is you.
  learnReceiverPosition(poll);
  poll();
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

Pebble.addEventListener('ready', function () {
  state.settings = settingsModule.load();
  sendConfig();
  sendStatus(STATUS.fetching, '');
  startLocation();
  restartPolling();
});

Pebble.addEventListener('appmessage', function (event) {
  var payload = event.payload || {};
  if (typeof payload.MaxRecords === 'number' && payload.MaxRecords > 0) {
    state.maxRecords = payload.MaxRecords;
  }
  if (payload.ReqType === REQ_HELLO) {
    sendConfig();
  }
  if (payload.ReqType === REQ_HELLO || payload.ReqType === REQ_REFRESH) {
    poll();
  }
  if (payload.ReqType === REQ_DETAIL && payload.Icao) {
    sendDetail(payload.Icao);
  }
});

Pebble.addEventListener('showConfiguration', function () {
  var html = configPage.render(state.settings, settingsModule.DEFAULTS);
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(html));
});

Pebble.addEventListener('webviewclosed', function (event) {
  if (!event || !event.response) {
    return;
  }

  var incoming;
  try {
    incoming = JSON.parse(decodeURIComponent(event.response));
  } catch (e) {
    try {
      incoming = JSON.parse(event.response);
    } catch (e2) {
      console.log('peb1090: could not parse config response: ' + e2);
      return;
    }
  }

  state.settings = settingsModule.merge(state.settings, incoming);
  settingsModule.save(state.settings);
  state.lastStatus = null;
  // A new server URL means a different receiver, somewhere else.
  state.receiver = null;
  state.receiverChecked = false;
  sendConfig();
  startLocation();
  restartPolling();
});
