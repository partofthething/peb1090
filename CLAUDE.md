---
alwaysApply: true
---

## Project Overview

Peb1090 is a live ADS-B radar for Pebble, fed by the user's own readsb / tar1090
receiver over their LAN. The phone fetches and projects; the watch draws.

See README.md for the architecture, the controls and the development tools.

The primary target is **emery** (Pebble Time 2): 200x228, colour, touch, compass.

## Supported Platforms

The app targets every model the SDK supports:
- aplite (Pebble classic) - 144x168 b&w, only 24K of app RAM
- basalt (Pebble Time) - 144x168 colour
- chalk (Pebble Time Round) - 180x180 colour, round
- diorite (Pebble 2) - 144x168 b&w, no compass
- emery (Pebble Time 2) - 200x228 colour, touch, compass
- flint (Pebble 2 Duo) - 144x168 b&w
- gabbro (Pebble Round 2) - 260x260 colour, round, touch

## Commands

```bash
# Build the app for all platforms
pebble build

# Clean build artifacts
pebble clean

# Install the app on specific emulator
pebble install --emulator basalt

# Screenshot the running emulator
pebble screenshot --scale 6 --no-open screenshot.png
```

If you need more information on the `pebble` command or a sub-command, append `--help`.

### Headless Environments

If you're running in an environment without a window server (e.g., headless Linux, Docker, CI), you must add `--vnc` to **all commands that interact with the emulator**. This includes app installs, screenshots, button presses, and any `emu-*` commands:

```bash
pebble install --emulator basalt --vnc
pebble screenshot --vnc --scale 6 --no-open screenshot.png
pebble emu-button --emulator basalt --vnc click select
```

The `--vnc` flag enables a VNC-based display backend that doesn't require X11.

## Project Structure

```
src/c/           - C source for the watchapp
src/pkjs/        - PebbleKit JS: fetching, projection, settings
tools/           - fake feed, emulator seeding, touch injection, self test
```

## SDK gotchas hit while building this

- There is **no `vsnprintf`**. `pebble_warn_unsupported_functions.h` turns it
  into a failing `_Static_assert`. Format into a scratch buffer with `snprintf`
  at the call site instead of writing variadic helpers.
- There is **no `CLAMP`** macro. `ARRAY_LENGTH`, `PBL_IF_COLOR_ELSE` and
  `PBL_IF_ROUND_ELSE` do exist; `PBL_IF_TOUCH_ELSE` does not, so guard touch
  code with `#if defined(PBL_TOUCH)`.
- Platform capability defines (`PBL_COLOR`, `PBL_ROUND`, `PBL_TOUCH`,
  `PBL_COMPASS`, `PBL_DISPLAY_WIDTH`...) come from the build system, not the
  headers. The authoritative table is `pebble_sdk_platform.py` in the SDK.
- `CompassHeadingData.magnetic_heading` grows **counter-clockwise**. Clockwise
  heading is `TRIG_MAX_ANGLE - magnetic_heading`.
- `pebble emu-compass --heading N` writes N straight into `magnetic_heading`,
  so the emulator's flag is effectively counter-clockwise too.
- Clay ships no binaries for flint or gabbro, so a project depending on it
  cannot build for those platforms. This app generates its own settings page.

## Verifying changes

`pebble logs` produced nothing in this environment; use screenshots, or put a
value in the HUD temporarily, to see what the watch thinks is going on.

`pebble emu-button click <btn> --duration N` does not reliably produce a long
press. Use `push` / `release` with a sleep in between.

Run `node tools/selftest.js` after touching anything in `src/pkjs/` or the
record layout in `src/c/model.h` — the two have to agree byte for byte.

## SDK Documentation

The full Pebble SDK documentation is available at https://developer.repebble.com.

An index of every page is at https://developer.repebble.com/llms.txt. Use it to discover what's available. Every page also has a Markdown version: append `.md` to any documentation URL to fetch plain Markdown instead of HTML (e.g. `https://developer.repebble.com/guides/events-and-services/buttons.md`). Prefer the `.md` form when reading docs.

Main Categories:
- Tutorials - Step-by-step learning (C watchface tutorial in 5 parts, advanced topics)
- Developer Guides - Comprehensive reference organized by topic

Key Sections:
- App Resources - Images, fonts, vector graphics, 256 resource limit
- User Interfaces - Layer hierarchy, TextLayer, MenuLayer, round vs rectangular displays
- Events & Services - Buttons, accelerometer, compass, health data, background workers
- Communication - Bluetooth AppMessage, PebbleKit JS/Android/iOS integration
- Graphics & Animations - Drawing APIs, property animations, vector graphics
- Debugging - App logs, GDB, common errors and solutions
- Best Practices - Multi-platform support, battery conservation, modular architecture
- Design & Interaction - Glance-first design, one-click actions, platform guidelines
- App Store Publishing - Submission requirements, assets, analytics

Key Entry Points:
- https://developer.repebble.com/tutorials/watchface-tutorial/part1 - C development start
- https://developer.repebble.com/guides/events-and-services/buttons - Button handling
- https://developer.repebble.com/guides/user-interfaces/layers - UI foundations

## Development Best Practices

- Whenever making changes, run `pebble screenshot --scale 6` and view the screenshot to make sure it's what the user requested. If not, make more changes until it does what it's supposed to.

## Emulator Button Control

Control emulator buttons programmatically with `pebble emu-button`:

```bash
# Click a button (press and release)
pebble emu-button click select

# Long press (e.g., 2 seconds to exit app)
pebble emu-button click back --duration 2000

# Repeat clicks (e.g., scroll down 5 times)
pebble emu-button click down --repeat 5

# Faster repeat interval
pebble emu-button click up --repeat 3 --interval 100
```

**Actions:**
- `click` - Press then release (use `--duration` for long press)
- `push` - Hold button down (use `release` to let go)
- `release` - Release all buttons

**Buttons:** `back`, `up`, `select`, `down`

**Best Practices:**
- Use `click` for normal navigation and selection
- Use `click --duration 2000` for long press (e.g., back button to exit)
- Use `--repeat` to scroll through menus instead of multiple commands
- After making UI changes, take a screenshot to verify the result

## AI Interaction Guidelines

- When given an image of a watchface to replicate, describe the target watchface in precise detail. Note every visual element present, as well as size, alignment, font weight, spacing, and location.

## AI Code Review Guidelines

- Once you think you've fulfilled the user's request, ask yourself if you see any issues with the current screenshot, and if there are any differences between the screenshot and the reference image or the user's description. If so, fix them.