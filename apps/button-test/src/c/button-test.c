#include <pebble.h>

#define PERSIST_KEY_COUNT 1
#define COUNT_LIMIT 999
#define REPEAT_INTERVAL_MS 150
#define TITLE_HEIGHT 34
#define COUNT_HEIGHT 54
#define HINT_HEIGHT 60
#define MARGIN 8

static Window *s_window;
static TextLayer *s_title_layer;
static TextLayer *s_count_layer;
static TextLayer *s_hint_layer;
static int s_count;
static int s_color_index;

static void prv_update_count(void) {
  // TextLayer keeps a pointer to the text, so the buffer must be static.
  static char s_count_text[8];
  snprintf(s_count_text, sizeof(s_count_text), "%d", s_count);
  text_layer_set_text(s_count_layer, s_count_text);
}

static void prv_up_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_count < COUNT_LIMIT) {
    s_count++;
    prv_update_count();
  }
}

static void prv_down_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_count > -COUNT_LIMIT) {
    s_count--;
    prv_update_count();
  }
}

static void prv_select_handler(ClickRecognizerRef recognizer, void *context) {
  const GColor colors[] = { GColorOxfordBlue, GColorDarkGreen, GColorBulgarianRose };
  s_color_index = (s_color_index + 1) % ARRAY_LENGTH(colors);
  window_set_background_color(s_window, colors[s_color_index]);
  vibes_short_pulse();
}

static void prv_click_config_provider(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, REPEAT_INTERVAL_MS, prv_up_handler);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, REPEAT_INTERVAL_MS, prv_down_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_handler);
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
  int w = bounds.size.w;
  int h = bounds.size.h;

  s_title_layer = prv_add_text_layer(root, GRect(0, MARGIN, w, TITLE_HEIGHT),
                                     FONT_KEY_GOTHIC_28_BOLD, GColorChromeYellow);
  s_count_layer = prv_add_text_layer(root, GRect(0, (h - COUNT_HEIGHT) / 2, w, COUNT_HEIGHT),
                                     FONT_KEY_BITHAM_42_BOLD, GColorWhite);
  s_hint_layer = prv_add_text_layer(root, GRect(0, h - HINT_HEIGHT - MARGIN, w, HINT_HEIGHT),
                                    FONT_KEY_GOTHIC_24, GColorWhite);

  text_layer_set_text(s_title_layer, "Button Test");
  text_layer_set_text(s_hint_layer, "Up/Down: count\nSelect: buzz");
  prv_update_count();
}

static void prv_window_unload(Window *window) {
  text_layer_destroy(s_title_layer);
  text_layer_destroy(s_count_layer);
  text_layer_destroy(s_hint_layer);
}

static void prv_init(void) {
  // Returns 0 when nothing has been saved yet.
  s_count = persist_read_int(PERSIST_KEY_COUNT);

  s_window = window_create();
  window_set_background_color(s_window, GColorOxfordBlue);
  window_set_click_config_provider(s_window, prv_click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);
}

static void prv_deinit(void) {
  persist_write_int(PERSIST_KEY_COUNT, s_count);
  window_destroy(s_window);
}

int main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}
