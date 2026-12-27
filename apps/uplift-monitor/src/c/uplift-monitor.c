#include <pebble.h>

// Raise the key when Progress changes, because it is saved as is.
#define PERSIST_KEY_PROGRESS 2
#define MARGIN 8
#define RING_SIZE 112
#define RING_WIDTH 13
#define INBOX_SIZE 128
#define OUTBOX_SIZE 64

typedef struct {
  int32_t files_done;
  int32_t files_total;
  int32_t lines_done_percent;
  int32_t average;  // in hundredths
  int32_t fetched_at;
} Progress;

static Window *s_window;
static Layer *s_canvas;
static Progress s_progress;
static char s_status[32];

static void prv_draw_text(GContext *ctx, const char *text, const char *font_key, GRect box,
                          GTextAlignment alignment, GColor color) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(font_key), box,
                     GTextOverflowModeTrailingEllipsis, alignment, NULL);
}

static void prv_format_age(char *buffer, size_t size, int32_t then) {
  int minutes = (time(NULL) - then) / 60;
  if (minutes < 1) {
    snprintf(buffer, size, "Fetched just now");
  } else if (minutes < 60) {
    snprintf(buffer, size, "Fetched %d min ago", minutes);
  } else if (minutes < 48 * 60) {
    snprintf(buffer, size, "Fetched %d h ago", minutes / 60);
  } else {
    snprintf(buffer, size, "Fetched %d days ago", minutes / (24 * 60));
  }
}

static void prv_draw_ring(GContext *ctx, GRect box, int percent) {
  char text[8];
  graphics_context_set_fill_color(ctx, GColorDarkGray);
  graphics_fill_radial(ctx, box, GOvalScaleModeFitCircle, RING_WIDTH, 0, TRIG_MAX_ANGLE);
  graphics_context_set_fill_color(ctx, GColorMalachite);
  graphics_fill_radial(ctx, box, GOvalScaleModeFitCircle, RING_WIDTH, 0,
                       TRIG_MAX_ANGLE * percent / 100);

  snprintf(text, sizeof(text), "%d%%", percent);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_28_BOLD,
                GRect(box.origin.x, box.origin.y + 28, box.size.w, 32), GTextAlignmentCenter,
                GColorWhite);
  prv_draw_text(ctx, "at 10", FONT_KEY_GOTHIC_18,
                GRect(box.origin.x, box.origin.y + 56, box.size.w, 24), GTextAlignmentCenter,
                GColorLightGray);
}

static void prv_draw_progress(GContext *ctx, GRect bounds) {
  char text[32];
  int w = bounds.size.w - 2 * MARGIN;
  GRect ring = GRect((bounds.size.w - RING_SIZE) / 2, 34, RING_SIZE, RING_SIZE);
  int y = ring.origin.y + RING_SIZE;

  prv_draw_ring(ctx, ring, s_progress.lines_done_percent);

  snprintf(text, sizeof(text), "%d of %d files", (int)s_progress.files_done,
           (int)s_progress.files_total);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_24_BOLD, GRect(MARGIN, y, w, 28),
                GTextAlignmentCenter, GColorMalachite);
  snprintf(text, sizeof(text), "Average %d.%02d", (int)s_progress.average / 100,
           (int)s_progress.average % 100);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18, GRect(MARGIN, y + 27, w, 24),
                GTextAlignmentCenter, GColorWhite);
}

static void prv_draw_canvas(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  int w = bounds.size.w - 2 * MARGIN;
  char footer[32] = "";

  prv_draw_text(ctx, "GTA3 Uplift", FONT_KEY_GOTHIC_24_BOLD, GRect(MARGIN, 0, w, 30),
                GTextAlignmentCenter, GColorChromeYellow);
  if (s_progress.fetched_at) {
    prv_draw_progress(ctx, bounds);
    prv_format_age(footer, sizeof(footer), s_progress.fetched_at);
  }
  prv_draw_text(ctx, s_status[0] ? s_status : footer, FONT_KEY_GOTHIC_18,
                GRect(MARGIN, bounds.size.h - 26, w, 24), GTextAlignmentCenter, GColorLightGray);
}

static void prv_set_status(const char *status) {
  snprintf(s_status, sizeof(s_status), "%s", status);
  layer_mark_dirty(s_canvas);
}

static void prv_read_int(DictionaryIterator *message, uint32_t key, int32_t *value) {
  Tuple *tuple = dict_find(message, key);
  if (tuple) {
    *value = tuple->value->int32;
  }
}

static void prv_inbox_received(DictionaryIterator *message, void *context) {
  Tuple *error = dict_find(message, MESSAGE_KEY_ERROR);
  if (error) {
    prv_set_status(error->value->cstring);
    return;
  }
  prv_read_int(message, MESSAGE_KEY_FILES_DONE, &s_progress.files_done);
  prv_read_int(message, MESSAGE_KEY_FILES_TOTAL, &s_progress.files_total);
  prv_read_int(message, MESSAGE_KEY_LINES_DONE_PERCENT, &s_progress.lines_done_percent);
  prv_read_int(message, MESSAGE_KEY_AVERAGE, &s_progress.average);
  prv_read_int(message, MESSAGE_KEY_FETCHED_AT, &s_progress.fetched_at);
  persist_write_data(PERSIST_KEY_PROGRESS, &s_progress, sizeof(s_progress));
  prv_set_status("");
}

static void prv_inbox_dropped(AppMessageResult reason, void *context) {
  prv_set_status("Message lost, try again");
}

static void prv_outbox_failed(DictionaryIterator *message, AppMessageResult reason,
                              void *context) {
  prv_set_status("Phone not reached");
}

static void prv_select_handler(ClickRecognizerRef recognizer, void *context) {
  DictionaryIterator *message;
  if (app_message_outbox_begin(&message) != APP_MSG_OK) {
    return;
  }
  dict_write_uint8(message, MESSAGE_KEY_REFRESH, 1);
  prv_set_status(app_message_outbox_send() == APP_MSG_OK ? "Updating..." : "Phone not reached");
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_handler);
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, prv_draw_canvas);
  layer_add_child(root, s_canvas);
}

static void prv_window_unload(Window *window) {
  layer_destroy(s_canvas);
}

static void prv_init(void) {
  // The last numbers are shown until the phone sends new ones.
  persist_read_data(PERSIST_KEY_PROGRESS, &s_progress, sizeof(s_progress));
  snprintf(s_status, sizeof(s_status), "Updating...");

  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_click_config_provider(s_window, prv_click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);

  app_message_register_inbox_received(prv_inbox_received);
  app_message_register_inbox_dropped(prv_inbox_dropped);
  app_message_register_outbox_failed(prv_outbox_failed);
  app_message_open(INBOX_SIZE, OUTBOX_SIZE);
}

static void prv_deinit(void) {
  window_destroy(s_window);
}

int main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}
