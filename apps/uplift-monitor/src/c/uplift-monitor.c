#include <pebble.h>

// Raise the keys when Progress or the text of the lowest files change: they are saved as is.
#define PERSIST_KEY_PROGRESS 3
#define PERSIST_KEY_LOWEST 4
#define MARGIN 8
#define CONTENT_TOP 34
#define RING_SIZE 112
#define RING_WIDTH 13
#define CHART_TOP 78
#define CHART_HEIGHT 84
#define MAX_TREND_POINTS 40
#define TREND_UNIT_S 600
#define GROUP_COUNT 4
#define INBOX_SIZE 640
#define OUTBOX_SIZE 64

typedef enum { PAGE_PROGRESS, PAGE_TREND, PAGE_GROUPS, PAGE_LOWEST, PAGE_COUNT } Page;

typedef struct {
  uint16_t time;     // in units of TREND_UNIT_S since the start of the trend
  uint16_t average;  // in hundredths
} TrendPoint;

// Must stay below PERSIST_DATA_MAX_LENGTH.
typedef struct {
  int32_t files_done;
  int32_t files_total;
  int32_t lines_done_percent;
  int32_t average;  // in hundredths
  int32_t analyzed_at;
  int32_t trend_start;
  int32_t trend_count;
  uint16_t groups_now[GROUP_COUNT];  // at 10, 9 or more, 4 or more, below 4
  uint16_t groups_start[GROUP_COUNT];
  TrendPoint trend[MAX_TREND_POINTS];
} Progress;

static Window *s_window;
static Layer *s_canvas;
static Progress s_progress;
static char s_status[32];
static char s_lowest[200];
static Page s_page;

static void prv_draw_text(GContext *ctx, const char *text, const char *font_key, GRect box,
                          GTextAlignment alignment, GColor color) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(font_key), box,
                     GTextOverflowModeTrailingEllipsis, alignment, NULL);
}

static void prv_format_age(char *buffer, size_t size, int32_t then) {
  int minutes = (time(NULL) - then) / 60;
  if (minutes < 1) {
    snprintf(buffer, size, "Analyzed just now");
  } else if (minutes < 60) {
    snprintf(buffer, size, "Analyzed %d min ago", minutes);
  } else if (minutes < 48 * 60) {
    snprintf(buffer, size, "Analyzed %d h ago", minutes / 60);
  } else {
    snprintf(buffer, size, "Analyzed %d days ago", minutes / (24 * 60));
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
  GRect ring = GRect((bounds.size.w - RING_SIZE) / 2, CONTENT_TOP, RING_SIZE, RING_SIZE);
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

static int prv_chart_y(int average) {
  return CHART_TOP + (1000 - average) * CHART_HEIGHT / 900;  // from 10 down to 1
}

static void prv_draw_chart(GContext *ctx, GRect bounds) {
  const TrendPoint *points = s_progress.trend;
  int count = s_progress.trend_count;
  int w = bounds.size.w - 2 * MARGIN;
  int bottom = CHART_TOP + CHART_HEIGHT;
  int duration = points[count - 1].time;

  graphics_context_set_stroke_color(ctx, GColorMalachite);
  for (int x = 0, i = 0; x < w; x++) {
    int time = duration * x / (w - 1);
    while (i < count - 2 && points[i + 1].time < time) {
      i++;
    }
    int span = points[i + 1].time - points[i].time;
    int rise = points[i + 1].average - points[i].average;
    int average = points[i].average + (span ? rise * (time - points[i].time) / span : rise);
    graphics_draw_line(ctx, GPoint(MARGIN + x, prv_chart_y(average)), GPoint(MARGIN + x, bottom));
  }

  graphics_context_set_stroke_color(ctx, GColorChromeYellow);
  for (int x = 0; x < w; x += 8) {
    graphics_draw_line(ctx, GPoint(MARGIN + x, CHART_TOP), GPoint(MARGIN + x + 4, CHART_TOP));
  }
}

static void prv_draw_trend_page(GContext *ctx, GRect bounds) {
  char text[32];
  int count = s_progress.trend_count;
  int w = bounds.size.w - 2 * MARGIN;
  if (count < 2) {
    prv_draw_text(ctx, "The trend is still being fetched", FONT_KEY_GOTHIC_24,
                  GRect(MARGIN, 80, w, 60), GTextAlignmentCenter, GColorWhite);
    return;
  }

  const TrendPoint *points = s_progress.trend;
  GRect top = GRect(MARGIN, CONTENT_TOP - 4, w, 34);
  snprintf(text, sizeof(text), "%d.%02d", points[count - 1].average / 100,
           points[count - 1].average % 100);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_28_BOLD, top, GTextAlignmentLeft, GColorWhite);
  top.origin.y += 8;
  snprintf(text, sizeof(text), "from %d.%02d", points[0].average / 100, points[0].average % 100);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18, top, GTextAlignmentRight, GColorLightGray);
  prv_draw_text(ctx, "10", FONT_KEY_GOTHIC_14, GRect(MARGIN, CHART_TOP - 17, w, 16),
                GTextAlignmentLeft, GColorChromeYellow);

  prv_draw_chart(ctx, bounds);

  GRect axis = GRect(MARGIN, CHART_TOP + CHART_HEIGHT - 1, w, 18);
  time_t start = s_progress.trend_start;
  time_t end = start + points[count - 1].time * TREND_UNIT_S;
  strftime(text, sizeof(text), "%d %b", localtime(&start));
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_14, axis, GTextAlignmentLeft, GColorLightGray);
  strftime(text, sizeof(text), "%d %b", localtime(&end));
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_14, axis, GTextAlignmentRight, GColorLightGray);

  int change = points[count - 1].average - points[count - 2].average;
  snprintf(text, sizeof(text), "Latest change %c%d.%02d", change < 0 ? '-' : '+',
           abs(change) / 100, abs(change) % 100);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18_BOLD, GRect(MARGIN, axis.origin.y + 14, w, 24),
                GTextAlignmentCenter, GColorWhite);
}

static GColor prv_group_color(int group) {
  switch (group) {
    case 0:
      return GColorMalachite;
    case 1:
      return GColorSpringBud;
    case 2:
      return GColorChromeYellow;
    default:
      return GColorSunsetOrange;
  }
}

static void prv_draw_groups_bar(GContext *ctx, const char *label, const uint16_t *groups,
                                GRect box) {
  char text[32];
  int total = 0;
  for (int i = 0; i < GROUP_COUNT; i++) {
    total += groups[i];
  }
  if (!total) {
    return;
  }
  snprintf(text, sizeof(text), "%s: %d files", label, total);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18, GRect(box.origin.x, box.origin.y, box.size.w, 22),
                GTextAlignmentLeft, GColorWhite);
  int before = 0;
  for (int i = 0; i < GROUP_COUNT; i++) {
    int left = box.size.w * before / total;
    before += groups[i];
    int right = box.size.w * before / total;
    graphics_context_set_fill_color(ctx, prv_group_color(i));
    graphics_fill_rect(ctx, GRect(box.origin.x + left, box.origin.y + 23, right - left, 14), 0,
                       GCornerNone);
  }
}

static void prv_draw_groups_page(GContext *ctx, GRect bounds) {
  static const char *const labels[GROUP_COUNT] = { "At 10", "9 to 10", "4 to 9", "Below 4" };
  char text[16];
  int w = bounds.size.w - 2 * MARGIN;
  prv_draw_groups_bar(ctx, "Start", s_progress.groups_start, GRect(MARGIN, 28, w, 40));
  prv_draw_groups_bar(ctx, "Now", s_progress.groups_now, GRect(MARGIN, 67, w, 40));

  for (int i = 0; i < GROUP_COUNT; i++) {
    int y = 110 + i * 22;
    graphics_context_set_fill_color(ctx, prv_group_color(i));
    graphics_fill_rect(ctx, GRect(MARGIN, y + 7, 12, 12), 2, GCornersAll);
    prv_draw_text(ctx, labels[i], FONT_KEY_GOTHIC_18, GRect(MARGIN + 20, y, 80, 22),
                  GTextAlignmentLeft, GColorWhite);
    snprintf(text, sizeof(text), "%d", s_progress.groups_start[i]);
    prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18, GRect(MARGIN + 90, y, 42, 22),
                  GTextAlignmentRight, GColorLightGray);
    snprintf(text, sizeof(text), "%d", s_progress.groups_now[i]);
    prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18_BOLD, GRect(MARGIN + 136, y, w - 136, 22),
                  GTextAlignmentRight, GColorWhite);
  }
}

static void prv_draw_lowest_page(GContext *ctx, GRect bounds) {
  const int row_height = 32;
  const int score_width = 36;
  int w = bounds.size.w - 2 * MARGIN;
  int y = CONTENT_TOP;
  const char *line = s_lowest;
  if (!*line) {
    prv_draw_text(ctx, "Every file is at 10!", FONT_KEY_GOTHIC_24_BOLD, GRect(MARGIN, 80, w, 60),
                  GTextAlignmentCenter, GColorMalachite);
    return;
  }
  // Each line is a score, a space and a file name.
  while (*line) {
    char row[48];
    size_t length = strcspn(line, "\n");
    snprintf(row, sizeof(row), "%.*s", (int)length, line);
    char *name = strchr(row, ' ');
    if (name) {
      *name++ = '\0';
      prv_draw_text(ctx, row, FONT_KEY_GOTHIC_24_BOLD, GRect(MARGIN, y - 4, score_width, 28),
                    GTextAlignmentLeft, prv_group_color(row[1] == '.' && row[0] < '4' ? 3 : 2));
      prv_draw_text(ctx, name, FONT_KEY_GOTHIC_18,
                    GRect(MARGIN + score_width, y, w - score_width, 22), GTextAlignmentLeft,
                    GColorWhite);
    }
    y += row_height;
    line += length;
    if (*line) {
      line++;
    }
  }
}

static void prv_draw_canvas(Layer *layer, GContext *ctx) {
  static const char *const titles[PAGE_COUNT] = { "GTA3 Uplift", "Trend", "Files", "Lowest" };
  GRect bounds = layer_get_bounds(layer);
  int w = bounds.size.w - 2 * MARGIN;
  char text[32];

  prv_draw_text(ctx, titles[s_page], FONT_KEY_GOTHIC_24_BOLD, GRect(MARGIN, 0, w, 30),
                GTextAlignmentLeft, GColorChromeYellow);
  snprintf(text, sizeof(text), "%d/%d", s_page + 1, PAGE_COUNT);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18, GRect(MARGIN, 4, w, 24), GTextAlignmentRight,
                GColorLightGray);

  text[0] = '\0';
  if (s_progress.analyzed_at) {
    switch (s_page) {
      case PAGE_TREND:
        prv_draw_trend_page(ctx, bounds);
        break;
      case PAGE_GROUPS:
        prv_draw_groups_page(ctx, bounds);
        break;
      case PAGE_LOWEST:
        prv_draw_lowest_page(ctx, bounds);
        break;
      default:
        prv_draw_progress(ctx, bounds);
    }
    prv_format_age(text, sizeof(text), s_progress.analyzed_at);
  }
  prv_draw_text(ctx, s_status[0] ? s_status : text, FONT_KEY_GOTHIC_18,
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

// Copies up to size bytes, and returns how many. Both the phone and the watch are little-endian.
static size_t prv_read_bytes(DictionaryIterator *message, uint32_t key, void *value, size_t size) {
  Tuple *tuple = dict_find(message, key);
  if (!tuple) {
    return 0;
  }
  size_t length = tuple->length < size ? tuple->length : size;
  memcpy(value, tuple->value->data, length);
  return length;
}

static void prv_inbox_received(DictionaryIterator *message, void *context) {
  Tuple *error = dict_find(message, MESSAGE_KEY_ERROR);
  if (error) {
    prv_set_status(error->value->cstring);
    return;
  }
  // The current numbers and the trend come in separate messages.
  prv_read_int(message, MESSAGE_KEY_FILES_DONE, &s_progress.files_done);
  prv_read_int(message, MESSAGE_KEY_FILES_TOTAL, &s_progress.files_total);
  prv_read_int(message, MESSAGE_KEY_LINES_DONE_PERCENT, &s_progress.lines_done_percent);
  prv_read_int(message, MESSAGE_KEY_AVERAGE, &s_progress.average);
  prv_read_int(message, MESSAGE_KEY_ANALYZED_AT, &s_progress.analyzed_at);
  prv_read_int(message, MESSAGE_KEY_TREND_START, &s_progress.trend_start);
  prv_read_bytes(message, MESSAGE_KEY_GROUPS_NOW, s_progress.groups_now,
                 sizeof(s_progress.groups_now));
  prv_read_bytes(message, MESSAGE_KEY_GROUPS_START, s_progress.groups_start,
                 sizeof(s_progress.groups_start));
  size_t trend_size = prv_read_bytes(message, MESSAGE_KEY_TREND, s_progress.trend,
                                     sizeof(s_progress.trend));
  if (trend_size) {
    s_progress.trend_count = trend_size / sizeof(TrendPoint);
  }
  persist_write_data(PERSIST_KEY_PROGRESS, &s_progress, sizeof(s_progress));

  Tuple *lowest = dict_find(message, MESSAGE_KEY_LOWEST);
  if (lowest) {
    snprintf(s_lowest, sizeof(s_lowest), "%s", lowest->value->cstring);
    persist_write_string(PERSIST_KEY_LOWEST, s_lowest);
  }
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

static void prv_up_handler(ClickRecognizerRef recognizer, void *context) {
  s_page = (s_page + PAGE_COUNT - 1) % PAGE_COUNT;
  layer_mark_dirty(s_canvas);
}

static void prv_down_handler(ClickRecognizerRef recognizer, void *context) {
  s_page = (s_page + 1) % PAGE_COUNT;
  layer_mark_dirty(s_canvas);
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_up_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_down_handler);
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
  persist_read_string(PERSIST_KEY_LOWEST, s_lowest, sizeof(s_lowest));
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
