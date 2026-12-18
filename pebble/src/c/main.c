// Voice Tasks for Pebble: dictate on the watch, and the Voice Tasks Android app turns what you
// said into tasks in your Obsidian vault (TaskForge, Obsidian Tasks or TaskNotes format).
//
// The watch only records and shows the result. Speech-to-text runs in the Pebble phone app;
// parsing (Gemini Nano, Gemma or the rules) and writing run in Voice Tasks, which the Pebble app
// reaches through PebbleKit 2 (see app/.../PebbleCaptureService.kt).
//
// Look: strict black and white. Black screen, white action strip on the right with a record dot
// on Select, a small grey title at the top, a large icon, then a bold status and a grey hint.
#include <pebble.h>

// How long to wait for Voice Tasks to answer before giving up.
#define REPLY_TIMEOUT_MS 30000
// How long the "added" screen stays before the app closes itself.
#define AUTO_EXIT_MS 4000

#define C_SCREEN    GColorBlack
#define C_BAR       GColorWhite
#define C_ON_SCREEN GColorWhite
#define C_ON_BAR    GColorBlack
#define C_DIM       GColorLightGray

#define ACTION_BAR_W 33
#define STATUS_H     18
#define STATUS_X     4

#if PBL_DISPLAY_HEIGHT > 200
#  define FONT_TITLE   FONT_KEY_GOTHIC_28_BOLD
#  define TITLE_H      33
#  define FONT_FOOTER  FONT_KEY_GOTHIC_18
#  define FOOTER_H     21
#else
#  define FONT_TITLE   FONT_KEY_GOTHIC_24_BOLD
#  define TITLE_H      28
#  define FONT_FOOTER  FONT_KEY_GOTHIC_14
#  define FOOTER_H     16
#endif
#define FONT_STATUS FONT_KEY_GOTHIC_14_BOLD

typedef enum {
  STATE_READY,
  STATE_SAVING,
  STATE_DONE,
  STATE_ERROR,
} State;

static Window *s_window;
static Layer *s_canvas;

static State s_state = STATE_READY;
static char s_hint[64] = "PRESS TO SPEAK";
static char s_quote[256];
static char s_result[256];
#if !defined(PBL_ROUND)
static char s_clock[8];
#endif

static AppTimer *s_timeout_timer;
static AppTimer *s_exit_timer;

#if defined(PBL_MICROPHONE)
static DictationSession *s_dictation;
#endif

// ---- Layout helpers ----

static int content_w(GRect b) {
  return PBL_IF_ROUND_ELSE(b.size.w, b.size.w - ACTION_BAR_W);
}

static int action_bar_x(GRect b) { return b.size.w - ACTION_BAR_W; }

static bool shows_action_bar(void) {
  return s_state == STATE_READY || s_state == STATE_SAVING;
}

#if !defined(PBL_ROUND)
static void refresh_clock(void) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  if (clock_is_24h_style()) {
    snprintf(s_clock, sizeof(s_clock), "%02d:%02d", t->tm_hour, t->tm_min);
  } else {
    int h = t->tm_hour % 12;
    snprintf(s_clock, sizeof(s_clock), "%d:%02d", h ? h : 12, t->tm_min);
  }
}
#endif

// ---- Drawing ----

static void draw_text(GContext *ctx, const char *text, const char *font, GRect r, GColor color,
                      GTextOverflowMode overflow) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(font), r, overflow, GTextAlignmentCenter, NULL);
}

// Grey screen title at the top: centered on round, left with a clock on the right elsewhere.
static void draw_status(GContext *ctx, GRect b, const char *title, bool bar) {
  graphics_context_set_text_color(ctx, C_DIM);
#if defined(PBL_ROUND)
  graphics_draw_text(ctx, title, fonts_get_system_font(FONT_STATUS), GRect(0, 1, b.size.w, STATUS_H),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  graphics_context_set_stroke_color(ctx, C_BAR);
  graphics_draw_line(ctx, GPoint(4, STATUS_H), GPoint(b.size.w - 4, STATUS_H));
#else
  int w = bar ? content_w(b) : b.size.w;
  graphics_draw_text(ctx, title, fonts_get_system_font(FONT_STATUS),
                     GRect(STATUS_X, 1, w - STATUS_X - 50, STATUS_H),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  refresh_clock();
  // On the white strip the clock is black; full width it sits on the black screen.
  graphics_context_set_text_color(ctx, bar ? C_ON_BAR : C_ON_SCREEN);
  graphics_draw_text(ctx, s_clock, fonts_get_system_font(FONT_STATUS),
                     GRect(b.size.w - 50, 1, 48, STATUS_H),
                     GTextOverflowModeFill, GTextAlignmentRight, NULL);
  // Hairline under the status bar; white, so it disappears into the strip.
  graphics_context_set_stroke_color(ctx, C_BAR);
  graphics_draw_line(ctx, GPoint(4, STATUS_H), GPoint(b.size.w - 4, STATUS_H));
#endif
}

// The home icon: a clipboard with a microphone on it.
static void draw_capture_icon(GContext *ctx, GPoint c) {
  graphics_context_set_stroke_color(ctx, C_ON_SCREEN);
  graphics_context_set_fill_color(ctx, C_ON_SCREEN);

  // Board.
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_round_rect(ctx, GRect(c.x - 23, c.y - 26, 46, 56), 6);
  // Clip.
  graphics_fill_rect(ctx, GRect(c.x - 10, c.y - 31, 20, 9), 3, GCornersAll);
  graphics_context_set_fill_color(ctx, C_SCREEN);
  graphics_fill_rect(ctx, GRect(c.x - 4, c.y - 29, 8, 3), 1, GCornersAll);

  // Mic capsule.
  graphics_context_set_fill_color(ctx, C_ON_SCREEN);
  graphics_fill_rect(ctx, GRect(c.x - 6, c.y - 14, 12, 21), 6, GCornersAll);
  // Mic cradle, stand and base.
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_arc(ctx, GRect(c.x - 11, c.y - 9, 22, 22), GOvalScaleModeFitCircle,
                    DEG_TO_TRIGANGLE(90), DEG_TO_TRIGANGLE(270));
  graphics_draw_line(ctx, GPoint(c.x, c.y + 13), GPoint(c.x, c.y + 19));
  graphics_draw_line(ctx, GPoint(c.x - 6, c.y + 20), GPoint(c.x + 6, c.y + 20));
}

// A ring with a check (saved) or a cross (not saved).
static void draw_medallion(GContext *ctx, GPoint c, bool ok) {
  const int r = 22;
  graphics_context_set_stroke_color(ctx, C_ON_SCREEN);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, c, r);
  graphics_context_set_stroke_width(ctx, 3);
  if (ok) {
    GPoint a = GPoint(c.x - r * 45 / 100, c.y + 2 + r * 5 / 100);
    GPoint m = GPoint(c.x - r * 8 / 100, c.y + 2 + r * 42 / 100);
    GPoint z = GPoint(c.x + r * 48 / 100, c.y + 2 - r * 40 / 100);
    graphics_draw_line(ctx, a, m);
    graphics_draw_line(ctx, m, z);
  } else {
    int d = r * 40 / 100;
    graphics_draw_line(ctx, GPoint(c.x - d, c.y - d), GPoint(c.x + d, c.y + d));
    graphics_draw_line(ctx, GPoint(c.x - d, c.y + d), GPoint(c.x + d, c.y - d));
  }
}

static void draw_action_bar(GContext *ctx, GRect b) {
  graphics_context_set_fill_color(ctx, C_BAR);
  graphics_fill_rect(ctx, GRect(action_bar_x(b), 0, ACTION_BAR_W, b.size.h), 0, GCornerNone);
  // Record dot on Select, hidden while saving.
  if (s_state == STATE_READY) {
    graphics_context_set_fill_color(ctx, C_ON_BAR);
    graphics_fill_circle(ctx, GPoint(action_bar_x(b) + ACTION_BAR_W / 2, b.size.h / 2), 8);
  }
}

static void draw_home(GContext *ctx, GRect b) {
  draw_action_bar(ctx, b);
  draw_status(ctx, b, "TASKS", true);

  int w = content_w(b);
  int hero_y = b.size.h * 58 / 100;
  // The icon sits just above the title.
  draw_capture_icon(ctx, GPoint(w / 2, hero_y - 34));

  const char *hero = s_state == STATE_SAVING ? "SAVING" : "READY";
  draw_text(ctx, hero, FONT_TITLE, GRect(0, hero_y, w, TITLE_H + 4), C_ON_SCREEN, GTextOverflowModeFill);
  int inset = PBL_IF_ROUND_ELSE(b.size.w / 6, 4);
  draw_text(ctx, s_hint, FONT_FOOTER, GRect(inset, hero_y + TITLE_H + 2, w - 2 * inset, FOOTER_H * 2 + 4),
            C_DIM, GTextOverflowModeTrailingEllipsis);
}

static void draw_result(GContext *ctx, GRect b) {
  bool ok = s_state == STATE_DONE;
  int w = b.size.w;
  int h = b.size.h;
  int shift = PBL_DISPLAY_HEIGHT <= 168 ? 5 : 0;
  int inset = PBL_IF_ROUND_ELSE(w / 7, 6);

  draw_status(ctx, b, ok ? "SAVED" : "NOT SAVED", false);
  draw_medallion(ctx, GPoint(w / 2, h * 27 / 100 + shift), ok);
  draw_text(ctx, ok ? "ADDED" : "FAILED", FONT_TITLE, GRect(0, h * 43 / 100 + shift, w, TITLE_H + 6),
            C_ON_SCREEN, GTextOverflowModeFill);

  // What the phone said ("Added 2 tasks to Inbox.md"), then what you said, dimmed.
  int y = h * 43 / 100 + shift + TITLE_H + 6;
  draw_text(ctx, s_result, FONT_STATUS, GRect(inset, y, w - 2 * inset, 34), C_ON_SCREEN,
            GTextOverflowModeTrailingEllipsis);
  // The small round screen has no room left for the quote at the bottom of the circle.
  bool room = !PBL_IF_ROUND_ELSE(h < 200, false);
  if (room && s_quote[0]) {
    draw_text(ctx, s_quote, FONT_FOOTER, GRect(inset, y + 36, w - 2 * inset, h - y - 36 - inset / 2),
              C_DIM, GTextOverflowModeTrailingEllipsis);
  }
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, C_SCREEN);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  if (shows_action_bar()) {
    draw_home(ctx, b);
  } else {
    draw_result(ctx, b);
  }
}

// ---- State ----

static void exit_app(void *context);

static void cancel_timer(AppTimer **timer) {
  if (*timer) {
    app_timer_cancel(*timer);
    *timer = NULL;
  }
}

static void copy(char *dst, size_t size, const char *src) {
  strncpy(dst, src ? src : "", size - 1);
  dst[size - 1] = '\0';
}

static void show_ready(const char *hint) {
  s_state = STATE_READY;
  copy(s_hint, sizeof(s_hint), hint);
  layer_mark_dirty(s_canvas);
}

static void show_result(bool ok, const char *message) {
  cancel_timer(&s_timeout_timer);
  s_state = ok ? STATE_DONE : STATE_ERROR;
  copy(s_result, sizeof(s_result), message);
  // The phone appends the parser in brackets on a second line; keep only the summary.
  char *newline = strchr(s_result, '\n');
  if (ok && newline) *newline = '\0';
  layer_mark_dirty(s_canvas);
  if (ok) {
    vibes_short_pulse();
    cancel_timer(&s_exit_timer);
    s_exit_timer = app_timer_register(AUTO_EXIT_MS, exit_app, NULL);
  } else {
    vibes_double_pulse();
  }
}

static void exit_app(void *context) {
  s_exit_timer = NULL;
  window_stack_pop_all(true);
}

static void reply_timed_out(void *context) {
  s_timeout_timer = NULL;
  if (s_state == STATE_SAVING) {
    show_result(false, "No answer from Voice Tasks. It may still have saved; check the phone.");
  }
}

// ---- Sending to the phone ----

static void send_transcript(const char *text) {
  copy(s_quote, sizeof(s_quote), text);
  DictionaryIterator *out;
  if (app_message_outbox_begin(&out) != APP_MSG_OK) {
    show_result(false, "Couldn't reach the phone.");
    return;
  }
  dict_write_cstring(out, MESSAGE_KEY_TEXT, text);
  if (app_message_outbox_send() != APP_MSG_OK) {
    show_result(false, "Couldn't reach the phone.");
    return;
  }
  s_state = STATE_SAVING;
  copy(s_hint, sizeof(s_hint), "ON YOUR PHONE");
  layer_mark_dirty(s_canvas);
  cancel_timer(&s_timeout_timer);
  s_timeout_timer = app_timer_register(REPLY_TIMEOUT_MS, reply_timed_out, NULL);
}

static void outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  if (s_state != STATE_SAVING) return;
  show_result(false, reason == APP_MSG_SEND_REJECTED
                         ? "Voice Tasks isn't answering. Allow it in the Pebble app."
                         : "Couldn't reach the phone.");
}

static void inbox_received(DictionaryIterator *iter, void *context) {
  Tuple *result = dict_find(iter, MESSAGE_KEY_RESULT);
  if (!result) return;
  Tuple *ok = dict_find(iter, MESSAGE_KEY_OK);
  show_result(ok && ok->value->uint8, result->value->cstring);
}

// ---- Dictation ----

#if defined(PBL_MICROPHONE)
static void dictation_done(DictationSession *session, DictationSessionStatus status,
                           char *transcription, void *context) {
  switch (status) {
    case DictationSessionStatusSuccess:
      if (transcription && transcription[0]) {
        send_transcript(transcription);
      } else {
        show_ready("DIDN'T CATCH THAT");
      }
      break;
    case DictationSessionStatusFailureTranscriptionRejected:
    case DictationSessionStatusFailureTranscriptionRejectedWithError:
      show_ready("PRESS TO SPEAK");
      break;
    case DictationSessionStatusFailureNoSpeechDetected:
      show_ready("NO SPEECH HEARD");
      break;
    case DictationSessionStatusFailureConnectivityError:
    case DictationSessionStatusFailureDisabled:
      show_ready("NO PHONE");
      break;
    default:
      show_ready("DICTATION FAILED");
      break;
  }
}
#endif

static void start_dictation(void) {
#if defined(PBL_MICROPHONE)
  cancel_timer(&s_exit_timer);
  s_quote[0] = '\0';
  dictation_session_start(s_dictation);
#else
  show_ready("NO MICROPHONE");
#endif
}

// ---- Buttons ----

static void select_click(ClickRecognizerRef recognizer, void *context) {
  if (s_state == STATE_SAVING) return;
  start_dictation();
}

static void click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
}

// ---- Window ----

#if !defined(PBL_ROUND)
static void minute_tick(struct tm *tick_time, TimeUnits changed) {
  layer_mark_dirty(s_canvas);
}
#endif

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  window_set_background_color(window, C_SCREEN);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
#if !defined(PBL_ROUND)
  tick_timer_service_subscribe(MINUTE_UNIT, minute_tick);
#endif
}

static void window_unload(Window *window) {
#if !defined(PBL_ROUND)
  tick_timer_service_unsubscribe();
#endif
  layer_destroy(s_canvas);
}

static void init(void) {
  app_message_register_inbox_received(inbox_received);
  app_message_register_outbox_failed(outbox_failed);
  app_message_open(512, 1024);

#if defined(PBL_MICROPHONE)
  // 0 = the largest transcript the system allows. Confirmation lets you redo a misheard note.
  s_dictation = dictation_session_create(0, dictation_done, NULL);
  dictation_session_enable_confirmation(s_dictation, true);
#endif

  s_window = window_create();
  window_set_click_config_provider(s_window, click_config);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);

#if defined(VT_DEMO)
  // Screenshot builds (see .github/workflows/screenshots.yml): show one screen, no dictation.
  copy(s_quote, sizeof(s_quote), "Email Sam on Monday at 10, it's urgent. Buy milk.");
  if (VT_DEMO == 1) show_ready("PRESS TO SPEAK");
  if (VT_DEMO == 2) {
    s_state = STATE_SAVING;
    copy(s_hint, sizeof(s_hint), "ON YOUR PHONE");
  }
  if (VT_DEMO == 3) show_result(true, "Added 2 tasks to Inbox.md\n(Gemini Nano)");
  if (VT_DEMO == 4) show_result(false, "Couldn't save: Choose your Obsidian vault folder in Voice Tasks first");
  cancel_timer(&s_exit_timer);
#else
  // Opening the app is the "capture" button: start listening right away.
  start_dictation();
#endif
}

static void deinit(void) {
#if defined(PBL_MICROPHONE)
  dictation_session_destroy(s_dictation);
#endif
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
