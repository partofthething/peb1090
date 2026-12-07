# Peb1090

A live ADS-B radar for Pebble, fed by your own receiver.

Peb1090 draws a plan view centred on wherever you are, with the nearest aircraft
plotted where they actually are, coloured by altitude and labelled with their
flight numbers. The data comes from your own `readsb` or `tar1090` on your LAN,
so it works with no internet, no API key and no third-party service — and it
keeps working away from home as long as your phone can reach the LAN over a VPN.

Built for the **Pebble Time 2** (200×228, colour, touch), and it also builds and
runs on aplite, basalt, chalk, diorite, flint and gabbro.

## Setup

1. Install the app, then open its settings from the Pebble phone app.
2. Put your receiver's address in **Server URL**, e.g. `http://192.168.1.50:8080`.
   Leave **Data path** blank and the app will probe the usual locations
   (`/data/aircraft.json`, `/tar1090/data/aircraft.json`, `/skyaware/...` and a
   couple more) and remember whichever one answers.
3. Everything else has a sensible default. Statute miles, flight-number labels,
   a refresh every ten seconds, and aircraft on the ground hidden.

The phone does the fetching, so the watch never talks to your network directly.
When you are away from home, bring your phone onto the LAN with a VPN and the
app carries on as if you were at your desk.

## Where the map is centred

The app never makes you wait for a GPS fix. It draws immediately from the best
position it has and moves to the phone's own once that arrives:

1. **A live GPS fix**, once the phone has one.
2. **The fallback position** from the settings page, if you typed one in.
3. **The receiver's own position**, read from the `receiver.json` that sits next
   to `aircraft.json`. Most setups publish it; it is remembered after the first
   time, so on later launches the map is up before anything hits the network.

The bottom left of the screen says which of these you are looking at — nothing
for a real fix, `RX` for the receiver, `FIX` for a position you typed. The
marker in the middle says the same thing: a dot is you, a little aerial is the
receiver, a cross is a spot you typed in.

Wherever the map is centred, the receiver itself is marked with a grey aerial
once it is somewhere other than the middle. Everything on screen is only there
because that receiver heard it, so away from home it is worth seeing how far off
it is — aircraft near the edge of its range are a long way from you.

If your receiver publishes no position of its own, either type one into the
settings page or tap **Use my current location** there to fill it in from the
phone.

## Controls

| | Map | Detail / list |
|---|---|---|
| **Up** | Zoom in | Scroll up |
| **Down** | Zoom out | Scroll down |
| **Select** | Cycle the map orientation | Open the aircraft |
| **Back** | Leave the app | Back to the map |
| **Hold Up** | Recentre on yourself, refresh now | |
| **Hold Down** | Cycle the label field | |
| **Hold Select** | List of nearest flights | |

On a watch with a touchscreen, **tap an aircraft** for its details and **drag**
to scroll the map around. The nearest-flights list does the same job with
buttons alone, which is how you get at an aircraft on the models without touch.

**Select** cycles the map through three orientations, and the bottom right of
the screen says which one you are in:

- `NORTH UP` — north at the top, always. The default.
- `HDG 137` — the map turns with you, using the compass, so it lines up with
  what you are looking at.
- `LOCK 137` — frozen at the heading you were facing when you pressed. Once you
  have the map lined up, this stops it swinging about every time you move your
  arm, which on a wrist is most of the time.

In north-up and locked modes a short line from your position shows which way you
are actually facing — in locked mode that is the only sign of how far you have
turned since freezing the map. If the compass has nothing to give, the screen
says so (`CALIBRATING`, `NO COMPASS`) rather than quietly refusing to turn.

## Reading the map

Range rings are drawn at a round spacing that changes with zoom, each labelled
where it crosses the vertical below you, and the current spacing is shown in the
top right. The top left counts the aircraft on screen; the bottom left is how
stale the picture is.

Colour follows altitude, warm on the deck through to violet at the top of the
sky, roughly the way tar1090 does it. In light mode the ramp walks the same
hues, but through amber and olive rather than yellow and lime, so that every
band still reads against white. On the black and white watches altitude splits
the traffic into solid glyphs below the transition altitude and hollow ones
above it.

Helicopters are drawn as crossed rotor blades instead of an arrowhead, again
following tar1090, with a nose along their track: the crossed blades alone are
symmetric and say nothing about direction, so the nose is what shows which way
round they are going. They are picked out by ADS-B emitter category A7, falling
back to a list of common ICAO type designators for the ones that transmit no
category — which needs your receiver to have an aircraft database.

When two labels want the same space the closer aircraft keeps its name, and
labels near the right-hand edge flip to the left of their aircraft rather than
running off the screen.

## Settings

Everything except the theme, units and the default label lives on the phone; the
watch only needs enough to draw.

- **Server URL**, **Data path**, **Refresh** — where the data comes from and how often.
- **Theme** — dark, or light for reading the map in sunlight. Light keeps the
  same warm-to-cool altitude ramp but darkens it enough to hold up against
  white, and inverts the chrome. Changing it repaints the watch straight away.
- **Units** — statute miles, nautical miles or kilometres.
- **Default label** — flight number, altitude, ground speed, distance, type,
  registration, flight number and altitude, or nothing.
- **Show at most** — how many aircraft to send. The nearest always win.
- **Centre on** — follow the phone's GPS, or pin the map to the position below
  and ignore the GPS entirely.
- **Fallback latitude / longitude** — used until the phone has a fix, and always
  when centring on a fixed position. Leave blank to use the receiver's own.
- **Filters** — hide aircraft on the ground, maximum range, minimum altitude,
  and how old a position may be before it is dropped.

## Building

```sh
pebble build                        # all seven platforms
pebble install --emulator emery     # or your watch, over Bluetooth
node tools/selftest.js              # phone-side logic and the wire layout
```

## Development tools

`tools/` holds what you need to work on this without a receiver in the room.

```sh
# 25 synthetic aircraft, in the same shape readsb serves, plus a receiver.json.
# Pass --no-receiver-position to act like a receiver that publishes no position.
./tools/fake_feed.py --lat 47.6062 --lon -122.3321 --port 8080

# Point the emulator at it. The settings page is a data: URI and browsers
# refuse to open those at the top level, so poke the values in directly.
# --lat/--lon pin the map; --receiver-lat/--receiver-lon pre-fill the
# remembered receiver position instead, which is the boot-time fallback.
pebble kill
./tools/seed_emulator_settings.py --server http://localhost:8080 \
    --lat 47.6062 --lon -122.3321
pebble install --emulator emery

# Touch, which the pebble tool cannot do. Needs the emulator started with --vnc.
./tools/emu_touch.py tap 115 173
./tools/emu_touch.py drag 60 60 150 170

# The settings page as a file, to look at in a browser
node tools/render_config.js build/config-page.html
```

## What the detail view shows

Tapping an aircraft, or picking one out of the nearest-flights list, gives you
its model and operator, altitude and climb rate, the altitude dialled into its
autopilot, speed, track, range and bearing, registration, type, year built,
squawk, ICAO address, whether the position was broadcast or multilaterated, how
strongly you are hearing it, and how long ago.

The wordy fields are asked for one aircraft at a time, when you open it, rather
than being carried for everything on the map — they would not fit otherwise, and
a Pebble classic has 24K to play with.

## How it fits together

The phone does the arithmetic and the watch does the drawing.

`src/pkjs/` fetches `aircraft.json`, projects every aircraft into a local
east/north frame around you, sorts by distance, applies the filters and packs
the nearest few into one fixed-stride byte array. The watch receives that in a
single AppMessage and casts it straight onto an array of structs — it never
parses JSON, never does trigonometry on 60 aircraft, and never has to hold a
response in memory.

The record layout is defined once in `src/c/model.h` and mirrored in
`packAircraft()` in `src/pkjs/feed.js`. `tools/selftest.js` checks the two agree
field by field, because a mismatch there would corrupt every reading on the
wrist without anything obviously breaking.

The watch tells the phone how many records it can take, worked out from the
AppMessage inbox it actually got, so an aplite with a 24K heap and a Pebble Time
2 with 128K each ask for what they can hold.

```
src/c/model.h      wire format, settings, the one snapshot everything draws from
src/c/comm.c       AppMessage plumbing
src/c/radar_window.c   the map: projection, rings, glyphs, labels, touch, compass
src/c/detail_window.c  one aircraft, following it live by ICAO address
src/c/list_window.c    nearest flights, for picking without a touchscreen
src/c/units.c      distances, altitudes, callsign padding
src/c/palette.c    every colour the app draws with: altitude bands, light and
                   dark themes, and the black-and-white fallback
src/pkjs/index.js       polling, location, and talking to the watch
src/pkjs/feed.js        fetch, project, filter, pack
src/pkjs/origin.js      which position the map is centred on, and why
src/pkjs/settings.js    defaults, storage, type coercion
src/pkjs/config_page.js the settings page, generated and served as a data: URI
```

The settings page is hand-rolled rather than built on Clay, which ships no
binaries for flint or gabbro and so cannot be built for the two newest watches.

## Things worth knowing

- **iOS and plain HTTP.** The fetch runs inside the Pebble phone app, so whether
  a cleartext `http://` address to your LAN is allowed is that app's call, not
  this one's. If nothing ever arrives on iOS and the same URL works on Android,
  that is the first thing to suspect. Serving the feed over HTTPS sidesteps it.
- **Touch in the emulator.** QEMU only reports a touch position when the pointer
  moves while held, so a plain click registers at (0,0). `tools/emu_touch.py`
  nudges within the drag threshold to work around it; a real touchscreen has no
  such problem.
- **The compass in the emulator.** The emery QEMU machine has no magnetometer,
  so heading-up shows `NO COMPASS` there. It works on basalt, and the real
  Pebble Time 2 has the hardware.
- **Registration, model, operator and year built** only appear if your receiver
  serves an aircraft database, which puts `r`, `t`, `desc`, `ownOp` and `year`
  into `aircraft.json`. Without one the app falls back to the callsign and then
  the ICAO hex, and the detail view simply leaves those rows out.
- **No route information.** Origin and destination are not broadcast and are not
  in `aircraft.json`; tar1090 gets them by asking a third-party API over the
  internet. This app talks to nothing but your own receiver, so it has no
  routes to show.

## Store artwork

`store/` holds the app store assets, and `tools/make_assets.py` draws them.
Everything is composed on a small pixel grid and scaled up with nearest
neighbour, so it is genuinely pixel art rather than something smooth that has
been shrunk. Edit the script and re-run it rather than touching the PNGs.

```sh
./tools/make_assets.py
```

- `icon-small-48.png` — 48x48, drawn 1:1
- `icon-large-144.png` — 144x144, the same grid at 3x
- `banner-720x320.png` — drawn at 180x80, then 4x
