// Altitude colouring, in the spirit of tar1090's map: warm on the deck, cool at
// cruise. On black and white watches the same bands drive fill vs outline
// instead of hue.
//
// Every colour the app draws with comes from here, so the light and dark themes
// differ in this file and nowhere else. Nothing is cached: the theme can change
// the moment the phone sends a new config, and these are only ever called from
// inside a redraw.
#pragma once

#include "model.h"

GColor palette_altitude(int16_t alt_10ft, uint8_t flags);

// True when the glyph should be drawn as an outline rather than filled. Always
// false in colour, where hue already carries the altitude.
bool palette_altitude_is_hollow(int16_t alt_10ft, uint8_t flags);

// Chrome: range rings, labels, the marker for our own position.
GColor palette_background(void);
GColor palette_ring(void);
GColor palette_ring_label(void);
GColor palette_label(void);

// Behind the label, offset by a pixel, so text stays readable over a glyph or a
// range ring. Always the background colour: it is a knockout, not a shadow.
GColor palette_label_shadow(void);

// Secondary text, such as the row names in the detail view, which should read
// as quieter than the values beside them.
GColor palette_label_dim(void);

GColor palette_own_position(void);
GColor palette_receiver(void);
GColor palette_highlight(void);

// The selected row of the nearest-flights list.
GColor palette_selection(void);
GColor palette_selection_label(void);
