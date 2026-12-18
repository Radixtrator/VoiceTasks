// Voice Tasks for Pebble: dictate on the watch, and the Voice Tasks Android app turns what you
// said into tasks in your Obsidian vault (TaskForge, Obsidian Tasks or TaskNotes format).
//
// The watch only records and shows the result. Speech-to-text runs in the Pebble phone app;
// parsing (Gemini Nano, Gemma or the rules) and writing run in Voice Tasks, which the Pebble app
// reaches through PebbleKit 2 (see app/.../PebbleCaptureService.kt).
#include <pebble.h>

// How long to wait for Voice Tasks to answer before giving up.
#define REPLY_TIMEOUT_MS 30000
// How long a success stays on screen before the app closes itself.
#define AUTO_EXIT_MS 4000

typedef enum {
  STATE_IDLE,
  STATE_SAVING,
  STATE_DONE,
  STATE_ERROR,
} State;

static Window *s_window;
static TextLayer *s_title_layer;
static TextLayer *s_body_layer;
static char s_body[512];

static State s_state = STATE_IDLE;
static AppTimer *s_timeout_timer;
static AppTimer *s_exit_timer;

#if defined(PBL_MICROPHONE)
static DictationSession *s_dictation;
#endif

static void cancel_timer(AppTimer **timer) {
  if (*timer) {
    app_timer_cancel(*timer);
    *timer = NULL;
  }
}

static void show(State state, const char *title, const char *body) {
  s_state = state;
  text_layer_set_text(s_title_layer, title);
  strncpy(s_body, body ? body : "", sizeof(s_body) - 1);
  s_body[sizeof(s_body) - 1] = '\0';
  text_layer_set_text(s_body_layer, s_body);
}

static void show_error(const char *body) {
  cancel_timer(&s_timeout_timer);
  show(STATE_ERROR, "Not saved", body);
  vibes_double_pulse();
}

static void exit_app(void *context) {
  s_exit_timer = NULL;
  window_stack_pop_all(true);
}

static void reply_timed_out(void *context) {
  s_timeout_timer = NULL;
  if (s_state == STATE_SAVING) {
    show_error("No answer from Voice Tasks. Check the phone; the task may still have been saved.");
  }
}

// ---- Sending to the phone ----

static void send_transcript(const char *text) {
  DictionaryIterator *out;
  AppMessageResult result = app_message_outbox_begin(&out);
  if (result != APP_MSG_OK) {
    show_error("Couldn't reach the phone. Try again.");
    return;
  }
  dict_write_cstring(out, MESSAGE_KEY_TEXT, text);
  result = app_message_outbox_send();
  if (result != APP_MSG_OK) {
    show_error("Couldn't reach the phone. Try again.");
    return;
  }
  show(STATE_SAVING, "Saving...", text);
  cancel_timer(&s_timeout_timer);
  s_timeout_timer = app_timer_register(REPLY_TIMEOUT_MS, reply_timed_out, NULL);
}

static void outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  if (s_state != STATE_SAVING) return;
  if (reason == APP_MSG_SEND_REJECTED) {
    show_error("Voice Tasks isn't answering. Install it on the phone and allow it in the Pebble app.");
  } else {
    show_error("Couldn't reach the phone. Try again.");
  }
}

static void inbox_received(DictionaryIterator *iter, void *context) {
  Tuple *result = dict_find(iter, MESSAGE_KEY_RESULT);
  if (!result) return;
  Tuple *ok = dict_find(iter, MESSAGE_KEY_OK);
  bool saved = ok && ok->value->uint8;

  cancel_timer(&s_timeout_timer);
  if (saved) {
    show(STATE_DONE, "Saved", result->value->cstring);
    vibes_short_pulse();
    cancel_timer(&s_exit_timer);
    s_exit_timer = app_timer_register(AUTO_EXIT_MS, exit_app, NULL);
  } else {
    show_error(result->value->cstring);
  }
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
        show(STATE_IDLE, "Voice Tasks", "Didn't catch that.\nPress Select to try again.");
      }
      break;
    case DictationSessionStatusFailureTranscriptionRejected:
    case DictationSessionStatusFailureTranscriptionRejectedWithError:
      show(STATE_IDLE, "Voice Tasks", "Press Select to speak.");
      break;
    case DictationSessionStatusFailureNoSpeechDetected:
      show(STATE_IDLE, "Voice Tasks", "No speech heard.\nPress Select to try again.");
      break;
    case DictationSessionStatusFailureConnectivityError:
    case DictationSessionStatusFailureDisabled:
      show_error("Dictation needs the phone connected.");
      break;
    default:
      show_error("Dictation failed. Press Select to try again.");
      break;
  }
}
#endif

static void start_dictation(void) {
#if defined(PBL_MICROPHONE)
  cancel_timer(&s_exit_timer);
  dictation_session_start(s_dictation);
#else
  show_error("This watch has no microphone.");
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

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  // Round screens lose their corners, so keep the text inside the circle.
  int side = PBL_IF_ROUND_ELSE(bounds.size.w / 8, 6);
  int top = PBL_IF_ROUND_ELSE(bounds.size.h / 6, 8);
  GRect title_frame = GRect(side, top, bounds.size.w - 2 * side, 32);
  GRect body_frame = GRect(side, top + 34, bounds.size.w - 2 * side, bounds.size.h - top - 34);

  s_title_layer = text_layer_create(title_frame);
  text_layer_set_font(s_title_layer, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD));
  text_layer_set_text_alignment(s_title_layer, GTextAlignmentCenter);
  text_layer_set_background_color(s_title_layer, GColorClear);
  layer_add_child(root, text_layer_get_layer(s_title_layer));

  s_body_layer = text_layer_create(body_frame);
  text_layer_set_font(s_body_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18));
  text_layer_set_text_alignment(s_body_layer, GTextAlignmentCenter);
  text_layer_set_overflow_mode(s_body_layer, GTextOverflowModeTrailingEllipsis);
  text_layer_set_background_color(s_body_layer, GColorClear);
  layer_add_child(root, text_layer_get_layer(s_body_layer));
#if defined(PBL_ROUND)
  text_layer_enable_screen_text_flow_and_paging(s_body_layer, 4);
#endif

  show(STATE_IDLE, "Voice Tasks", "Press Select to speak.");
}

static void window_unload(Window *window) {
  text_layer_destroy(s_title_layer);
  text_layer_destroy(s_body_layer);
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

  // Opening the app is the "capture" button: start listening right away.
  start_dictation();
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
