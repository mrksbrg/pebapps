#include <pebble.h>

#define TIME_HEIGHT 70
#define DATE_HEIGHT 34

static Window *s_window;
static TextLayer *s_time_layer;
static TextLayer *s_date_layer;

static void prv_update_time(struct tm *now) {
  // TextLayer keeps a pointer to the text, so the buffers must be static.
  static char s_time_text[8];
  static char s_date_text[16];

  strftime(s_time_text, sizeof(s_time_text), clock_is_24h_style() ? "%H:%M" : "%I:%M", now);
  strftime(s_date_text, sizeof(s_date_text), "%a %d %b", now);

  text_layer_set_text(s_time_layer, s_time_text);
  text_layer_set_text(s_date_layer, s_date_text);
}

static void prv_tick_handler(struct tm *now, TimeUnits units_changed) {
  prv_update_time(now);
}

static TextLayer *prv_add_text_layer(Layer *parent, GRect frame, const char *font_key,
                                     GColor color) {
  TextLayer *layer = text_layer_create(frame);
  text_layer_set_background_color(layer, GColorClear);
  text_layer_set_text_color(layer, color);
  text_layer_set_font(layer, fonts_get_system_font(font_key));
  text_layer_set_text_alignment(layer, GTextAlignmentCenter);
  layer_add_child(parent, text_layer_get_layer(layer));
  return layer;
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  int top = (bounds.size.h - TIME_HEIGHT - DATE_HEIGHT) / 2;

  s_time_layer = prv_add_text_layer(root, GRect(0, top, bounds.size.w, TIME_HEIGHT),
                                    FONT_KEY_LECO_60_NUMBERS_AM_PM, GColorWhite);
  s_date_layer = prv_add_text_layer(root, GRect(0, top + TIME_HEIGHT, bounds.size.w, DATE_HEIGHT),
                                    FONT_KEY_GOTHIC_28, GColorChromeYellow);

  time_t now = time(NULL);
  prv_update_time(localtime(&now));
}

static void prv_window_unload(Window *window) {
  text_layer_destroy(s_time_layer);
  text_layer_destroy(s_date_layer);
}

static void prv_init(void) {
  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
}

static void prv_deinit(void) {
  tick_timer_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}
