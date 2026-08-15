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
var REQ_HELLO = 1;
var REQ_REFRESH = 2;

var state = {
  settings: settingsModule.DEFAULTS,
  position: null,
  receiver: null,
  receiverPending: false,
  receiverChecked: false,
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

function sendAircraft(bytes, count, total, dataAge, originKind) {
  state.lastStatus = STATUS.ok + '|';
  send({
    MsgType: MSG_AIRCRAFT,
    Payload: bytes,
    Count: count,
    TotalSeen: Math.min(total, 65535),
    DataAgeS: Math.min(Math.round(dataAge), 65535),
    OriginKind: originKind
  }, 'aircraft');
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

// Ask the receiver where it is, then retry whatever was waiting on it. Asked at
// most once per session: a receiver that publishes no position never will, and
// probing every candidate URL on every poll would be pure waste.
function learnReceiverPosition(andThen) {
  if (state.receiverPending || state.receiverChecked) {
    return;
  }
  state.receiverPending = true;
  feed.fetchReceiverPosition(state.settings, function (position) {
    state.receiverPending = false;
    state.receiverChecked = true;
    state.receiver = position;
    if (position) {
      andThen();
    } else {
      console.log('peb1090: the receiver publishes no position of its own');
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
    sendStatus(state.locating ? STATUS.locating : STATUS.noLocation, '');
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
    sendAircraft(feed.pack(result.visible), result.visible.length, result.total, age, here.kind);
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
  // A new server URL means a different receiver, somewhere else.
  state.receiver = null;
  state.receiverChecked = false;
  sendConfig();
  startLocation();
  restartPolling();
});
