// Phone side of Peb1090. Holds the settings, knows where we are, polls the
// receiver and ships a packed snapshot of the nearest traffic to the watch.

var settingsModule = require('./settings');
var configPage = require('./config_page');
var feed = require('./feed');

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
var REQ_HELLO = 1;
var REQ_REFRESH = 2;

var state = {
  settings: settingsModule.DEFAULTS,
  position: null,
  locating: true,
  maxRecords: 30,
  timer: null,
  watchId: null,
  fetching: false,
  fetchStartedAt: 0,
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
    LabelMode: settingsModule.labelCode(state.settings)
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

function sendAircraft(bytes, count, total, dataAge) {
  state.lastStatus = STATUS.ok + '|';
  send({
    MsgType: MSG_AIRCRAFT,
    Payload: bytes,
    Count: count,
    TotalSeen: Math.min(total, 65535),
    DataAgeS: Math.min(Math.round(dataAge), 65535)
  }, 'aircraft');
}

// ---------------------------------------------------------------------------
// Where we are
// ---------------------------------------------------------------------------

function origin() {
  if (state.settings.locationSource === 'fixed') {
    var lat = parseFloat(state.settings.fixedLat);
    var lon = parseFloat(state.settings.fixedLon);
    if (isFinite(lat) && isFinite(lon)) {
      return { lat: lat, lon: lon };
    }
    return null;
  }
  return state.position;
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
  state.watchId = navigator.geolocation.watchPosition(
    function (fix) {
      state.position = { lat: fix.coords.latitude, lon: fix.coords.longitude };
      state.locating = false;
    },
    function (error) {
      console.log('peb1090: location error ' + error.code + ' ' + error.message);
      state.locating = false;
    },
    // Aircraft are miles away, so a coarse fix is plenty and much cheaper.
    { enableHighAccuracy: false, maximumAge: 60000, timeout: 30000 }
  );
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
    sendStatus(state.locating ? STATUS.locating : STATUS.noLocation, '');
    return;
  }

  state.fetching = true;
  state.fetchStartedAt = Date.now();
  feed.fetchAircraft(state.settings, function (json) {
    state.fetching = false;
    var limit = Math.min(state.settings.maxAircraft, state.maxRecords);
    var result = feed.selectAircraft(json, here, state.settings, limit);
    var age = json.now ? Math.max(0, Date.now() / 1000 - json.now) : 0;
    sendAircraft(feed.pack(result.visible), result.visible.length, result.total, age);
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
  if (payload.MaxRecords) {
    state.maxRecords = payload.MaxRecords;
  }
  if (payload.ReqType === REQ_HELLO) {
    sendConfig();
  }
  if (payload.ReqType === REQ_HELLO || payload.ReqType === REQ_REFRESH) {
    poll();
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
  sendConfig();
  startLocation();
  restartPolling();
});
