// Altitude colouring, in the spirit of tar1090's map: warm on the deck, cool at
// cruise. On black and white watches the same bands drive fill vs outline
// instead of hue.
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
GColor palette_label_shadow(void);
GColor palette_own_position(void);
GColor palette_receiver(void);
GColor palette_highlight(void);
