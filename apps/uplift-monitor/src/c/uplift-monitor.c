#include <pebble.h>

// Raise the keys when Progress or the text of the lowest files change: they are saved as is.
#define PERSIST_KEY_PROGRESS 3
#define PERSIST_KEY_LOWEST 4
#define PERSIST_KEY_MACHINES 5
#define PERSIST_KEY_MACHINES_AT 6
#define PERSIST_KEY_MILESTONE 7
#define PERSIST_KEY_BLOCKED_SEEN 8
#define PERSIST_KEY_SMELLS 9
#define PERSIST_KEY_TOP_SMELLS 10
#define PERSIST_KEY_SMELL_MILESTONE 11
#define MARGIN 8
#define CONTENT_TOP 34
#define RING_SIZE 112
#define RING_WIDTH 13
#define MAX_TREND_POINTS 40
#define TREND_UNIT_S 600
#define RECENT_S (2 * 60 * 60)
#define MILESTONE_FILES 10
#define MILESTONE_SMELLS 100
#define DAY_START_HOUR 9  // no checks and no buzzing outside the day
#define DAY_END_HOUR 22
#define CHECK_MINUTES 30
#define MAX_WAKEUPS 8
#define CHECK_TIMEOUT_MS (60 * 1000)
#define ALERT_TIMEOUT_MS (2 * 60 * 1000)
#define GROUP_COUNT 4
#define INBOX_SIZE 640
#define OUTBOX_SIZE 64

typedef enum {
  PAGE_PROGRESS,
  PAGE_SMELLS,
  PAGE_MACHINES,
  PAGE_TREND,
  PAGE_GROUPS,
  PAGE_LOWEST,
  PAGE_COUNT
} Page;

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

typedef struct {
  int32_t now;  // -1 until the phone has sent it
  int32_t trend_count;
  uint16_t trend[MAX_TREND_POINTS];  // at the times of the points in Progress
} Smells;

typedef int (*TrendValue)(int point);

static Window *s_window;
static Layer *s_canvas;
static Progress s_progress;
static Smells s_smells = { .now = -1 };
static char s_top_smells[120];
static char s_status[32];
static char s_lowest[200];
static char s_machines[PERSIST_STRING_MAX_LENGTH];
static int32_t s_machines_at;
static int32_t s_blocked_since;  // when the newest block began, 0 if no machine is blocked
static char s_alert[32];
static AppTimer *s_close_timer;  // set while the app is open only because it woke up by itself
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
    snprintf(buffer, size, "just now");
  } else if (minutes < 60) {
    snprintf(buffer, size, "%d min ago", minutes);
  } else if (minutes < 48 * 60) {
    snprintf(buffer, size, "%d h ago", minutes / 60);
  } else {
    snprintf(buffer, size, "%d days ago", minutes / (24 * 60));
  }
}

static void prv_format_score(char *buffer, size_t size, int score) {
  snprintf(buffer, size, "%d.%02d", score / 100, score % 100);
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

static int prv_average_at(int point) {
  return s_progress.trend[point].average;
}

static int prv_smells_at(int point) {
  return s_smells.trend[point];
}

static void prv_draw_fetching(GContext *ctx, GRect bounds) {
  prv_draw_text(ctx, "The trend is still being fetched", FONT_KEY_GOTHIC_24,
                GRect(MARGIN, 80, bounds.size.w - 2 * MARGIN, 60), GTextAlignmentCenter,
                GColorWhite);
}

// Fills the area under the trend, with the days of the first and last point below it.
static void prv_draw_chart(GContext *ctx, GRect box, int count, TrendValue value_at, int low,
                           int high) {
  const TrendPoint *points = s_progress.trend;
  int bottom = box.origin.y + box.size.h;
  int duration = points[count - 1].time;

  graphics_context_set_stroke_color(ctx, GColorMalachite);
  for (int x = 0, i = 0; x < box.size.w; x++) {
    int time = duration * x / (box.size.w - 1);
    while (i < count - 2 && points[i + 1].time < time) {
      i++;
    }
    int span = points[i + 1].time - points[i].time;
    int rise = value_at(i + 1) - value_at(i);
    int value = value_at(i) + (span ? rise * (time - points[i].time) / span : rise);
    int y = bottom - (value - low) * box.size.h / (high - low);
    graphics_draw_line(ctx, GPoint(box.origin.x + x, y), GPoint(box.origin.x + x, bottom));
  }

  char text[16];
  GRect axis = GRect(box.origin.x, bottom - 1, box.size.w, 18);
  time_t start = s_progress.trend_start;
  time_t end = start + duration * TREND_UNIT_S;
  strftime(text, sizeof(text), "%d %b", localtime(&start));
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_14, axis, GTextAlignmentLeft, GColorLightGray);
  strftime(text, sizeof(text), "%d %b", localtime(&end));
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_14, axis, GTextAlignmentRight, GColorLightGray);
}

// The latest number large on the left, and the first one on the right.
static void prv_draw_from_to(GContext *ctx, GRect bounds, const char *now, const char *start) {
  char text[32];
  GRect box = GRect(MARGIN, CONTENT_TOP - 4, bounds.size.w - 2 * MARGIN, 34);
  prv_draw_text(ctx, now, FONT_KEY_GOTHIC_28_BOLD, box, GTextAlignmentLeft, GColorWhite);
  box.origin.y += 8;
  snprintf(text, sizeof(text), "from %s", start);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18, box, GTextAlignmentRight, GColorLightGray);
}

static void prv_draw_smells_page(GContext *ctx, GRect bounds) {
  int w = bounds.size.w - 2 * MARGIN;
  int count = s_smells.trend_count;
  if (s_smells.now < 0 || count < 2 || count != s_progress.trend_count) {
    prv_draw_fetching(ctx, bounds);
    return;
  }

  char now[16];
  char start[16];
  char text[32];
  snprintf(now, sizeof(now), "%d left", (int)s_smells.now);
  snprintf(start, sizeof(start), "%d", s_smells.trend[0]);
  prv_draw_from_to(ctx, bounds, now, start);

  int high = 1;
  for (int i = 0; i < count; i++) {
    high = s_smells.trend[i] > high ? s_smells.trend[i] : high;
  }
  prv_draw_chart(ctx, GRect(MARGIN, 66, w, 50), count, prv_smells_at, 0, high);

  snprintf(text, sizeof(text), "Latest change %+d",
           s_smells.trend[count - 1] - s_smells.trend[count - 2]);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18_BOLD, GRect(MARGIN, 128, w, 22),
                GTextAlignmentCenter, GColorWhite);

  // Each line is a number, a space and a type of smell.
  int y = 151;
  for (const char *line = s_top_smells; *line; y += 16) {
    char row[48];
    size_t length = strcspn(line, "\n");
    snprintf(row, sizeof(row), "%.*s", (int)length, line);
    char *name = strchr(row, ' ');
    if (name) {
      *name++ = '\0';
      GRect box = GRect(MARGIN, y, w, 16);
      prv_draw_text(ctx, name, FONT_KEY_GOTHIC_14, box, GTextAlignmentLeft, GColorLightGray);
      prv_draw_text(ctx, row, FONT_KEY_GOTHIC_14_BOLD, box, GTextAlignmentRight,
                    GColorChromeYellow);
    }
    line += length;
    if (*line) {
      line++;
    }
  }
}

static void prv_draw_trend_page(GContext *ctx, GRect bounds) {
  const GRect chart = GRect(MARGIN, 78, bounds.size.w - 2 * MARGIN, 84);
  const TrendPoint *points = s_progress.trend;
  int count = s_progress.trend_count;
  if (count < 2) {
    prv_draw_fetching(ctx, bounds);
    return;
  }

  char now[16];
  char start[16];
  char text[32];
  prv_format_score(now, sizeof(now), points[count - 1].average);
  prv_format_score(start, sizeof(start), points[0].average);
  prv_draw_from_to(ctx, bounds, now, start);
  prv_draw_text(ctx, "10", FONT_KEY_GOTHIC_14, GRect(MARGIN, chart.origin.y - 17, 40, 16),
                GTextAlignmentLeft, GColorChromeYellow);

  prv_draw_chart(ctx, chart, count, prv_average_at, 100, 1000);
  graphics_context_set_stroke_color(ctx, GColorChromeYellow);
  for (int x = 0; x < chart.size.w; x += 8) {
    graphics_draw_line(ctx, GPoint(MARGIN + x, chart.origin.y),
                       GPoint(MARGIN + x + 4, chart.origin.y));
  }

  int change = points[count - 1].average - points[count - 2].average;
  prv_format_score(now, sizeof(now), abs(change));
  snprintf(text, sizeof(text), "Latest change %c%s", change < 0 ? '-' : '+', now);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18_BOLD,
                GRect(MARGIN, chart.origin.y + chart.size.h + 13, chart.size.w, 24),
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

static void prv_draw_machines_page(GContext *ctx, GRect bounds) {
  const int row_height = 42;
  const int indent = 16;
  int w = bounds.size.w - 2 * MARGIN;
  int y = CONTENT_TOP - 4;
  const char *line = s_machines;
  if (!*line) {
    prv_draw_text(ctx, "No commits fetched yet", FONT_KEY_GOTHIC_24, GRect(MARGIN, 80, w, 60),
                  GTextAlignmentCenter, GColorWhite);
    return;
  }
  // Each line is a time, a space, a name, a tab and what the last commit did.
  while (*line) {
    char row[80];
    char age[16];
    size_t length = strcspn(line, "\n");
    snprintf(row, sizeof(row), "%.*s", (int)length, line);
    char *name = strchr(row, ' ');
    char *detail = strchr(row, '\t');
    if (name && detail) {
      *name++ = '\0';
      *detail++ = '\0';
      int32_t then = atoi(row);
      bool recent = time(NULL) - then < RECENT_S;
      bool blocked = detail[0] == '!';
      prv_format_age(age, sizeof(age), then);
      graphics_context_set_fill_color(
          ctx, blocked ? GColorRed : recent ? GColorMalachite : GColorDarkGray);
      graphics_fill_circle(ctx, GPoint(MARGIN + 5, y + 13), 5);
      GRect top = GRect(MARGIN + indent, y, w - indent, 22);
      prv_draw_text(ctx, name, FONT_KEY_GOTHIC_18_BOLD, top, GTextAlignmentLeft, GColorWhite);
      prv_draw_text(ctx, age, FONT_KEY_GOTHIC_18, top, GTextAlignmentRight,
                    recent ? GColorMalachite : GColorLightGray);
      prv_draw_text(ctx, blocked ? detail + 1 : detail, FONT_KEY_GOTHIC_14,
                    GRect(MARGIN + indent, y + 20, w - indent, 18), GTextAlignmentLeft,
                    blocked ? GColorSunsetOrange : GColorLightGray);
    }
    y += row_height;
    line += length;
    if (*line) {
      line++;
    }
  }
}

static void prv_draw_canvas(Layer *layer, GContext *ctx) {
  static const char *const titles[PAGE_COUNT] = {
    "GTA3 Uplift", "Smells", "Machines", "Trend", "Files", "Lowest"
  };
  GRect bounds = layer_get_bounds(layer);
  int w = bounds.size.w - 2 * MARGIN;
  char text[32];

  prv_draw_text(ctx, titles[s_page], FONT_KEY_GOTHIC_24_BOLD, GRect(MARGIN, 0, w, 30),
                GTextAlignmentLeft, GColorChromeYellow);
  snprintf(text, sizeof(text), "%d/%d", s_page + 1, PAGE_COUNT);
  prv_draw_text(ctx, text, FONT_KEY_GOTHIC_18, GRect(MARGIN, 4, w, 24), GTextAlignmentRight,
                GColorLightGray);

  char age[16];
  text[0] = '\0';
  if (s_page == PAGE_MACHINES) {
    prv_draw_machines_page(ctx, bounds);
    if (s_machines_at) {
      prv_format_age(age, sizeof(age), s_machines_at);
      snprintf(text, sizeof(text), "Checked %s", age);
    }
  } else if (s_progress.analyzed_at) {
    switch (s_page) {
      case PAGE_SMELLS:
        prv_draw_smells_page(ctx, bounds);
        break;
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
    prv_format_age(age, sizeof(age), s_progress.analyzed_at);
    snprintf(text, sizeof(text), "Analyzed %s", age);
  }
  GRect footer = GRect(MARGIN, bounds.size.h - 26, w, 24);
  if (s_alert[0]) {
    prv_draw_text(ctx, s_alert, FONT_KEY_GOTHIC_18_BOLD, footer, GTextAlignmentCenter,
                  GColorChromeYellow);
  } else {
    prv_draw_text(ctx, s_status[0] ? s_status : text, FONT_KEY_GOTHIC_18, footer,
                  GTextAlignmentCenter, GColorLightGray);
  }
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

static bool prv_is_day(time_t when) {
  int hour = localtime(&when)->tm_hour;
  return hour >= DAY_START_HOUR && hour < DAY_END_HOUR;
}

// Plans the next checks. Each launch plans them all again, so that one missed check, for
// example because the watch was off, does not end them.
static void prv_schedule_checks(void) {
  const int step = CHECK_MINUTES * 60;
  time_t next = time(NULL) + 2 * 60;
  struct tm *local = localtime(&next);
  next += step - (local->tm_min * 60 + local->tm_sec) % step;

  wakeup_cancel_all();
  for (int planned = 0; planned < MAX_WAKEUPS; next += step) {
    if (prv_is_day(next)) {
      WakeupId id = wakeup_schedule(next, 0, false);
      if (id < 0) {
        APP_LOG(APP_LOG_LEVEL_WARNING, "Check not planned: %d", (int)id);
      }
      planned++;
    }
  }
}

static void prv_close(void *context) {
  s_close_timer = NULL;
  exit_reason_set(APP_EXIT_ACTION_PERFORMED_SUCCESSFULLY);
  window_stack_pop_all(false);
}

static void prv_show_alert(Page page, const char *text, const uint32_t *segments, int count) {
  APP_LOG(APP_LOG_LEVEL_INFO, "Alert: %s", text);
  snprintf(s_alert, sizeof(s_alert), "%s", text);
  s_page = page;
  vibes_enqueue_custom_pattern((VibePattern) { .durations = segments, .num_segments = count });
  light_enable_interaction();
  layer_mark_dirty(s_canvas);
}

// Remembers how far a milestone has come. True if it is better than ever before, but not the
// first time, when there is nothing to compare with.
static bool prv_is_new_milestone(uint32_t key, int milestone, bool lower_is_better) {
  if (persist_exists(key)) {
    int best = persist_read_int(key);
    if (lower_is_better ? milestone >= best : milestone <= best) {
      return false;
    }
    persist_write_int(key, milestone);
    return true;
  }
  persist_write_int(key, milestone);
  return false;
}

// Buzzes for one piece of news. Other news waits for the next check. At night nothing is
// remembered, so the news waits until the day.
static bool prv_alert_if_news(void) {
  static const uint32_t milestone_buzz[] = { 150, 100, 150, 100, 400 };
  static const uint32_t blocked_buzz[] = { 900, 200, 900, 200, 900, 200, 900 };
  char text[32];
  if (!prv_is_day(time(NULL))) {
    return false;
  }
  if (s_blocked_since > persist_read_int(PERSIST_KEY_BLOCKED_SEEN)) {
    persist_write_int(PERSIST_KEY_BLOCKED_SEEN, s_blocked_since);
    prv_show_alert(PAGE_MACHINES, "A machine needs you", blocked_buzz,
                   ARRAY_LENGTH(blocked_buzz));
    return true;
  }
  int files = s_progress.files_done / MILESTONE_FILES * MILESTONE_FILES;
  if (s_progress.files_total && prv_is_new_milestone(PERSIST_KEY_MILESTONE, files, false)) {
    snprintf(text, sizeof(text), "%d files at 10!", files);
    prv_show_alert(PAGE_PROGRESS, text, milestone_buzz, ARRAY_LENGTH(milestone_buzz));
    return true;
  }
  // Rounded up, so that 2000 is reached when 2000 are left.
  int smells = (s_smells.now + MILESTONE_SMELLS - 1) / MILESTONE_SMELLS * MILESTONE_SMELLS;
  if (s_smells.now >= 0 && prv_is_new_milestone(PERSIST_KEY_SMELL_MILESTONE, smells, true)) {
    snprintf(text, sizeof(text), "Only %d smells left!", (int)s_smells.now);
    prv_show_alert(PAGE_SMELLS, text, milestone_buzz, ARRAY_LENGTH(milestone_buzz));
    return true;
  }
  return false;
}

static void prv_checked(void) {
  bool alerted = prv_alert_if_news();
  if (s_close_timer) {
    if (alerted) {
      app_timer_reschedule(s_close_timer, ALERT_TIMEOUT_MS);
    } else {
      app_timer_cancel(s_close_timer);
      prv_close(NULL);
    }
  }
}

// After a button press the app stays open like any other.
static void prv_user_is_here(void) {
  s_alert[0] = '\0';
  if (s_close_timer) {
    app_timer_cancel(s_close_timer);
    s_close_timer = NULL;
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
  if (dict_find(message, MESSAGE_KEY_CHECKED)) {
    prv_checked();
    return;
  }
  Tuple *error = dict_find(message, MESSAGE_KEY_ERROR);
  if (error) {
    prv_set_status(error->value->cstring);
    return;
  }
  Tuple *machines = dict_find(message, MESSAGE_KEY_MACHINES);
  if (machines) {
    snprintf(s_machines, sizeof(s_machines), "%s", machines->value->cstring);
    prv_read_int(message, MESSAGE_KEY_MACHINES_AT, &s_machines_at);
    prv_read_int(message, MESSAGE_KEY_BLOCKED_SINCE, &s_blocked_since);
    persist_write_string(PERSIST_KEY_MACHINES, s_machines);
    persist_write_int(PERSIST_KEY_MACHINES_AT, s_machines_at);
    // The scores may still be on their way, so the status stays.
    layer_mark_dirty(s_canvas);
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
  prv_read_int(message, MESSAGE_KEY_SMELLS, &s_smells.now);
  size_t smells_size = prv_read_bytes(message, MESSAGE_KEY_SMELL_TREND, s_smells.trend,
                                      sizeof(s_smells.trend));
  if (smells_size) {
    s_smells.trend_count = smells_size / sizeof(s_smells.trend[0]);
  }
  persist_write_data(PERSIST_KEY_SMELLS, &s_smells, sizeof(s_smells));
  Tuple *top_smells = dict_find(message, MESSAGE_KEY_TOP_SMELLS);
  if (top_smells) {
    snprintf(s_top_smells, sizeof(s_top_smells), "%s", top_smells->value->cstring);
    persist_write_string(PERSIST_KEY_TOP_SMELLS, s_top_smells);
  }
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

static void prv_request_refresh(void) {
  DictionaryIterator *message;
  if (app_message_outbox_begin(&message) != APP_MSG_OK) {
    return;
  }
  dict_write_uint8(message, MESSAGE_KEY_REFRESH, 1);
  prv_set_status(app_message_outbox_send() == APP_MSG_OK ? "Updating..." : "Phone not reached");
}

static void prv_wakeup_handler(WakeupId id, int32_t cookie) {
  // A check came while the app was open.
  prv_schedule_checks();
  prv_request_refresh();
}

static void prv_select_handler(ClickRecognizerRef recognizer, void *context) {
  prv_user_is_here();
  prv_request_refresh();
}

static void prv_up_handler(ClickRecognizerRef recognizer, void *context) {
  prv_user_is_here();
  s_page = (s_page + PAGE_COUNT - 1) % PAGE_COUNT;
  layer_mark_dirty(s_canvas);
}

static void prv_down_handler(ClickRecognizerRef recognizer, void *context) {
  prv_user_is_here();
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
  persist_read_data(PERSIST_KEY_SMELLS, &s_smells, sizeof(s_smells));
  persist_read_string(PERSIST_KEY_TOP_SMELLS, s_top_smells, sizeof(s_top_smells));
  persist_read_string(PERSIST_KEY_LOWEST, s_lowest, sizeof(s_lowest));
  persist_read_string(PERSIST_KEY_MACHINES, s_machines, sizeof(s_machines));
  s_machines_at = persist_read_int(PERSIST_KEY_MACHINES_AT);
  snprintf(s_status, sizeof(s_status), "Updating...");

  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_click_config_provider(s_window, prv_click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);

  wakeup_service_subscribe(prv_wakeup_handler);
  prv_schedule_checks();
  if (launch_reason() == APP_LAUNCH_WAKEUP) {
    s_close_timer = app_timer_register(CHECK_TIMEOUT_MS, prv_close, NULL);
  }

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
