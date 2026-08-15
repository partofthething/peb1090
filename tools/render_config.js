// Render the settings page to a file so it can be opened in the emulator:
//
//     node tools/render_config.js build/config-page.html
//     pebble emu-app-config --emulator emery --file build/config-page.html
//
// Phones get the same HTML as a data: URI, straight from src/pkjs/index.js.
// Browsers refuse top-level data: navigations, which is why the emulator needs
// a real file.

var fs = require('fs');
var path = require('path');

var configPage = require('../src/pkjs/config_page');
var settings = require('../src/pkjs/settings');

var output = process.argv[2] || 'build/config-page.html';
fs.mkdirSync(path.dirname(output), { recursive: true });
fs.writeFileSync(output, configPage.render(settings.DEFAULTS, settings.DEFAULTS));
console.log('wrote ' + output);
