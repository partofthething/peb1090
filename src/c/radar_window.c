#include "radar_window.h"

#include "comm.h"
#include "detail_window.h"
#include "list_window.h"
#include "palette.h"
#include "units.h"

// ---------------------------------------------------------------------------
// Layout constants
// ---------------------------------------------------------------------------

#if PBL_DISPLAY_WIDTH >= 200
#define HUD_FONT FONT_KEY_GOTHIC_18
#define HUD_BAR_H 22
#define GLYPH_TOUCH_SLOP 20
#else
#define HUD_FONT FONT_KEY_GOTHIC_14
#define HUD_BAR_H 17
#define GLYPH_TOUCH_SLOP 16
#endif

#define LABEL_FONT FONT_KEY_GOTHIC_14

// On a round screen the corners are not there, so the HUD is pushed in from the
// edge until the chord is wide enough to hold its text. HUD_MARGIN is the dead
// band outside it, which is blanked along with the bar itself.
#if defined(PBL_ROUND)
#if PBL_DISPLAY_WIDTH >= 200
#define HUD_MARGIN 20
#define HUD_INSET 60
#else
#define HUD_MARGIN 16
#define HUD_INSET 38
#endif
#else
#define HUD_MARGIN 0
#define HUD_INSET 4
#endif

// Vertical space each HUD band takes away from the map, top and bottom.
#define HUD_BAND_H (HUD_MARGIN + HUD_BAR_H)

// The third range ring sits on the nearer edge of the map, so a full screen
// always shows three labelled rings and a bit of the fourth in the corners.
#define RINGS_TO_EDGE 3
#define RINGS_DRAWN 6

// Movement in pixels before a touch counts as a pan rather than a tap.
#define DRAG_THRESHOLD 6

// Range-ring spacing for each zoom level, in tenths of the user's unit:
// 0.5, 1, 2, 5, 10, 25, 50 and 100 miles (or nm, or km).
static const uint16_t s_ring_step_tenths[] = {5, 10, 20, 50, 100, 250, 500, 1000};
#define ZOOM_LEVELS ARRAY_LENGTH(s_ring_step_tenths)

#if PBL_DISPLAY_WIDTH >= 200
static const GPathInfo s_plane_path_info = {
    .num_points = 4, .points = (GPoint[]){{0, -7}, {5, 5}, {0, 3}, {-5, 5}}};
#define ROTOR_RADIUS 6
#define ROTOR_STROKE 2
#define ROTOR_NOSE_REACH 4
#define ROTOR_NOSE_HALF_WIDTH 2
#else
static const GPathInfo s_plane_path_info = {
    .num_points = 4, .points = (GPoint[]){{0, -5}, {4, 4}, {0, 2}, {-4, 4}}};
#define ROTOR_RADIUS 5
#define ROTOR_STROKE 1
#define ROTOR_NOSE_REACH 3
#define ROTOR_NOSE_HALF_WIDTH 2
#endif

// How far the cleared space around a rotorcraft has to reach: past the nose,
// with a pixel to spare.
#define ROTOR_CLEAR_RADIUS (ROTOR_RADIUS + ROTOR_NOSE_REACH + 1)

// The nose that gives the rotor a direction: the crossed blades alone are
// symmetric, so on their own they say nothing about which way round the
// aircraft is pointing. Drawn pointing up and rotated with the track.
static const GPathInfo s_rotor_nose_path_info = {
    .num_points = 3,
    .points = (GPoint[]){{0, -(ROTOR_RADIUS + ROTOR_NOSE_REACH)},
                         {ROTOR_NOSE_HALF_WIDTH, 0},
                         {-ROTOR_NOSE_HALF_WIDTH, 0}}};

// ---------------------------------------------------------------------------
// Window state
// ---------------------------------------------------------------------------

static Window *s_window;
static Layer *s_canvas;
static GPath *s_plane_path;
static GPath *s_rotor_nose_path;

// Recomputed by prv_recompute_layout() whenever zoom, orientation or bounds
// change, so drawing and hit-testing always agree on where an aircraft is.
static GRect s_map_bounds;
static GPoint s_map_centre;
static int32_t s_ring_step_m;
static int32_t s_metres_per_px_x256;
static int32_t s_view_angle; // trig angle the map is rotated by, 0 = north up

static int16_t s_pan_x;
static int16_t s_pan_y;
static uint32_t s_selected_icao;

static int32_t s_heading; // trig angle, clockwise from north
static bool s_heading_valid;
#if defined(PBL_COMPASS)
static CompassStatus s_compass_status = CompassStatusUnavailable;
#endif

#if defined(PBL_TOUCH)
static GPoint s_touch_last;
static GPoint s_touch_start;
static bool s_dragging;
#endif

// ---------------------------------------------------------------------------
// Geometry helpers
// ---------------------------------------------------------------------------

static int32_t prv_clamp(int32_t value, int32_t low, int32_t high) {
  return value < low ? low : (value > high ? high : value);
}

#if defined(PBL_ROUND)
static int32_t prv_isqrt(int32_t value) {
  if (value <= 0) {
    return 0;
  }
  int32_t guess = value;
  int32_t next = (guess + 1) / 2;
  while (next < guess) {
    guess = next;
    next = (guess + value / guess) / 2;
  }
  return guess;
}
#endif

// How far a row of text may run before it falls off the display. On a round
// watch that shrinks towards the top and bottom of the screen.
static void prv_row_span(int16_t top, int16_t bottom, int16_t *left, int16_t *right) {
#if defined(PBL_ROUND)
  GRect full = layer_get_bounds(s_canvas);
  int32_t radius = full.size.w / 2;
  int32_t furthest = 0;
  int32_t from_top = radius - top;
  int32_t from_bottom = bottom - radius;
  furthest = from_top > from_bottom ? from_top : from_bottom;
  if (furthest < 0) {
    furthest = 0;
  }
  int32_t half = prv_isqrt(radius * radius - furthest * furthest);
  *left = (int16_t)(radius - half);
  *right = (int16_t)(radius + half);
#else
  (void)top;
  (void)bottom;
  *left = s_map_bounds.origin.x;
  *right = s_map_bounds.origin.x + s_map_bounds.size.w;
#endif
}

// A point `radius` pixels from `centre` at `angle` clockwise from screen up.
static GPoint prv_polar(GPoint centre, int32_t radius, int32_t angle) {
  return GPoint(centre.x + (int16_t)((sin_lookup(angle) * radius) / TRIG_MAX_RATIO),
                centre.y - (int16_t)((cos_lookup(angle) * radius) / TRIG_MAX_RATIO));
}

static int32_t prv_metres_to_px(int32_t metres) {
  if (s_metres_per_px_x256 <= 0) {
    return 0;
  }
  return (metres * 256) / s_metres_per_px_x256;
}

static void prv_recompute_layout(void) {
  Settings *settings = model_settings();
  s_map_bounds = layer_get_bounds(s_canvas);
  s_map_bounds.origin.y += HUD_BAND_H;
  s_map_bounds.size.h -= 2 * HUD_BAND_H;
  s_map_centre = grect_center_point(&s_map_bounds);

  int32_t metres_per_unit = units_metres_per_unit(settings->units);
  s_ring_step_m = ((int32_t)s_ring_step_tenths[settings->zoom] * metres_per_unit) / 10;

  int16_t half_min = (s_map_bounds.size.w < s_map_bounds.size.h ? s_map_bounds.size.w
                                                                : s_map_bounds.size.h) /
                     2;
  s_metres_per_px_x256 = (s_ring_step_m * RINGS_TO_EDGE * 256) / half_min;

  switch (settings->orientation) {
    case OrientationHeadingUp:
      s_view_angle = s_heading_valid ? s_heading : 0;
      break;
    case OrientationLocked:
      s_view_angle = settings->locked_angle;
      break;
    case OrientationNorthUp:
    default:
      s_view_angle = 0;
      break;
  }
}

// Where something at a given offset from the centre lands on screen. Returns
// false when it is so far outside the map that drawing it would be pointless.
static bool prv_offset_point(int16_t east_dam, int16_t north_dam, GPoint *out) {
  int32_t px_e = prv_metres_to_px((int32_t)east_dam * 10);
  int32_t px_n = prv_metres_to_px((int32_t)north_dam * 10);

  // Clamp before rotating: an aircraft 300 km away at maximum zoom is millions
  // of pixels off screen, and the rotation multiply would overflow.
  px_e = prv_clamp(px_e, -8000, 8000);
  px_n = prv_clamp(px_n, -8000, 8000);

  if (s_view_angle != 0) {
    int32_t cos_a = cos_lookup(s_view_angle);
    int32_t sin_a = sin_lookup(s_view_angle);
    int32_t rotated_e = (px_e * cos_a - px_n * sin_a) / TRIG_MAX_RATIO;
    int32_t rotated_n = (px_e * sin_a + px_n * cos_a) / TRIG_MAX_RATIO;
    px_e = rotated_e;
    px_n = rotated_n;
  }

  int32_t x = s_map_centre.x + s_pan_x + px_e;
  int32_t y = s_map_centre.y + s_pan_y - px_n;
  *out = GPoint((int16_t)prv_clamp(x, -1000, 1000), (int16_t)prv_clamp(y, -1000, 1000));

  GRect visible = grect_inset(s_map_bounds, GEdgeInsets(-GLYPH_TOUCH_SLOP));
  return grect_contains_point(&visible, out);
}

static bool prv_aircraft_point(const Aircraft *ac, GPoint *out) {
  return prv_offset_point(ac->east_dam, ac->north_dam, out);
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

static void prv_draw_rings(GContext *ctx) {
  GPoint centre = GPoint(s_map_centre.x + s_pan_x, s_map_centre.y + s_pan_y);
  GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  int32_t max_radius = s_map_bounds.size.w + s_map_bounds.size.h;

  graphics_context_set_stroke_color(ctx, palette_ring());
  graphics_context_set_stroke_width(ctx, 1);
  graphics_context_set_text_color(ctx, palette_ring_label());

  for (int ring = 1; ring <= RINGS_DRAWN; ring++) {
    int32_t radius = prv_metres_to_px(s_ring_step_m * ring);
    if (radius > max_radius) {
      break;
    }
    graphics_draw_circle(ctx, centre, radius);

    // Label each ring just inside its lower edge, which keeps the numbers off
    // the north marker at the top and out of most of the traffic.
    char label[10];
    units_format_range(label, sizeof(label), s_ring_step_m * ring, model_settings()->units);
    GPoint label_at = GPoint(centre.x, centre.y + radius - 11);
    if (grect_contains_point(&s_map_bounds, &label_at)) {
      graphics_draw_text(ctx, label, font, GRect(label_at.x - 30, label_at.y - 8, 60, 16),
                         GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    }
  }
}

static void prv_draw_north_marker(GContext *ctx) {
  int16_t half_min =
      (s_map_bounds.size.w < s_map_bounds.size.h ? s_map_bounds.size.w : s_map_bounds.size.h) / 2;
  // North sits opposite the rotation the map has been given.
  int32_t angle = -s_view_angle;
  GPoint outer = prv_polar(s_map_centre, half_min - 2, angle);
  GPoint inner = prv_polar(s_map_centre, half_min - 9, angle);

  graphics_context_set_stroke_color(ctx, palette_ring_label());
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_line(ctx, inner, outer);
  graphics_context_set_stroke_width(ctx, 1);

  GPoint text_at = prv_polar(s_map_centre, half_min - 22, angle);
  graphics_context_set_text_color(ctx, palette_ring_label());
  graphics_draw_text(ctx, "N", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(text_at.x - 10, text_at.y - 9, 20, 16),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

// A little aerial: a mast with two rays coming off the top. Marks the receiver,
// whether that is the middle of the map or somewhere off across town.
static void prv_draw_antenna(GContext *ctx, GPoint at, GColor colour) {
  graphics_context_set_stroke_color(ctx, colour);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(at.x, at.y - 5), GPoint(at.x, at.y + 4));
  graphics_draw_line(ctx, GPoint(at.x, at.y - 5), GPoint(at.x - 4, at.y - 1));
  graphics_draw_line(ctx, GPoint(at.x, at.y - 5), GPoint(at.x + 4, at.y - 1));
}

// The receiver, when the map is centred on something else. Everything you can
// see is only there because this thing heard it, so it is worth knowing where
// it is - especially away from home, where it may be miles off.
static void prv_draw_receiver(GContext *ctx) {
  FeedSnapshot *feed = model_feed();
  if (!feed->has_receiver) {
    return;
  }
  // At the centre it is already drawn as the centre marker.
  if (feed->receiver_east_dam == 0 && feed->receiver_north_dam == 0) {
    return;
  }

  GPoint at;
  if (!prv_offset_point(feed->receiver_east_dam, feed->receiver_north_dam, &at)) {
    return;
  }

  graphics_context_set_fill_color(ctx, palette_background());
  graphics_fill_circle(ctx, at, 4);
  prv_draw_antenna(ctx, at, palette_receiver());
}

static void prv_draw_own_position(GContext *ctx) {
  GPoint me = GPoint(s_map_centre.x + s_pan_x, s_map_centre.y + s_pan_y);
  bool is_us = model_feed()->origin_kind == OriginGps;

  // A wedge shows which way we are facing, relative to however the map is
  // turned. Worth drawing on a north-up map, and worth more on a locked one
  // where it is the only sign of how far you have turned since you froze it.
  // Pointless when the map is following the compass, where it is always up.
  // And if the centre is not us, our facing has nothing to do with it.
  bool following_compass = model_settings()->orientation == OrientationHeadingUp;
  if (is_us && s_heading_valid && !following_compass) {
    graphics_context_set_stroke_color(ctx, palette_own_position());
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_line(ctx, me, prv_polar(me, 16, s_heading - s_view_angle));
  }

  // Clear the middle either way, so the marker is not read against a range ring.
  graphics_context_set_fill_color(ctx, palette_background());
  graphics_fill_circle(ctx, me, 5);

  // Three different things can be in the middle, and they want telling apart:
  // a dot is you, an aerial is the receiver, and a cross is a spot someone
  // typed into the settings page, which is not necessarily either.
  switch (model_feed()->origin_kind) {
    case OriginReceiver:
      prv_draw_antenna(ctx, me, palette_own_position());
      break;
    case OriginFixed:
      graphics_context_set_stroke_color(ctx, palette_own_position());
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_line(ctx, GPoint(me.x - 4, me.y), GPoint(me.x + 4, me.y));
      graphics_draw_line(ctx, GPoint(me.x, me.y - 4), GPoint(me.x, me.y + 4));
      break;
    case OriginGps:
    default:
      graphics_context_set_fill_color(ctx, palette_own_position());
      graphics_fill_circle(ctx, me, 3);
      break;
  }

  graphics_context_set_stroke_color(ctx, palette_own_position());
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, me, 6);
}

static void prv_aircraft_label(char *buf, size_t size, const Aircraft *ac) {
  Settings *settings = model_settings();
  switch (settings->label_mode) {
    case LabelFlight:
      units_format_ident(buf, size, ac);
      break;
    case LabelAltitude:
      units_format_altitude_short(buf, size, ac->alt_10ft, ac->flags);
      break;
    case LabelSpeed:
      if (ac->flags & AcFlagSpeedValid) {
        snprintf(buf, size, "%dkt", (int)ac->gs_kt);
      } else {
        buf[0] = '\0';
      }
      break;
    case LabelDistance:
      units_format_distance(buf, size, ac->dist_dam, settings->units);
      break;
    case LabelType:
      units_copy_padded(buf, size, ac->type, AC_TYPE_LEN);
      break;
    case LabelRegistration:
      units_copy_padded(buf, size, ac->reg, AC_REG_LEN);
      break;
    case LabelFlightAndAltitude: {
      char ident[AC_FLIGHT_LEN + 1];
      char alt[10];
      units_format_ident(ident, sizeof(ident), ac);
      units_format_altitude_short(alt, sizeof(alt), ac->alt_10ft, ac->flags);
      snprintf(buf, size, "%s\n%s", ident, alt);
      break;
    }
    case LabelNone:
    default:
      buf[0] = '\0';
      break;
  }
}

// Labels already committed to the screen this frame, so a later one can stand
// down instead of scribbling over an earlier one.
static GRect s_label_taken[AC_MAX_AIRCRAFT];
static int s_label_taken_count;

static bool prv_rects_overlap(const GRect *a, const GRect *b) {
  return a->origin.x < b->origin.x + b->size.w && b->origin.x < a->origin.x + a->size.w &&
         a->origin.y < b->origin.y + b->size.h && b->origin.y < a->origin.y + a->size.h;
}

static bool prv_claim_label_space(GRect box) {
  for (int i = 0; i < s_label_taken_count; i++) {
    if (prv_rects_overlap(&s_label_taken[i], &box)) {
      return false;
    }
  }
  if (s_label_taken_count < AC_MAX_AIRCRAFT) {
    s_label_taken[s_label_taken_count++] = box;
  }
  return true;
}

// Helicopters get crossed rotor blades rather than an arrowhead, the way
// tar1090 draws them: you can pick one out of the traffic at a glance, which is
// most of the point of noticing a helicopter at all. The blades alone are
// symmetric, so a solid nose along the track is what says which way round it
// is going.
static void prv_draw_rotor(GContext *ctx, GPoint at, int32_t angle, GColor color) {
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, ROTOR_STROKE);

  int32_t blade = angle + DEG_TO_TRIGANGLE(45);
  for (int i = 0; i < 2; i++) {
    graphics_draw_line(ctx, prv_polar(at, ROTOR_RADIUS, blade),
                       prv_polar(at, ROTOR_RADIUS, blade + TRIG_MAX_ANGLE / 2));
    blade += TRIG_MAX_ANGLE / 4;
  }
  graphics_context_set_stroke_width(ctx, 1);

  gpath_rotate_to(s_rotor_nose_path, angle);
  gpath_move_to(s_rotor_nose_path, at);
  graphics_context_set_fill_color(ctx, color);
  gpath_draw_filled(ctx, s_rotor_nose_path);
}

static void prv_draw_glyph(GContext *ctx, const Aircraft *ac, GPoint at) {
  GColor color = palette_altitude(ac->alt_10ft, ac->flags);
  int32_t track = (ac->flags & AcFlagTrackValid) ? DEG_TO_TRIGANGLE(ac->track_deg) : 0;
  int32_t heading = track - s_view_angle;

#if !defined(PBL_COLOR)
  // With only two inks the range rings are as bright as the traffic, so clear a
  // little space around each aircraft to keep the two apart. The rotorcraft
  // glyph, nose and all, reaches further than the arrowhead, so it clears more.
  graphics_context_set_fill_color(ctx, palette_background());
  graphics_fill_circle(ctx, at, (ac->flags & AcFlagRotorcraft) ? ROTOR_CLEAR_RADIUS : 6);
#endif

  if (ac->flags & AcFlagRotorcraft) {
    prv_draw_rotor(ctx, at, heading, color);
    if (ac->icao == s_selected_icao) {
      graphics_context_set_stroke_color(ctx, palette_highlight());
      graphics_draw_circle(ctx, at, 11);
    }
    return;
  }

  gpath_rotate_to(s_plane_path, heading);
  gpath_move_to(s_plane_path, at);

  if (palette_altitude_is_hollow(ac->alt_10ft, ac->flags)) {
    // Punch the glyph out of whatever is under it so the outline reads.
    graphics_context_set_fill_color(ctx, palette_background());
    gpath_draw_filled(ctx, s_plane_path);
    graphics_context_set_stroke_color(ctx, color);
    gpath_draw_outline(ctx, s_plane_path);
  } else {
    graphics_context_set_fill_color(ctx, color);
    gpath_draw_filled(ctx, s_plane_path);
  }

  if (ac->icao == s_selected_icao) {
    graphics_context_set_stroke_color(ctx, palette_highlight());
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_circle(ctx, at, 11);
  }
}

static void prv_draw_label(GContext *ctx, const Aircraft *ac, GPoint at, GFont font) {
  char label[24];
  prv_aircraft_label(label, sizeof(label), ac);
  if (label[0] == '\0') {
    return;
  }

  GRect measure = GRect(0, 0, 76, 32);
  GSize size = graphics_text_layout_get_content_size(label, font, measure,
                                                     GTextOverflowModeTrailingEllipsis,
                                                     GTextAlignmentLeft);
  int16_t width = size.w + 2;

  // Labels sit to the right of their aircraft, except near the right edge where
  // they would run off; those flip to the left so nothing is lost.
  int16_t top = at.y - 9;
  int16_t bottom = top + size.h;
  int16_t left_edge, right_edge;
  prv_row_span(top, bottom, &left_edge, &right_edge);

  bool flip = (at.x + 7 + width) > right_edge;
  GRect box = GRect(flip ? at.x - 7 - width : at.x + 7, top, width, size.h);

  // A label the HUD bars or the bezel would eat is worse than no label at all.
  if (box.origin.y < s_map_bounds.origin.y ||
      bottom > s_map_bounds.origin.y + s_map_bounds.size.h || box.origin.x < left_edge ||
      box.origin.x + width > right_edge) {
    return;
  }
  // Claim a little more than is drawn so neighbouring labels get a gap between
  // them rather than ending up flush against each other.
  if (!prv_claim_label_space(GRect(box.origin.x - 3, box.origin.y, box.size.w + 6,
                                   box.size.h))) {
    return;
  }

  GTextAlignment alignment = flip ? GTextAlignmentRight : GTextAlignmentLeft;
  graphics_context_set_text_color(ctx, palette_label_shadow());
  graphics_draw_text(ctx, label, font,
                     GRect(box.origin.x + 1, box.origin.y + 1, box.size.w, box.size.h),
                     GTextOverflowModeTrailingEllipsis, alignment, NULL);
  graphics_context_set_text_color(ctx, palette_label());
  graphics_draw_text(ctx, label, font, box, GTextOverflowModeTrailingEllipsis, alignment, NULL);
}

// The feed arrives sorted nearest first. Glyphs are drawn back to front so the
// closest aircraft sit on top, then labels front to back so that when two of
// them fight for the same space it is the closer aircraft that keeps its name.
static void prv_draw_aircraft(GContext *ctx) {
  FeedSnapshot *feed = model_feed();
  GFont font = fonts_get_system_font(LABEL_FONT);
  GPoint at;

  for (int i = feed->count - 1; i >= 0; i--) {
    if (prv_aircraft_point(&feed->aircraft[i], &at)) {
      prv_draw_glyph(ctx, &feed->aircraft[i], at);
    }
  }

  s_label_taken_count = 0;
  for (int i = 0; i < feed->count; i++) {
    if (prv_aircraft_point(&feed->aircraft[i], &at)) {
      prv_draw_label(ctx, &feed->aircraft[i], at, font);
    }
  }
}

static const char *prv_status_message(FeedStatus status) {
  switch (status) {
    case StatusNoServer:
      return "Set server URL";
    case StatusLocating:
      return "Finding you...";
    case StatusNoLocation:
      return "No location";
    case StatusNetError:
      return "Server unreachable";
    case StatusBadData:
      return "Bad feed data";
    case StatusFetching:
      return "Loading...";
    case StatusOk:
    default:
      return "";
  }
}

// Why heading-up is not working, in the few characters the HUD has room for.
static const char *prv_compass_message(void) {
#if defined(PBL_COMPASS)
  switch (s_compass_status) {
    case CompassStatusDataInvalid:
      return "CALIBRATING";
    case CompassStatusCalibrating:
    case CompassStatusCalibrated:
      return "HDG --";
    case CompassStatusUnavailable:
    default:
      return "NO COMPASS";
  }
#else
  return "NO COMPASS";
#endif
}

static void prv_draw_hud(GContext *ctx) {
  GRect bounds = layer_get_bounds(s_canvas);
  FeedSnapshot *feed = model_feed();
  Settings *settings = model_settings();
  GFont font = fonts_get_system_font(HUD_FONT);
  const int16_t text_y = (HUD_BAR_H - 16) / 2 - 2;

  graphics_context_set_fill_color(ctx, palette_background());
  graphics_fill_rect(ctx, GRect(0, 0, bounds.size.w, HUD_BAND_H), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(0, bounds.size.h - HUD_BAND_H, bounds.size.w, HUD_BAND_H), 0,
                     GCornerNone);
  graphics_context_set_text_color(ctx, palette_label());

  int16_t text_width = bounds.size.w - 2 * HUD_INSET;
  GRect top_left = GRect(HUD_INSET, HUD_MARGIN + text_y, text_width, HUD_BAR_H);
  GRect bottom_left =
      GRect(HUD_INSET, bounds.size.h - HUD_BAND_H + text_y, text_width, HUD_BAR_H);

  char left[32];
  if (feed->status == StatusOk) {
    // Say "12/30 ac" when the receiver can see more than we asked the phone to
    // send, so a thinned-out map never looks like a quiet sky.
    if (feed->total_seen > feed->count) {
      snprintf(left, sizeof(left), "%d/%d ac", (int)feed->count, (int)feed->total_seen);
    } else {
      snprintf(left, sizeof(left), "%d ac", (int)feed->count);
    }
  } else {
    snprintf(left, sizeof(left), "%s", prv_status_message(feed->status));
  }
  graphics_draw_text(ctx, left, font, top_left, GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);

  char ring[16];
  units_format_range(ring, sizeof(ring), s_ring_step_m, settings->units);
  char right[20];
  snprintf(right, sizeof(right), "%s%s", ring, units_suffix(settings->units));
  graphics_draw_text(ctx, right, font, top_left, GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentRight, NULL);

  // Bottom left: how stale the picture is, and what it is centred on when that
  // is not simply us. Bottom right: map orientation.
  char age[32] = "--";
  if (feed->received_at != 0) {
    int elapsed = (int)(time(NULL) - feed->received_at) + feed->data_age_s;
    char elapsed_text[16];
    if (elapsed < 90) {
      snprintf(elapsed_text, sizeof(elapsed_text), "%ds", elapsed);
    } else {
      snprintf(elapsed_text, sizeof(elapsed_text), "%dm", elapsed / 60);
    }
    switch (feed->origin_kind) {
      case OriginReceiver:
        snprintf(age, sizeof(age), "RX %s", elapsed_text);
        break;
      case OriginFixed:
        snprintf(age, sizeof(age), "FIX %s", elapsed_text);
        break;
      case OriginGps:
      default:
        snprintf(age, sizeof(age), "%s", elapsed_text);
        break;
    }
  }
  graphics_draw_text(ctx, age, font, bottom_left, GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);

  char orientation[16];
  if (settings->orientation == OrientationLocked) {
    snprintf(orientation, sizeof(orientation), "LOCK %d",
             (int)TRIGANGLE_TO_DEG(settings->locked_angle));
  } else if (settings->orientation == OrientationNorthUp) {
    snprintf(orientation, sizeof(orientation), "NORTH UP");
  } else if (s_heading_valid) {
    snprintf(orientation, sizeof(orientation), "HDG %d", (int)TRIGANGLE_TO_DEG(s_heading));
  } else {
    // Say why the map is not turning, rather than just refusing to turn.
    snprintf(orientation, sizeof(orientation), "%s", prv_compass_message());
  }
  graphics_draw_text(ctx, orientation, font, bottom_left, GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentRight, NULL);
}

static void prv_canvas_update(Layer *layer, GContext *ctx) {
  prv_recompute_layout();

  graphics_context_set_fill_color(ctx, palette_background());
  graphics_fill_rect(ctx, layer_get_bounds(layer), 0, GCornerNone);

  prv_draw_rings(ctx);
  prv_draw_receiver(ctx);
  prv_draw_aircraft(ctx);
  prv_draw_own_position(ctx);
  prv_draw_north_marker(ctx);
  prv_draw_hud(ctx);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

#if defined(PBL_TOUCH)
static void prv_open_nearest_to(GPoint tap) {
  FeedSnapshot *feed = model_feed();
  int32_t best_distance = GLYPH_TOUCH_SLOP * GLYPH_TOUCH_SLOP;
  const Aircraft *best = NULL;

  for (int i = 0; i < feed->count; i++) {
    GPoint at;
    if (!prv_aircraft_point(&feed->aircraft[i], &at)) {
      continue;
    }
    int32_t dx = at.x - tap.x;
    int32_t dy = at.y - tap.y;
    int32_t distance = dx * dx + dy * dy;
    if (distance <= best_distance) {
      best_distance = distance;
      best = &feed->aircraft[i];
    }
  }

  if (best) {
    s_selected_icao = best->icao;
    layer_mark_dirty(s_canvas);
    detail_window_push(best->icao);
  }
}
#endif // PBL_TOUCH

static void prv_zoom(int delta) {
  Settings *settings = model_settings();
  int zoom = settings->zoom + delta;
  settings->zoom = prv_clamp(zoom, 0, (int)ZOOM_LEVELS - 1);
  model_save_settings();
  layer_mark_dirty(s_canvas);
}

static void prv_up_click(ClickRecognizerRef recognizer, void *context) {
  prv_zoom(-1); // smaller ring spacing == zoomed in
}

static void prv_down_click(ClickRecognizerRef recognizer, void *context) {
  prv_zoom(+1);
}

// North up, then turning with you, then frozen where you left it, then back.
static void prv_select_click(ClickRecognizerRef recognizer, void *context) {
  Settings *settings = model_settings();

  if (settings->orientation == OrientationHeadingUp) {
    // Freeze what is on screen right now, rather than re-reading the compass:
    // the angle the map is already drawn at is the one the user is looking at.
    settings->locked_angle = s_view_angle;
    settings->orientation = OrientationLocked;
  } else if (settings->orientation == OrientationLocked) {
    settings->orientation = OrientationNorthUp;
  } else {
    settings->orientation = OrientationHeadingUp;
  }

  model_save_settings();
  layer_mark_dirty(s_canvas);
}

static void prv_select_long_click(ClickRecognizerRef recognizer, void *context) {
  list_window_push();
}

static void prv_recentre_click(ClickRecognizerRef recognizer, void *context) {
  s_pan_x = 0;
  s_pan_y = 0;
  comm_request_refresh();
  layer_mark_dirty(s_canvas);
}

static void prv_cycle_label_click(ClickRecognizerRef recognizer, void *context) {
  Settings *settings = model_settings();
  settings->label_mode = (settings->label_mode + 1) % (LabelFlightAndAltitude + 1);
  model_save_settings();
  layer_mark_dirty(s_canvas);
}

static void prv_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_up_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, 0, prv_select_long_click, NULL);
  window_long_click_subscribe(BUTTON_ID_UP, 0, prv_recentre_click, NULL);
  window_long_click_subscribe(BUTTON_ID_DOWN, 0, prv_cycle_label_click, NULL);
}

#if defined(PBL_TOUCH)
static void prv_touch_handler(const TouchEvent *event, void *context) {
  GPoint at = GPoint(event->x, event->y);
  switch (event->type) {
    case TouchEvent_Touchdown:
      s_touch_start = at;
      s_touch_last = at;
      s_dragging = false;
      break;

    case TouchEvent_PositionUpdate: {
      if (!s_dragging) {
        int32_t moved = abs(at.x - s_touch_start.x) + abs(at.y - s_touch_start.y);
        if (moved > DRAG_THRESHOLD) {
          s_dragging = true;
        }
      } else {
        // Panning is in screen space, so the map follows the finger whichever
        // way the view happens to be rotated.
        int16_t limit = 2 * (s_map_bounds.size.w + s_map_bounds.size.h);
        s_pan_x = prv_clamp(s_pan_x + (at.x - s_touch_last.x), -limit, limit);
        s_pan_y = prv_clamp(s_pan_y + (at.y - s_touch_last.y), -limit, limit);
        layer_mark_dirty(s_canvas);
      }
      s_touch_last = at;
      break;
    }

    case TouchEvent_Liftoff:
      if (!s_dragging) {
        prv_open_nearest_to(at);
      }
      s_dragging = false;
      break;
  }
}
#endif

#if defined(PBL_COMPASS)
static void prv_compass_handler(CompassHeadingData heading) {
  // magnetic_heading grows counter-clockwise; everything else here is clockwise.
  s_heading = (TRIG_MAX_ANGLE - heading.magnetic_heading) % TRIG_MAX_ANGLE;
  s_compass_status = heading.compass_status;
  s_heading_valid = (heading.compass_status == CompassStatusCalibrated ||
                     heading.compass_status == CompassStatusCalibrating);
  layer_mark_dirty(s_canvas);
}
#endif

// ---------------------------------------------------------------------------
// Window lifecycle
// ---------------------------------------------------------------------------

static void prv_model_updated(void) {
  if (s_canvas) {
    layer_mark_dirty(s_canvas);
  }
}

static void prv_tick(struct tm *tick_time, TimeUnits units_changed) {
  // Keeps the "seconds since last update" readout honest.
  if (s_canvas) {
    layer_mark_dirty(s_canvas);
  }
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, prv_canvas_update);
  layer_add_child(root, s_canvas);

  s_plane_path = gpath_create(&s_plane_path_info);
  s_rotor_nose_path = gpath_create(&s_rotor_nose_path_info);
  prv_recompute_layout();
  model_subscribe(prv_model_updated);
}

static void prv_window_unload(Window *window) {
  model_unsubscribe(prv_model_updated);
  gpath_destroy(s_plane_path);
  gpath_destroy(s_rotor_nose_path);
  layer_destroy(s_canvas);
  s_canvas = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

static void prv_window_appear(Window *window) {
  tick_timer_service_subscribe(SECOND_UNIT, prv_tick);
#if defined(PBL_COMPASS)
  compass_service_set_heading_filter(DEG_TO_TRIGANGLE(2));
  compass_service_subscribe(prv_compass_handler);
#endif
#if defined(PBL_TOUCH)
  touch_service_subscribe(prv_touch_handler, NULL);
#endif
  // Just a poll: the handshake happens once at startup, and re-doing it here
  // would pull the phone's default label back over a locally cycled one every
  // time you came back from an aircraft's detail view.
  comm_request_refresh();
  layer_mark_dirty(s_canvas);
}

static void prv_window_disappear(Window *window) {
  tick_timer_service_unsubscribe();
#if defined(PBL_COMPASS)
  compass_service_unsubscribe();
#endif
#if defined(PBL_TOUCH)
  touch_service_unsubscribe();
#endif
}

void radar_window_push(void) {
  s_window = window_create();
  window_set_background_color(s_window, palette_background());
  window_set_click_config_provider(s_window, prv_click_config);
  window_set_window_handlers(s_window, (WindowHandlers){
                                           .load = prv_window_load,
                                           .unload = prv_window_unload,
                                           .appear = prv_window_appear,
                                           .disappear = prv_window_disappear,
                                       });
#if defined(PBL_TOUCH)
  // Take the raw touch stream instead of letting the system turn swipes into
  // button presses: this window wants drags and taps of its own.
  window_set_touch_bridge_disabled(s_window, true);
#endif
  window_stack_push(s_window, true);
}
