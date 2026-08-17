#include "detail_window.h"

#include "comm.h"
#include "palette.h"
#include "units.h"

#if PBL_DISPLAY_WIDTH >= 200
#define HEADER_H 34
#define ROW_H 26
#define LABEL_LINE_H 17
#define HEADER_FONT FONT_KEY_GOTHIC_24_BOLD
#define VALUE_FONT FONT_KEY_GOTHIC_18
#define SIDE_INSET PBL_IF_ROUND_ELSE(26, 8)
#else
#define HEADER_H 26
#define ROW_H 20
#define LABEL_LINE_H 14
#define HEADER_FONT FONT_KEY_GOTHIC_18_BOLD
#define VALUE_FONT FONT_KEY_GOTHIC_14
#define SIDE_INSET PBL_IF_ROUND_ELSE(26, 5)
#endif

#define LABEL_FONT FONT_KEY_GOTHIC_14
#define MAX_ROWS 18

typedef struct {
  char label[12];
  char value[40];
} DetailRow;

static Window *s_window;
static ScrollLayer *s_scroll;
static Layer *s_content;
static uint32_t s_icao;

static DetailRow s_rows[MAX_ROWS];
static int s_row_count;
static char s_header[AC_FLIGHT_LEN + 1];
static GColor s_header_color;

// The SDK has no vsnprintf, so rows take an already-formatted value and the
// callers below do their own snprintf into a scratch buffer.
static void prv_add_row(const char *label, const char *value) {
  if (s_row_count >= MAX_ROWS) {
    return;
  }
  DetailRow *row = &s_rows[s_row_count++];
  strncpy(row->label, label, sizeof(row->label) - 1);
  row->label[sizeof(row->label) - 1] = '\0';
  strncpy(row->value, value, sizeof(row->value) - 1);
  row->value[sizeof(row->value) - 1] = '\0';
}

static const char *prv_source_name(uint8_t source) {
  switch (source) {
    case SourceAdsb:
      return "ADS-B";
    case SourceMlat:
      return "MLAT";
    case SourceTisb:
      return "TIS-B";
    case SourceOther:
      return "Other";
    case SourceUnknown:
    default:
      return "--";
  }
}

// Rebuild the rows from the current snapshot. Called on open and again every
// time fresh data lands, so an open detail view tracks the aircraft live.
static void prv_rebuild(void) {
  Settings *settings = model_settings();
  const Aircraft *ac = model_find(s_icao);
  s_row_count = 0;

  if (!ac) {
    snprintf(s_header, sizeof(s_header), "%06lX", (unsigned long)s_icao);
    s_header_color = palette_label();
    prv_add_row("", "Out of range");
    return;
  }

  units_format_ident(s_header, sizeof(s_header), ac);
  s_header_color = palette_altitude(ac->alt_10ft, ac->flags);

  char scratch[40];
  char value[40];

  // What the phone has told us about this particular aircraft. Absent until the
  // answer to comm_request_detail() lands, which is why these rows fill in a
  // moment after the rest rather than with them.
  const AircraftDetail *extra = model_detail();
  bool have_extra = (extra->icao == s_icao);

  if (have_extra && extra->desc[0] != '\0') {
    prv_add_row("MODEL", extra->desc);
  }
  if (have_extra && extra->operator_name[0] != '\0') {
    prv_add_row("OPERATOR", extra->operator_name);
  }

  units_format_altitude(scratch, sizeof(scratch), ac->alt_10ft, ac->flags);
  prv_add_row("ALT", scratch);

  if ((ac->flags & AcFlagVertRateValid) && ac->vert_rate_fpm != 0) {
    snprintf(value, sizeof(value), "%+d fpm", (int)ac->vert_rate_fpm);
    prv_add_row("CLIMB", value);
  }

  // The altitude dialled into the autopilot, which tells you where a climbing
  // or descending aircraft is actually headed.
  if (have_extra && extra->has_selected_alt) {
    units_format_altitude(scratch, sizeof(scratch), extra->selected_alt_10ft, AcFlagAltValid);
    prv_add_row("CLEARED", scratch);
  }

  if (ac->flags & AcFlagSpeedValid) {
    snprintf(value, sizeof(value), "%d kt", (int)ac->gs_kt);
  } else {
    snprintf(value, sizeof(value), "--");
  }
  prv_add_row("SPEED", value);

  if (ac->flags & AcFlagTrackValid) {
    snprintf(value, sizeof(value), "%03d°", (int)ac->track_deg);
  } else {
    snprintf(value, sizeof(value), "--");
  }
  prv_add_row("TRACK", value);

  char distance[16];
  units_format_distance(distance, sizeof(distance), ac->dist_dam, settings->units);
  snprintf(value, sizeof(value), "%s at %03d°", distance, (int)ac->bearing_deg);
  prv_add_row("RANGE", value);

  units_copy_padded(scratch, sizeof(scratch), ac->reg, AC_REG_LEN);
  prv_add_row("REG", scratch[0] ? scratch : "--");

  units_copy_padded(scratch, sizeof(scratch), ac->type, AC_TYPE_LEN);
  prv_add_row("TYPE", scratch[0] ? scratch : "--");

  if (have_extra && extra->year != 0) {
    snprintf(value, sizeof(value), "%d", (int)extra->year);
    prv_add_row("BUILT", value);
  }

  if (ac->flags & AcFlagSquawkValid) {
    snprintf(value, sizeof(value), "%04d", (int)ac->squawk);
    prv_add_row("SQUAWK", value);
  }

  snprintf(value, sizeof(value), "%06lX", (unsigned long)ac->icao);
  prv_add_row("ICAO", value);

  // Worth knowing on your own receiver: a multilaterated position is a good
  // deal rougher than one the aircraft broadcast itself.
  if (have_extra && extra->source != SourceUnknown) {
    prv_add_row("SOURCE", prv_source_name(extra->source));
  }
  if (have_extra && extra->rssi_dbm != 0) {
    snprintf(value, sizeof(value), "%d dBm", (int)extra->rssi_dbm);
    prv_add_row("SIGNAL", value);
  }

  snprintf(value, sizeof(value), "%d.%ds ago", (int)(ac->age_ds / 10), (int)(ac->age_ds % 10));
  prv_add_row("SEEN", value);
}

// Most rows read best as a label on the left and its value on the right. Some
// values are simply too long for that - an operator's full registered name runs
// to twenty-odd characters - and squeezing one in would either clip it or run
// it back over its own label. Those get the label on one line and the value
// wrapped underneath, across the full width.
//
// Measured rather than decided per field, so it holds for whatever a receiver
// happens to serve and on a 144 pixel screen as well as a 200 pixel one.

#define LABEL_GAP 8

static int16_t prv_value_height(const char *value, GFont value_font, int16_t width) {
  GSize size = graphics_text_layout_get_content_size(
      value, value_font, GRect(0, 0, width, 200), GTextOverflowModeWordWrap,
      GTextAlignmentLeft);
  return size.h;
}

static bool prv_row_stacks(const DetailRow *row, GFont label_font, GFont value_font,
                           int16_t width) {
  if (row->label[0] == '\0') {
    return false;
  }
  GRect measure = GRect(0, 0, width, 100);
  GSize label = graphics_text_layout_get_content_size(row->label, label_font, measure,
                                                      GTextOverflowModeTrailingEllipsis,
                                                      GTextAlignmentLeft);
  GSize value = graphics_text_layout_get_content_size(row->value, value_font, measure,
                                                      GTextOverflowModeTrailingEllipsis,
                                                      GTextAlignmentLeft);
  return label.w + LABEL_GAP + value.w > width;
}

static int16_t prv_row_height(const DetailRow *row, GFont label_font, GFont value_font,
                              int16_t width) {
  if (!prv_row_stacks(row, label_font, value_font, width)) {
    return ROW_H;
  }
  return LABEL_LINE_H + prv_value_height(row->value, value_font, width) + 2;
}

static int16_t prv_content_height(int16_t width) {
  GFont label_font = fonts_get_system_font(LABEL_FONT);
  GFont value_font = fonts_get_system_font(VALUE_FONT);
  int16_t text_width = width - 2 * SIDE_INSET;

  int16_t height = HEADER_H;
  for (int i = 0; i < s_row_count; i++) {
    height += prv_row_height(&s_rows[i], label_font, value_font, text_width);
  }
  return height + 6;
}

static void prv_content_update(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  GFont label_font = fonts_get_system_font(LABEL_FONT);
  GFont value_font = fonts_get_system_font(VALUE_FONT);
  int16_t text_width = bounds.size.w - 2 * SIDE_INSET;

  graphics_context_set_text_color(ctx, s_header_color);
  graphics_draw_text(ctx, s_header, fonts_get_system_font(HEADER_FONT),
                     GRect(SIDE_INSET, -3, text_width, HEADER_H),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_context_set_stroke_color(ctx, s_header_color);
  graphics_draw_line(ctx, GPoint(SIDE_INSET, HEADER_H - 3),
                     GPoint(bounds.size.w - SIDE_INSET, HEADER_H - 3));

  int16_t y = HEADER_H;
  for (int i = 0; i < s_row_count; i++) {
    const DetailRow *row = &s_rows[i];
    bool stacked = prv_row_stacks(row, label_font, value_font, text_width);

    graphics_context_set_text_color(ctx, palette_label_dim());
    graphics_draw_text(ctx, row->label, label_font,
                       GRect(SIDE_INSET, y + (stacked ? 0 : 2), text_width, ROW_H),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

    graphics_context_set_text_color(ctx, palette_label());
    if (stacked) {
      graphics_draw_text(ctx, row->value, value_font,
                         GRect(SIDE_INSET, y + LABEL_LINE_H - 4, text_width,
                               prv_value_height(row->value, value_font, text_width) + 4),
                         GTextOverflowModeWordWrap, GTextAlignmentLeft, NULL);
    } else {
      graphics_draw_text(ctx, row->value, value_font, GRect(SIDE_INSET, y - 2, text_width, ROW_H),
                         GTextOverflowModeTrailingEllipsis, GTextAlignmentRight, NULL);
    }

    y += prv_row_height(row, label_font, value_font, text_width);
  }
}

static void prv_resize_content(void) {
  GRect bounds = layer_get_bounds(scroll_layer_get_layer(s_scroll));
  int16_t height = prv_content_height(bounds.size.w);
  if (height < bounds.size.h) {
    height = bounds.size.h;
  }
  layer_set_frame(s_content, GRect(0, 0, bounds.size.w, height));
  scroll_layer_set_content_size(s_scroll, GSize(bounds.size.w, height));
}

static void prv_model_updated(void) {
  if (!s_content) {
    return;
  }
  // The content layer draws text straight onto the window's own background, so
  // a theme arriving from the phone has to be picked up here as well.
  window_set_background_color(s_window, palette_background());
  prv_rebuild();
  prv_resize_content();
  layer_mark_dirty(s_content);
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  s_scroll = scroll_layer_create(bounds);
  scroll_layer_set_click_config_onto_window(s_scroll, window);
  scroll_layer_set_shadow_hidden(s_scroll, true);

  s_content = layer_create(bounds);
  layer_set_update_proc(s_content, prv_content_update);
  scroll_layer_add_child(s_scroll, s_content);
  layer_add_child(root, scroll_layer_get_layer(s_scroll));

  comm_request_detail(s_icao);
  prv_rebuild();
  prv_resize_content();
  model_subscribe(prv_model_updated);
}

static void prv_window_unload(Window *window) {
  model_unsubscribe(prv_model_updated);
  layer_destroy(s_content);
  s_content = NULL;
  scroll_layer_destroy(s_scroll);
  window_destroy(s_window);
  s_window = NULL;
}

void detail_window_push(uint32_t icao) {
  s_icao = icao;
  s_window = window_create();
  window_set_background_color(s_window, palette_background());
  window_set_window_handlers(s_window, (WindowHandlers){
                                           .load = prv_window_load,
                                           .unload = prv_window_unload,
                                       });
  window_stack_push(s_window, true);
}
