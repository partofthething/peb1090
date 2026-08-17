#include "list_window.h"

#include "detail_window.h"
#include "palette.h"
#include "units.h"

static Window *s_window;
static MenuLayer *s_menu;

static uint16_t prv_num_rows(MenuLayer *menu, uint16_t section, void *context) {
  uint8_t count = model_feed()->count;
  return count > 0 ? count : 1;
}

// Re-read on every update, not just on load, so a theme sent from the phone
// lands on a list that is already open.
static void prv_apply_theme(void) {
  window_set_background_color(s_window, palette_background());
  menu_layer_set_normal_colors(s_menu, palette_background(), palette_label());
  menu_layer_set_highlight_colors(s_menu, palette_selection(), palette_selection_label());
}

static void prv_draw_row(GContext *ctx, const Layer *cell, MenuIndex *index, void *context) {
  FeedSnapshot *feed = model_feed();
  if (feed->count == 0) {
    menu_cell_basic_draw(ctx, cell, "No aircraft", "Nothing in range", NULL);
    return;
  }

  const Aircraft *ac = &feed->aircraft[index->row];
  Settings *settings = model_settings();

  char title[AC_FLIGHT_LEN + 1];
  units_format_ident(title, sizeof(title), ac);

  char distance[12];
  char altitude[12];
  units_format_distance(distance, sizeof(distance), ac->dist_dam, settings->units);
  units_format_altitude_short(altitude, sizeof(altitude), ac->alt_10ft, ac->flags);

  char subtitle[36];
  if (ac->flags & AcFlagSpeedValid) {
    snprintf(subtitle, sizeof(subtitle), "%s  %s  %dkt", distance, altitude, (int)ac->gs_kt);
  } else {
    snprintf(subtitle, sizeof(subtitle), "%s  %s", distance, altitude);
  }

  menu_cell_basic_draw(ctx, cell, title, subtitle, NULL);
}

static void prv_select_row(MenuLayer *menu, MenuIndex *index, void *context) {
  FeedSnapshot *feed = model_feed();
  if (index->row < feed->count) {
    detail_window_push(feed->aircraft[index->row].icao);
  }
}

static void prv_model_updated(void) {
  if (s_menu) {
    prv_apply_theme();
    menu_layer_reload_data(s_menu);
  }
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_menu, NULL,
                           (MenuLayerCallbacks){
                               .get_num_rows = prv_num_rows,
                               .draw_row = prv_draw_row,
                               .select_click = prv_select_row,
                           });
  menu_layer_set_click_config_onto_window(s_menu, window);
  prv_apply_theme();
  layer_add_child(root, menu_layer_get_layer(s_menu));
  model_subscribe(prv_model_updated);
}

static void prv_window_unload(Window *window) {
  model_unsubscribe(prv_model_updated);
  menu_layer_destroy(s_menu);
  s_menu = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

void list_window_push(void) {
  s_window = window_create();
  window_set_background_color(s_window, palette_background());
  window_set_window_handlers(s_window, (WindowHandlers){
                                           .load = prv_window_load,
                                           .unload = prv_window_unload,
                                       });
#if defined(PBL_TOUCH)
  // A menu is exactly what the system touch bridge is for, so opt in here.
  app_touch_navigation_enable(true);
#endif
  window_stack_push(s_window, true);
}
