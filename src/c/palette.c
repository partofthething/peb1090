#include "palette.h"

// Upper bound of each band in feet, paired with its colour. The last entry is
// the catch-all for anything above it.
typedef struct {
  int32_t below_ft;
  GColor color;
} AltitudeBand;

static GColor prv_band_color(int32_t feet) {
#if defined(PBL_COLOR)
  const AltitudeBand bands[] = {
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
  for (unsigned i = 0; i < ARRAY_LENGTH(bands); i++) {
    if (feet < bands[i].below_ft) {
      return bands[i].color;
    }
  }
  return GColorWhite;
#else
  (void)feet;
  return GColorBlack;
#endif
}

GColor palette_altitude(int16_t alt_10ft, uint8_t flags) {
  if (flags & AcFlagEmergency) {
    return PBL_IF_COLOR_ELSE(GColorFolly, GColorBlack);
  }
  if (flags & AcFlagOnGround) {
    return PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack);
  }
  if (!(flags & AcFlagAltValid)) {
    return PBL_IF_COLOR_ELSE(GColorLightGray, GColorBlack);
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
  return GColorBlack;
}

GColor palette_ring(void) {
  return PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorWhite);
}

GColor palette_ring_label(void) {
  return PBL_IF_COLOR_ELSE(GColorCadetBlue, GColorWhite);
}

GColor palette_label(void) {
  return GColorWhite;
}

GColor palette_label_shadow(void) {
  return GColorBlack;
}

GColor palette_own_position(void) {
  return PBL_IF_COLOR_ELSE(GColorWhite, GColorWhite);
}

// Deliberately neutral, so the receiver marker reads as part of the furniture
// rather than as another aircraft.
GColor palette_receiver(void) {
  return PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite);
}

GColor palette_highlight(void) {
  return PBL_IF_COLOR_ELSE(GColorWhite, GColorWhite);
}
