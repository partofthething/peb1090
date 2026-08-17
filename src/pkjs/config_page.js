// The settings page, generated here and handed to the phone as a data: URI.
//
// Rolling this by hand rather than pulling in Clay keeps the app buildable for
// every platform the SDK supports (Clay ships no binaries for flint or gabbro)
// and keeps the page in the same language as the rest of the phone side.

var SELECTS = {
  refreshSec: [
    [5, 'Every 5 seconds'],
    [10, 'Every 10 seconds'],
    [15, 'Every 15 seconds'],
    [30, 'Every 30 seconds'],
    [60, 'Every minute']
  ],
  maxAircraft: [
    [10, '10 aircraft'],
    [20, '20 aircraft'],
    [30, '30 aircraft'],
    [40, '40 aircraft'],
    [60, '60 aircraft']
  ],
  units: [
    ['mi', 'Statute miles'],
    ['nm', 'Nautical miles'],
    ['km', 'Kilometres']
  ],
  labelMode: [
    ['flight', 'Flight number'],
    ['flightalt', 'Flight number + altitude'],
    ['altitude', 'Altitude'],
    ['speed', 'Ground speed'],
    ['distance', 'Distance'],
    ['type', 'Aircraft type'],
    ['registration', 'Registration'],
    ['none', 'No label']
  ],
  locationSource: [
    ['gps', 'Phone GPS, when it has one'],
    ['fixed', 'Always the position below']
  ],
  theme: [
    ['dark', 'Dark - light on black'],
    ['light', 'Light - dark on white']
  ]
};

function escapeHtml(text) {
  return String(text)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function options(name, current) {
  return SELECTS[name]
    .map(function (option) {
      var selected = String(option[0]) === String(current) ? ' selected' : '';
      return '<option value="' + escapeHtml(option[0]) + '"' + selected + '>' +
        escapeHtml(option[1]) + '</option>';
    })
    .join('');
}

function select(name, label, current, hint) {
  return field(label, '<select id="' + name + '">' + options(name, current) + '</select>', hint);
}

function text(name, label, current, placeholder, hint, type) {
  return field(
    label,
    '<input id="' + name + '" type="' + (type || 'text') + '" value="' +
      escapeHtml(current) + '" placeholder="' + escapeHtml(placeholder || '') +
      '" autocapitalize="off" autocorrect="off" spellcheck="false">',
    hint
  );
}

function toggle(name, label, current, hint) {
  return field(
    label,
    '<input id="' + name + '" type="checkbox"' + (current ? ' checked' : '') + '>',
    hint,
    'row-toggle'
  );
}

function field(label, control, hint, extraClass) {
  return '<div class="field ' + (extraClass || '') + '">' +
    '<label>' + escapeHtml(label) + '</label>' + control +
    (hint ? '<p class="hint">' + escapeHtml(hint) + '</p>' : '') +
    '</div>';
}

function section(title, body) {
  return '<section><h2>' + escapeHtml(title) + '</h2>' + body + '</section>';
}

var STYLE = [
  '*{box-sizing:border-box}',
  'body{margin:0;padding:0 0 96px;background:#101418;color:#e8edf2;',
  'font:16px/1.4 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif}',
  'header{padding:26px 20px 18px;background:#171d24;border-bottom:1px solid #232c36}',
  'header h1{margin:0;font-size:22px;letter-spacing:.02em}',
  'header p{margin:6px 0 0;color:#8b97a5;font-size:13px}',
  'section{padding:8px 20px 18px}',
  'section h2{margin:22px 0 10px;font-size:12px;letter-spacing:.12em;',
  'text-transform:uppercase;color:#6ea8d8}',
  '.field{margin:0 0 16px}',
  '.field label{display:block;margin:0 0 6px;font-size:14px;color:#c3cdd8}',
  'input[type=text],input[type=number],input[type=url],select{width:100%;padding:11px 12px;',
  'font-size:16px;color:#e8edf2;background:#1b222a;border:1px solid #2c3742;border-radius:8px;',
  'appearance:none;-webkit-appearance:none}',
  'input:focus,select:focus{outline:none;border-color:#6ea8d8}',
  '.row-toggle{display:flex;align-items:center;flex-wrap:wrap}',
  '.row-toggle label{flex:1;margin:0}',
  '.row-toggle input{width:22px;height:22px;accent-color:#6ea8d8}',
  '.row-toggle .hint{flex-basis:100%}',
  '.hint{margin:6px 0 0;font-size:12px;color:#7c8794}',
  '.actions{position:fixed;left:0;right:0;bottom:0;padding:14px 20px;background:#171d24;',
  'border-top:1px solid #232c36;display:flex;gap:12px}',
  '.actions button{flex:1;padding:14px;font-size:16px;font-weight:600;border:0;',
  'border-radius:9px}',
  '#save{background:#2f7fc4;color:#fff}',
  '#reset{background:#252d36;color:#c3cdd8;flex:0 0 40%}',
  'button.inline{width:100%;padding:11px 12px;font-size:15px;color:#9ec8ea;',
  'background:#1b222a;border:1px solid #2c3742;border-radius:8px}',
  'button.inline:disabled{color:#7c8794}'
].join('');

function render(settings, defaults) {
  var body =
    '<header><h1>Peb1090</h1>' +
    '<p>ADS-B traffic from your own receiver.</p></header>' +
    section('Receiver',
      text('serverUrl', 'Server URL', settings.serverUrl, 'http://192.168.1.50:8080',
        'The readsb or tar1090 host on your LAN. Reachable over VPN when you are away.') +
      text('dataPath', 'Data path', settings.dataPath, 'auto-detect',
        'Leave blank to probe /data/aircraft.json, /tar1090/data/aircraft.json and friends.') +
      select('refreshSec', 'Refresh', settings.refreshSec)) +
    section('Map',
      select('theme', 'Theme', settings.theme,
        'Light is easier to read in bright sunlight.') +
      select('units', 'Units', settings.units) +
      select('labelMode', 'Default label', settings.labelMode,
        'Hold DOWN on the watch to cycle this without coming back here.') +
      select('maxAircraft', 'Show at most', settings.maxAircraft,
        'The nearest aircraft are always the ones kept.')) +
    section('Position',
      select('locationSource', 'Centre on', settings.locationSource,
        'The map draws straight away from a fallback position and moves to the ' +
        'phone\'s own once it has a fix, rather than waiting on the GPS.') +
      text('fixedLat', 'Fallback latitude', settings.fixedLat, '47.6062', null, 'text') +
      text('fixedLon', 'Fallback longitude', settings.fixedLon, '-122.3321',
        'Leave both blank and the receiver\'s own position is used, if it ' +
        'publishes one in receiver.json.', 'text') +
      '<div class="field"><button type="button" class="inline" id="useHere">' +
      'Use my current location</button></div>') +
    section('Filters',
      toggle('hideGround', 'Hide aircraft on the ground', settings.hideGround) +
      text('maxRange', 'Maximum range', settings.maxRange, '0', '0 for no limit.', 'number') +
      text('minAltitude', 'Minimum altitude (ft)', settings.minAltitude, '0',
        '0 to show everything.', 'number') +
      text('staleAfterSec', 'Drop positions older than (s)', settings.staleAfterSec, '60',
        null, 'number')) +
    '<div class="actions"><button id="reset">Reset</button>' +
    '<button id="save">Save</button></div>';

  var script = [
    'var DEFAULTS=' + json(defaults) + ';',
    'function ret(){',
    '  var m=/[?&]return_to=([^&]+)/.exec(location.href);',
    '  return m?decodeURIComponent(m[1]):"pebblejs://close#";',
    '}',
    'function set(k,v){',
    '  var el=document.getElementById(k); if(!el)return;',
    '  if(el.type==="checkbox"){el.checked=!!v;}else{el.value=v;}',
    '}',
    'function collect(){',
    '  var out={};',
    '  Object.keys(DEFAULTS).forEach(function(k){',
    '    var el=document.getElementById(k); if(!el)return;',
    '    out[k]=el.type==="checkbox"?el.checked:el.value;',
    '  });',
    '  return out;',
    '}',
    'document.getElementById("useHere").addEventListener("click",function(){',
    '  var b=this;',
    '  if(!navigator.geolocation){b.textContent="Location unavailable here";return;}',
    '  b.disabled=true; b.textContent="Locating...";',
    '  navigator.geolocation.getCurrentPosition(function(p){',
    '    set("fixedLat",p.coords.latitude.toFixed(5));',
    '    set("fixedLon",p.coords.longitude.toFixed(5));',
    '    b.disabled=false; b.textContent="Use my current location";',
    '  },function(){',
    '    b.disabled=false; b.textContent="Could not get a location";',
    '  },{enableHighAccuracy:false,timeout:15000,maximumAge:60000});',
    '});',
    'document.getElementById("reset").addEventListener("click",function(){',
    '  Object.keys(DEFAULTS).forEach(function(k){set(k,DEFAULTS[k]);});',
    '});',
    'document.getElementById("save").addEventListener("click",function(){',
    '  location.href=ret()+encodeURIComponent(JSON.stringify(collect()));',
    '});'
  ].join('\n');

  // The emulator appends "?return_to=..." straight onto the data URI, which
  // lands after the closing tag. The trailing comment swallows it so it never
  // shows up as text at the bottom of the page.
  return '<!DOCTYPE html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>Peb1090 Settings</title><style>' + STYLE + '</style></head><body>' +
    body + '<script>' + script + '</script></body></html><!--';
}

// Inline JSON that cannot terminate the enclosing <script> block.
function json(value) {
  return JSON.stringify(value).replace(/</g, '\\u003c');
}

module.exports = { render: render };
