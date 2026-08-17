#include "palette.h"

static bool prv_light(void) {
  return model_settings()->theme == ThemeLight;
}

// The two inks, whichever way round the theme has them. A black and white watch
// is nothing but these, which is what makes light mode work there for free.
static GColor prv_paper(void) {
  return prv_light() ? GColorWhite : GColorBlack;
}

static GColor prv_ink(void) {
  return prv_light() ? GColorBlack : GColorWhite;
}

#if defined(PBL_COLOR)
// Pick between a pair of colours by theme. Every call sits in the colour arm of
// a PBL_IF_COLOR_ELSE, which the preprocessor throws away wholesale on a black
// and white watch - hence the guard, or this would be an unused function there.
static GColor prv_themed(GColor dark, GColor light) {
  return prv_light() ? light : dark;
}
#endif

// Upper bound of each band in feet, paired with its colour. The last entry is
// the catch-all for anything above it.
typedef struct {
  int32_t below_ft;
  GColor color;
} AltitudeBand;

static GColor prv_band_color(int32_t feet) {
#if defined(PBL_COLOR)
  static const AltitudeBand dark_bands[] = {
      {1000, {.argb = GColorRedARGB8}},
      {4000, {.argb = GColorOrangeARGB8}},
      {8000, {.argb = GColorChromeYellowARGB8}},
      {12000, {.argb = GColorYellowARGB8}},
      {18000, {.argb = GColorBrightGreenARGB8}},
      {24000, {.argb = GColorJaegerGreenARGB8}},
      {30000, {.argb = GColorTiffanyBlueARGB8}},
      {36000, {.argb = GColorVividCeruleanARGB8}},
      {42000, {.argb = GColorBlueMoonARGB8}},
      {INT32_MAX, {.argb = GColorVividVioletARGB8}},
  };

  // The same walk from warm to cool, but every band dark enough to read against
  // white. The bright half of the palette - yellow, chrome yellow, bright green
  // - all but disappears on a light background, so the middle of the ramp goes
  // through amber and olive instead.
  static const AltitudeBand light_bands[] = {
      {1000, {.argb = GColorDarkCandyAppleRedARGB8}},
      {4000, {.argb = GColorRedARGB8}},
      {8000, {.argb = GColorOrangeARGB8}},
      {12000, {.argb = GColorWindsorTanARGB8}},
      {18000, {.argb = GColorArmyGreenARGB8}},
      {24000, {.argb = GColorIslamicGreenARGB8}},
      {30000, {.argb = GColorMidnightGreenARGB8}},
      {36000, {.argb = GColorCobaltBlueARGB8}},
      {42000, {.argb = GColorDukeBlueARGB8}},
      {INT32_MAX, {.argb = GColorIndigoARGB8}},
  };

  const AltitudeBand *bands = prv_light() ? light_bands : dark_bands;
  const unsigned count = prv_light() ? ARRAY_LENGTH(light_bands) : ARRAY_LENGTH(dark_bands);
  for (unsigned i = 0; i < count; i++) {
    if (feet < bands[i].below_ft) {
      return bands[i].color;
    }
  }
  return prv_ink();
#else
  (void)feet;
  return prv_ink();
#endif
}

GColor palette_altitude(int16_t alt_10ft, uint8_t flags) {
  if (flags & AcFlagEmergency) {
    return PBL_IF_COLOR_ELSE(GColorFolly, prv_ink());
  }
  // Traffic on the ground is the least interesting thing on the map, so in both
  // themes it takes the grey that sits closest to the background.
  if (flags & AcFlagOnGround) {
    return PBL_IF_COLOR_ELSE(prv_themed(GColorDarkGray, GColorLightGray), prv_ink());
  }
  if (!(flags & AcFlagAltValid)) {
    return PBL_IF_COLOR_ELSE(prv_themed(GColorLightGray, GColorDarkGray), prv_ink());
  }
  return prv_band_color((int32_t)alt_10ft * 10);
}

bool palette_altitude_is_hollow(int16_t alt_10ft, uint8_t flags) {
#if defined(PBL_COLOR)
  (void)alt_10ft;
  (void)flags;
  return false;
#else
  // No hue to work with, so split the sky in two: anything at or above the
  // transition altitude is drawn hollow, everything lower is solid.
  if (flags & AcFlagOnGround) {
    return false;
  }
  return (flags & AcFlagAltValid) && (int32_t)alt_10ft * 10 >= 18000;
#endif
}

GColor palette_background(void) {
  return prv_paper();
}

// Deliberately close to the background in both themes: the rings are a scale to
// read distances against, not something to look at.
GColor palette_ring(void) {
  return PBL_IF_COLOR_ELSE(prv_themed(GColorOxfordBlue, GColorBabyBlueEyes), prv_ink());
}

GColor palette_ring_label(void) {
  return PBL_IF_COLOR_ELSE(prv_themed(GColorCadetBlue, GColorCobaltBlue), prv_ink());
}

GColor palette_label(void) {
  return prv_ink();
}

GColor palette_label_shadow(void) {
  return prv_paper();
}

GColor palette_label_dim(void) {
  return PBL_IF_COLOR_ELSE(prv_themed(GColorLightGray, GColorDarkGray), prv_ink());
}

GColor palette_own_position(void) {
  return prv_ink();
}

// Deliberately neutral, so the receiver marker reads as part of the furniture
// rather than as another aircraft.
GColor palette_receiver(void) {
  return PBL_IF_COLOR_ELSE(prv_themed(GColorLightGray, GColorDarkGray), prv_ink());
}

GColor palette_highlight(void) {
  return prv_ink();
}

// Cobalt is dark enough to carry white text in either theme, so the selected
// row looks the same on a light list as on a dark one.
GColor palette_selection(void) {
  return PBL_IF_COLOR_ELSE(GColorCobaltBlue, prv_ink());
}

GColor palette_selection_label(void) {
  return PBL_IF_COLOR_ELSE(GColorWhite, prv_paper());
}
