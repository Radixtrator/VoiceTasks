// Voice Tasks for Pebble: dictate on the watch, and the Voice Tasks Android app turns what you
// said into tasks in your Obsidian vault (TaskForge, Obsidian Tasks or TaskNotes format).
//
// Speech-to-text runs in the Pebble phone app; parsing (Gemini Nano, Gemma or the rules) and
// writing run in Voice Tasks, which the Pebble app reaches through PebbleKit 2
// (see app/.../PebbleCaptureService.kt).
//
// The look, the icons and the review, history and failure screens are adapted from Brain Dump by
// Adrien Thiery (https://github.com/adrienthiery/pebble-brain-dump-app), used with permission.
//
// Every note is stored on the watch before it's sent, and stays "waiting" until the phone says it
// was saved. Waiting notes go out after the next note, or when the phone reconnects. Each carries
// an id, so the phone can tell a repeat from a new note.
#include <pebble.h>

// ---- Constants ----

// How long to wait for Voice Tasks to answer. The model alone may take 30 seconds.
#define REPLY_TIMEOUT_MS 40000
// How long the "added" screen stays before the app closes itself.
#define AUTO_EXIT_MS 4000

// Pebble gives an app 4 KB of storage in values of at most 256 bytes, so a note's text is split
// into chunks and only the latest few notes are kept.
#define MAX_NOTES       5
#define TEXT_CHUNK      200
#define TEXT_CHUNKS     3
#define NOTE_SIZE       (TEXT_CHUNK * TEXT_CHUNKS)
#define RESULT_SIZE     100
#define ERROR_SIZE      100

// Storage keys.
#define PERSIST_REVIEW     1
#define PERSIST_NOTE_BASE  10   // NoteMeta of slot s at 10 + s
#define PERSIST_TEXT_BASE  100  // chunk c of slot s at 100 + s * TEXT_CHUNKS + c

// Strict black and white.
#define C_SCREEN    GColorBlack
#define C_BAR       GColorWhite
#define C_ON_SCREEN GColorWhite
#define C_ON_BAR    GColorBlack
#define C_DIM       GColorLightGray
#define ACTION_ICON_COLOR C_ON_BAR

#define STATUS_H              (status_h())
#define STATUS_TITLE_X         4
#define STATUS_CLOCK_W        48
#define STATUS_CLOCK_RIGHT_PAD 3
#define STATUS_CLOCK_X(right_x) ((right_x) - STATUS_CLOCK_RIGHT_PAD - STATUS_CLOCK_W)
#define STATUS_CLOCK_BAR_PAD   2
#define STATUS_HDR_TITLE_W(content_w) ((content_w) - STATUS_TITLE_X - 4)
#define ACTION_BAR_W   33
#define MENU_ROW_H     (menu_row_h())
#define MENU_TILE_SIZE 28
#define SCROLL_STEP    36

#ifdef PBL_ROUND
#  define BTN_UP_PCT 38
#  define LIST_TOP   (STATUS_H + 22)
#  define TEXT_ALIGN GTextAlignmentCenter
#else
#  define BTN_UP_PCT 20
#  define LIST_TOP   STATUS_H
#  define TEXT_ALIGN GTextAlignmentLeft
#endif

// ---- Data ----

typedef struct __attribute__((packed)) {
  uint32_t id;      // 0 = empty slot; otherwise when it was said, made unique
  uint32_t time;
  uint8_t  saved;   // 0 = waiting to be sent
  char     result[RESULT_SIZE];
} NoteMeta;

static NoteMeta s_notes[MAX_NOTES];
static char s_texts[MAX_NOTES][NOTE_SIZE];
static bool s_tried[MAX_NOTES];     // already sent (or failed) since the app opened
static int  s_order[MAX_NOTES];     // slots, newest first
static int  s_note_count;

static uint32_t s_sending_id;       // the note the phone is working on, 0 = none
static uint32_t s_shown_id;         // the note just spoken, whose outcome is shown on screen
static AppTimer *s_timeout_timer;

static bool s_review;               // show the review screen before saving
static char s_draft[NOTE_SIZE];     // what was just said, until it's stored
static bool s_adding;               // the next dictation is added to s_draft

#if defined(PBL_MICROPHONE)
static DictationSession *s_dictation;
#endif

static PreferredContentSize s_csize;
#ifndef PBL_ROUND
static char s_clock_buf[8];
#endif

static Window *s_home_window, *s_review_window, *s_success_window, *s_failed_window,
    *s_history_window, *s_detail_window;
static Layer *s_home_layer, *s_review_layer, *s_success_layer, *s_failed_layer,
    *s_history_layer, *s_detail_layer;

static char s_hero[24] = "READY";
static char s_hint[48] = "PRESS TO SPEAK";
static GBitmap *s_brain;

static void start_dictation(void);
static void send_waiting(void);
static void show_success(void);
static void show_failed(const char *error);

// ---- Fonts and layout ----

// Fonts follow the watch's own Text Size setting.
typedef enum {
    AF_STATUS = 0,   // status-bar text (clock, screen title) — capped to bar height
    AF_HEADER,       // bold label / list-row title
    AF_TITLE,        // prominent title (hero, DUMPED, empty state)
    AF_BODY,         // long-form reading content (scrollable)
    AF_FOOTER,       // meta / footnote / due / quote
    AF_COUNT
} AppFont;

// key = system font key; h = nominal line height in px (used to size frames).
typedef struct { const char *key; int16_t h; } AppFontSpec;

static const AppFontSpec s_app_fonts[NumPreferredContentSizes][AF_COUNT] = {
    [PreferredContentSizeSmall] = {
        [AF_STATUS] = { FONT_KEY_GOTHIC_14_BOLD, 16 },
        [AF_HEADER] = { FONT_KEY_GOTHIC_18_BOLD, 21 },
        [AF_TITLE]  = { FONT_KEY_GOTHIC_18_BOLD, 21 },
        [AF_BODY]   = { FONT_KEY_GOTHIC_18,      21 },
        [AF_FOOTER] = { FONT_KEY_GOTHIC_14,      16 },
    },
    [PreferredContentSizeMedium] = {
        [AF_STATUS] = { FONT_KEY_GOTHIC_14_BOLD, 16 },
        [AF_HEADER] = { FONT_KEY_GOTHIC_18_BOLD, 21 },
        [AF_TITLE]  = { FONT_KEY_GOTHIC_24_BOLD, 28 },
        [AF_BODY]   = { FONT_KEY_GOTHIC_24_BOLD, 28 },
        [AF_FOOTER] = { FONT_KEY_GOTHIC_18,      21 },
    },
    [PreferredContentSizeLarge] = {
        [AF_STATUS] = { FONT_KEY_GOTHIC_18_BOLD, 21 },
        [AF_HEADER] = { FONT_KEY_GOTHIC_24_BOLD, 28 },
        [AF_TITLE]  = { FONT_KEY_GOTHIC_28_BOLD, 33 },
        [AF_BODY]   = { FONT_KEY_GOTHIC_28,      33 },
        [AF_FOOTER] = { FONT_KEY_GOTHIC_18,      21 },
    },
    [PreferredContentSizeExtraLarge] = {
        // No GOTHIC_36 system font key in the app SDK (firmware-only), so XL
        // Title/Body cap at 28 — still a clear step up from the Large tier's body.
        [AF_STATUS] = { FONT_KEY_GOTHIC_18_BOLD, 21 },
        [AF_HEADER] = { FONT_KEY_GOTHIC_28_BOLD, 33 },
        [AF_TITLE]  = { FONT_KEY_GOTHIC_28_BOLD, 33 },
        [AF_BODY]   = { FONT_KEY_GOTHIC_28,      33 },
        [AF_FOOTER] = { FONT_KEY_GOTHIC_24,      28 },
    },
};

static const char *app_font_key(AppFont f) { return s_app_fonts[s_csize][f].key; }
static GFont app_font(AppFont f)           { return fonts_get_system_font(app_font_key(f)); }
static int  app_font_h(AppFont f)          { return s_app_fonts[s_csize][f].h; }

// Status bar grows so the (scaled) clock + title still fit: 18px at S/M, 23 at L/XL.
static int status_h(void)   { return app_font_h(AF_STATUS) + 2; }
// History row grows to hold a scaled title (HEADER) + meta line (FOOTER).
static int menu_row_h(void) { return app_font_h(AF_HEADER) + app_font_h(AF_FOOTER) + 14; }

#ifndef PBL_ROUND
static int content_area_w(GRect b) { return b.size.w - ACTION_BAR_W; }
#endif
static int action_bar_x(GRect b)   { return b.size.w - ACTION_BAR_W; }
static int btn_up_y(GRect b)       { return b.size.h * BTN_UP_PCT / 100; }
static int btn_select_y(GRect b)   { return b.size.h / 2; }
static int btn_down_y(GRect b)     { return b.size.h - btn_up_y(b); }

// The text column: left of the action bar, or centered on round screens.
static GRect text_column(GRect b, int y, int h) {
#ifdef PBL_ROUND
  return GRect(ACTION_BAR_W + 3, y, b.size.w - 2 * (ACTION_BAR_W + 3), h);
#else
  return GRect(4, y, content_area_w(b) - 8, h);
#endif
}

// Copies as much of src as fits, without cutting a UTF-8 character (such as an umlaut) in half.
static void copy_text(char *dst, size_t size, const char *src) {
  size_t len = src ? strlen(src) : 0;
  if (len >= size) {
    len = size - 1;
    while (len > 0 && ((uint8_t)src[len] & 0xC0) == 0x80) len--;
  }
  if (len) memmove(dst, src, len);
  dst[len] = '\0';
}

static void redraw(Layer *layer) {
  if (layer) layer_mark_dirty(layer);
}

// ---- Icons and chrome ----

// Straight vertical inverted strip hugging the right edge. On round the
// circular display naturally clips the top/bottom, but the inner (left) edge
// stays vertical — same treatment as rectangular.
static void draw_action_bar(GContext *ctx, GRect bounds) {
    graphics_context_set_fill_color(ctx, C_BAR);
    graphics_fill_rect(ctx, GRect(action_bar_x(bounds), 0, ACTION_BAR_W, bounds.size.h),
                       0, GCornerNone);
}

static int action_bar_icon_x(GRect bounds) {
    return action_bar_x(bounds) + ACTION_BAR_W / 2;
}

#ifndef PBL_ROUND
static void refresh_clock_buf(void) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    if (clock_is_24h_style()) {
        snprintf(s_clock_buf, sizeof(s_clock_buf), "%02d:%02d", t->tm_hour, t->tm_min);
    } else {
        int h = t->tm_hour % 12; if (h == 0) h = 12;
        snprintf(s_clock_buf, sizeof(s_clock_buf), "%d:%02d", h, t->tm_min);
    }
}

// Draw the clock on the dark header (full-width screens without an action bar).
static void draw_status_clock(GContext *ctx, int right_x) {
    refresh_clock_buf();
    graphics_context_set_text_color(ctx, C_ON_SCREEN);
    // Clock stays compact (14_BOLD) at all tiers — it lives in a fixed-width strip.
    graphics_draw_text(ctx, s_clock_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
        GRect(STATUS_CLOCK_X(right_x), 1, STATUS_CLOCK_W, STATUS_H),
        GTextOverflowModeFill, GTextAlignmentRight, NULL);
}

static GRect status_clock_bar_rect(GRect bounds) {
    int x = action_bar_x(bounds) + STATUS_CLOCK_BAR_PAD;
    return GRect(x, 1, bounds.size.w - x - STATUS_CLOCK_BAR_PAD, STATUS_H);
}

// Clock tucked into the action bar — black on white, flush right.
static void draw_status_clock_on_bar(GContext *ctx, GRect bounds) {
    refresh_clock_buf();
    graphics_context_set_text_color(ctx, C_ON_BAR);
    graphics_draw_text(ctx, s_clock_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
        status_clock_bar_rect(bounds),
        GTextOverflowModeFill, GTextAlignmentRight, NULL);
}

#endif

// 1px hairline beneath the status bar. White so it vanishes over the action bar.
static void draw_status_divider(GContext *ctx, GRect bounds) {
    graphics_context_set_stroke_color(ctx, C_BAR);
    graphics_context_set_stroke_width(ctx, 1);
    int w = bounds.size.w;
    graphics_draw_line(ctx, GPoint(4, STATUS_H), GPoint(w - 4, STATUS_H));
}

// Record / dump button — a single filled disk centered at c.
static void draw_icon_record(GContext *ctx, GPoint c, GColor color) {
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_circle(ctx, c, 8);
}

// History glyph: three lines, third ~60% width (paragraph, not a burger menu).
static void draw_icon_hamburger(GContext *ctx, GPoint c, GColor color) {
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(c.x - 7, c.y - 4), GPoint(c.x + 7, c.y - 4));
    graphics_draw_line(ctx, GPoint(c.x - 7, c.y),     GPoint(c.x + 7, c.y));
    graphics_draw_line(ctx, GPoint(c.x - 7, c.y + 4), GPoint(c.x + 1, c.y + 4));
}

// Review-screen redo: clockwise arc; arrowhead at the right (start) end,
// pointing up-left (almost horizontal) — the redo/back direction.
static void draw_icon_redo_review(GContext *ctx, GPoint c, GColor color) {
    GPoint rc = GPoint(c.x + 1, c.y);
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, 3);
    int r = 7;
    GRect box = GRect(rc.x - r, rc.y - r, 2 * r, 2 * r + 1);
    int32_t a_start = DEG_TO_TRIGANGLE(40);
    int32_t a_end   = DEG_TO_TRIGANGLE(315);
    graphics_draw_arc(ctx, box, GOvalScaleModeFitCircle, a_start, a_end);

    graphics_context_set_stroke_width(ctx, 2);
    // Pebble: 0° = 12 o'clock, angles increase clockwise.
    // Arc runs clockwise from a_start (upper-right) to a_end (upper-left).
    int ca = cos_lookup(a_start), sa = sin_lookup(a_start);
    int px = rc.x + sa * r / TRIG_MAX_RATIO - 2;
    int py = rc.y - ca * r / TRIG_MAX_RATIO - 2;
    // Clockwise tangent; arrow points opposite (up-left at this end).
    int Tx = ca, Ty = sa;
    int Nx = -sa, Ny = ca;
    int L = 3;
    GPoint tip = GPoint(px, py);
    GPoint b1 = GPoint(px + (Tx + Nx) * L / TRIG_MAX_RATIO,
                       py + (Ty + Ny) * L / TRIG_MAX_RATIO);
    GPoint b2 = GPoint(px + (Tx - Nx) * L / TRIG_MAX_RATIO,
                       py + (Ty - Ny) * L / TRIG_MAX_RATIO);
    graphics_draw_line(ctx, b1, tip);
    graphics_draw_line(ctx, b2, tip);
}

// Trash can — solid filled delete affordance on history detail.
static void draw_icon_trash(GContext *ctx, GPoint c, GColor color) {
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_rect(ctx, GRect(c.x - 3, c.y - 9, 6, 2), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(c.x - 7, c.y - 7, 14, 3), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(c.x - 5, c.y - 4, 10, 11), 0, GCornerNone);
}

// Add more: the record disk, nudged down-right, with a "+" at its top left.
static void draw_icon_add_record(GContext *ctx, GPoint c, GColor color) {
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_circle(ctx, GPoint(c.x + 2, c.y + 2), 6);
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(c.x - 10, c.y - 6), GPoint(c.x - 4, c.y - 6));
    graphics_draw_line(ctx, GPoint(c.x - 7, c.y - 9), GPoint(c.x - 7, c.y - 3));
}

// Chevron pointing up or down — scroll buttons in a scroll mode.
static void draw_icon_chevron(GContext *ctx, GPoint c, bool up, GColor color) {
    int d = up ? -3 : 3;
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(c.x - 6, c.y - d), GPoint(c.x, c.y + d));
    graphics_draw_line(ctx, GPoint(c.x, c.y + d),     GPoint(c.x + 6, c.y - d));
}

// Cross — leave a mode.
static void draw_icon_close(GContext *ctx, GPoint c, GColor color) {
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(c.x - 5, c.y - 5), GPoint(c.x + 5, c.y + 5));
    graphics_draw_line(ctx, GPoint(c.x - 5, c.y + 5), GPoint(c.x + 5, c.y - 5));
}

// Checkmark — confirm / accept affordance.
static void draw_icon_checkmark(GContext *ctx, GPoint c, GColor color) {
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(c.x - 6, c.y), GPoint(c.x - 2, c.y + 5));
    graphics_draw_line(ctx, GPoint(c.x - 2, c.y + 5), GPoint(c.x + 7, c.y - 5));
}

// Check mark — Tasks
static void draw_glyph_check(GContext *ctx, GPoint c, GColor fg) {
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(c.x - 5, c.y + 1), GPoint(c.x - 1, c.y + 5));
    graphics_draw_line(ctx, GPoint(c.x - 1, c.y + 5), GPoint(c.x + 6, c.y - 4));
}

// Three stacked lines — local Note
static void draw_glyph_lines(GContext *ctx, GPoint c, GColor fg) {
    c.y -= 1;   // optically sits a touch low otherwise
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_line(ctx, GPoint(c.x - 5, c.y - 4), GPoint(c.x + 5, c.y - 4));
    graphics_draw_line(ctx, GPoint(c.x - 5, c.y),     GPoint(c.x + 5, c.y));
    graphics_draw_line(ctx, GPoint(c.x - 5, c.y + 4), GPoint(c.x + 1, c.y + 4));
}

// Larger check mark for the medallion (scaled by radius r around center c).
static void draw_check_big(GContext *ctx, GPoint c, int r, GColor fg) {
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 3);
    int x0 = c.x - r * 45 / 100, y0 = c.y + r * 5 / 100;
    int x1 = c.x - r * 8 / 100,  y1 = c.y + r * 42 / 100;
    int x2 = c.x + r * 48 / 100, y2 = c.y - r * 40 / 100;
    graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x1, y1));
    graphics_draw_line(ctx, GPoint(x1, y1), GPoint(x2, y2));
}

// Waiting to be sent: a clock.
static void draw_glyph_clock(GContext *ctx, GPoint c, GColor fg) {
  graphics_context_set_stroke_color(ctx, fg);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, c, 6);
  graphics_draw_line(ctx, c, GPoint(c.x, c.y - 4));
  graphics_draw_line(ctx, c, GPoint(c.x + 3, c.y));
}

// A check for tasks, lines for notes, a clock for anything still waiting.
static void draw_note_tile(GContext *ctx, const NoteMeta *note, GPoint c, int size, GColor fg) {
  graphics_context_set_stroke_color(ctx, fg);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_round_rect(ctx, GRect(c.x - size / 2, c.y - size / 2, size, size), 3);
  if (!note->saved) {
    draw_glyph_clock(ctx, c, fg);
  } else if (strstr(note->result, " task")) {
    draw_glyph_check(ctx, c, fg);
  } else {
    draw_glyph_lines(ctx, c, fg);
  }
}

static void draw_line_of_text(GContext *ctx, const char *text, AppFont font, GRect r, GColor color,
                              GTextAlignment align, GTextOverflowMode overflow) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, app_font(font), r, overflow, align, NULL);
}

// Black background, screen title, clock and hairline; `bar` adds the white strip.
static void draw_chrome(GContext *ctx, GRect b, const char *title, GColor title_color, bool bar) {
  graphics_context_set_fill_color(ctx, C_SCREEN);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  if (bar) draw_action_bar(ctx, b);
#ifdef PBL_ROUND
  draw_line_of_text(ctx, title, AF_STATUS, GRect(0, 1, b.size.w, STATUS_H), title_color,
                    GTextAlignmentCenter, GTextOverflowModeFill);
#else
  int w = bar ? content_area_w(b) : b.size.w - STATUS_CLOCK_W;
  draw_line_of_text(ctx, title, AF_STATUS, GRect(STATUS_TITLE_X, 1, STATUS_HDR_TITLE_W(w), STATUS_H),
                    title_color, GTextAlignmentLeft, GTextOverflowModeTrailingEllipsis);
  if (bar) {
    draw_status_clock_on_bar(ctx, b);
  } else {
    draw_status_clock(ctx, b.size.w);
  }
#endif
  draw_status_divider(ctx, b);
}

// ---- Stored notes ----

static int slot_of(uint32_t id) {
  for (int s = 0; id && s < MAX_NOTES; s++) {
    if (s_notes[s].id == id) return s;
  }
  return -1;
}

static void sort_notes(void) {
  s_note_count = 0;
  for (int s = 0; s < MAX_NOTES; s++) {
    if (!s_notes[s].id) continue;
    int i = s_note_count++;
    while (i > 0 && s_notes[s_order[i - 1]].id < s_notes[s].id) {
      s_order[i] = s_order[i - 1];
      i--;
    }
    s_order[i] = s;
  }
}

static void store_meta(int slot) {
  persist_write_data(PERSIST_NOTE_BASE + slot, &s_notes[slot], sizeof(NoteMeta));
}

static void load_notes(void) {
  static char chunk[TEXT_CHUNK + 1];
  for (int s = 0; s < MAX_NOTES; s++) {
    s_notes[s].id = 0;
    if (persist_get_size(PERSIST_NOTE_BASE + s) != (int)sizeof(NoteMeta)) continue;
    persist_read_data(PERSIST_NOTE_BASE + s, &s_notes[s], sizeof(NoteMeta));
    s_notes[s].result[RESULT_SIZE - 1] = '\0';
    size_t used = 0;
    for (int c = 0; c < TEXT_CHUNKS; c++) {
      int key = PERSIST_TEXT_BASE + s * TEXT_CHUNKS + c;
      if (!persist_exists(key)) break;
      persist_read_string(key, chunk, sizeof(chunk));
      size_t len = strlen(chunk);
      if (used + len >= NOTE_SIZE) len = NOTE_SIZE - 1 - used;
      memcpy(s_texts[s] + used, chunk, len);
      used += len;
    }
    s_texts[s][used] = '\0';
  }
  sort_notes();
}

static void delete_note(int slot) {
  s_notes[slot].id = 0;
  persist_delete(PERSIST_NOTE_BASE + slot);
  for (int c = 0; c < TEXT_CHUNKS; c++) persist_delete(PERSIST_TEXT_BASE + slot * TEXT_CHUNKS + c);
  sort_notes();
}

// Stores a note as waiting. When all slots are taken it replaces the oldest saved note, and only
// when every note is still waiting, the oldest of those.
static uint32_t add_note(const char *text) {
  static char chunk[TEXT_CHUNK + 1];
  uint32_t now = (uint32_t)time(NULL);
  uint32_t id = now;
  if (s_note_count && s_notes[s_order[0]].id >= id) id = s_notes[s_order[0]].id + 1;

  int slot = -1;
  for (int s = 0; s < MAX_NOTES && slot < 0; s++) {
    if (!s_notes[s].id) slot = s;
  }
  for (int i = s_note_count - 1; i >= 0 && slot < 0; i--) {
    if (s_notes[s_order[i]].saved) slot = s_order[i];
  }
  if (slot < 0) slot = s_order[s_note_count - 1];
  delete_note(slot);

  copy_text(s_texts[slot], NOTE_SIZE, text);
  size_t len = strlen(s_texts[slot]);
  for (int c = 0; c < TEXT_CHUNKS && (size_t)(c * TEXT_CHUNK) < len; c++) {
    strncpy(chunk, s_texts[slot] + c * TEXT_CHUNK, TEXT_CHUNK);
    chunk[TEXT_CHUNK] = '\0';
    persist_write_string(PERSIST_TEXT_BASE + slot * TEXT_CHUNKS + c, chunk);
  }
  s_notes[slot] = (NoteMeta) { .id = id, .time = now };
  s_tried[slot] = false;
  store_meta(slot);
  sort_notes();
  return id;
}

static int waiting_count(void) {
  int n = 0;
  for (int i = 0; i < s_note_count; i++) n += !s_notes[s_order[i]].saved;
  return n;
}

// ---- Home ----

static void show_home(const char *hero, const char *hint) {
  copy_text(s_hero, sizeof(s_hero), hero);
  copy_text(s_hint, sizeof(s_hint), hint);
  redraw(s_home_layer);
}

static void show_ready(void) {
  int waiting = waiting_count();
  if (waiting) {
    static char hint[24];
    snprintf(hint, sizeof(hint), "%d WAITING", waiting);
    show_home("READY", hint);
  } else {
    show_home("READY", "PRESS TO SPEAK");
  }
}

// The note just spoken is on its way, or next in line.
static bool is_saving(void) {
  int slot = slot_of(s_shown_id);
  return slot >= 0 && !s_notes[slot].saved && (s_sending_id == s_shown_id || !s_tried[slot]);
}

static void home_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  draw_chrome(ctx, b, "TASKS", C_DIM, true);

  int w = PBL_IF_ROUND_ELSE(b.size.w, content_area_w(b));
  if (s_brain) {
    GRect r = gbitmap_get_bounds(s_brain);
    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    graphics_draw_bitmap_in_rect(ctx, s_brain,
        GRect((w - r.size.w) / 2, b.size.h * 44 / 100 - r.size.h / 2, r.size.w, r.size.h));
  }
  int y = b.size.h * 58 / 100;
  int title_h = app_font_h(AF_TITLE);
  draw_line_of_text(ctx, s_hero, AF_TITLE, GRect(0, y, w, title_h + 4), C_ON_SCREEN,
                    GTextAlignmentCenter, GTextOverflowModeFill);
  draw_line_of_text(ctx, s_hint, AF_FOOTER, GRect(0, y + title_h + 2, w, app_font_h(AF_FOOTER) + 4), C_DIM,
                    GTextAlignmentCenter, GTextOverflowModeTrailingEllipsis);

  if (is_saving()) return;
  int ax = action_bar_icon_x(b);
  draw_icon_hamburger(ctx, GPoint(ax, btn_up_y(b)), ACTION_ICON_COLOR);
  draw_icon_record(ctx, GPoint(ax, btn_select_y(b)), ACTION_ICON_COLOR);
  // Review switch: a box, ticked when notes are shown for review first.
  GPoint c = GPoint(ax, btn_down_y(b));
  graphics_context_set_stroke_color(ctx, ACTION_ICON_COLOR);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_round_rect(ctx, GRect(c.x - 9, c.y - 9, 18, 18), 3);
  if (s_review) draw_glyph_check(ctx, c, ACTION_ICON_COLOR);
}

// ---- Sending ----

static void cancel_timer(AppTimer **timer) {
  if (*timer) {
    app_timer_cancel(*timer);
    *timer = NULL;
  }
}

// The note being sent wasn't saved. It stays stored as waiting.
static void send_failed(const char *error) {
  cancel_timer(&s_timeout_timer);
  bool shown = s_sending_id == s_shown_id;
  s_sending_id = 0;
  // The others would most likely fail too. Leave them for the next time, except a new note.
  for (int s = 0; s < MAX_NOTES; s++) {
    if (s_notes[s].id != s_shown_id) s_tried[s] = true;
  }
  if (shown) show_failed(error);
  send_waiting();
}

static void reply_timed_out(void *context) {
  s_timeout_timer = NULL;
  send_failed("No answer from Voice Tasks");
}

static void send_note(int slot) {
  s_tried[slot] = true;
  s_sending_id = s_notes[slot].id;
  if (s_sending_id == s_shown_id) show_home("SAVING", "ON YOUR PHONE");
  DictionaryIterator *out;
  bool ok = app_message_outbox_begin(&out) == APP_MSG_OK;
  if (ok) {
    dict_write_cstring(out, MESSAGE_KEY_TEXT, s_texts[slot]);
    dict_write_uint32(out, MESSAGE_KEY_ID, s_notes[slot].id);
    dict_write_uint32(out, MESSAGE_KEY_TIME, s_notes[slot].time);
    ok = app_message_outbox_send() == APP_MSG_OK;
  }
  if (!ok) {
    send_failed("Couldn't reach the phone");
    return;
  }
  cancel_timer(&s_timeout_timer);
  s_timeout_timer = app_timer_register(REPLY_TIMEOUT_MS, reply_timed_out, NULL);
}

// Sends the note just spoken first, then older waiting ones, one at a time.
static void send_waiting(void) {
  if (s_sending_id) return;
  int slot = slot_of(s_shown_id);
  if (slot >= 0 && !s_notes[slot].saved && !s_tried[slot]) {
    send_note(slot);
    return;
  }
  for (int i = s_note_count - 1; i >= 0; i--) {
    slot = s_order[i];
    if (!s_notes[slot].saved && !s_tried[slot]) {
      send_note(slot);
      return;
    }
  }
}

static void save_draft(void) {
  s_shown_id = add_note(s_draft);
  show_home("SAVING", "ON YOUR PHONE");
  send_waiting();
}

static void retry_shown(void) {
  int slot = slot_of(s_shown_id);
  if (slot < 0 || s_notes[slot].saved) return;
  s_tried[slot] = false;
  show_home("SAVING", "ON YOUR PHONE");
  send_waiting();
}

static void outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  if (!s_sending_id) return;
  send_failed(reason == APP_MSG_SEND_REJECTED ? "Voice Tasks isn't answering. Allow it in the Pebble app"
                                              : "Couldn't reach the phone");
}

static void inbox_received(DictionaryIterator *iter, void *context) {
  Tuple *result = dict_find(iter, MESSAGE_KEY_RESULT);
  if (!result) return;
  Tuple *ok = dict_find(iter, MESSAGE_KEY_OK);
  Tuple *id_tuple = dict_find(iter, MESSAGE_KEY_ID);
  uint32_t id = id_tuple ? id_tuple->value->uint32 : s_sending_id;
  bool current = id && id == s_sending_id;

  if (!(ok && ok->value->uint8)) {
    if (current) send_failed(result->value->cstring);
    return;
  }
  // Even an answer that came after the timeout means the note is saved.
  int slot = slot_of(id);
  if (slot >= 0) {
    s_notes[slot].saved = 1;
    copy_text(s_notes[slot].result, RESULT_SIZE, result->value->cstring);
    // The phone puts the parser in brackets on a second line; keep only the summary.
    char *newline = strchr(s_notes[slot].result, '\n');
    if (newline) *newline = '\0';
    store_meta(slot);
    redraw(s_history_layer);
  }
  if (current) {
    cancel_timer(&s_timeout_timer);
    s_sending_id = 0;
  }
  bool was_failed = s_failed_window && window_stack_get_top_window() == s_failed_window;
  if (id && id == s_shown_id && (current || was_failed)) {
    if (was_failed) window_stack_remove(s_failed_window, false);
    show_success();
  } else if (!is_saving() && strcmp(s_hero, "READY") == 0) {
    show_ready();
  }
  send_waiting();
}

static void connection_changed(bool connected) {
  if (!connected) return;
  for (int s = 0; s < MAX_NOTES; s++) s_tried[s] = false;
  send_waiting();
}

// ---- Windows ----

static void push_window(Window **window, WindowHandlers handlers, ClickConfigProvider clicks) {
  if (*window) window_destroy(*window);
  *window = window_create();
  window_set_background_color(*window, C_SCREEN);
  window_set_window_handlers(*window, handlers);
  if (clicks) window_set_click_config_provider(*window, clicks);
  window_stack_push(*window, true);
}

static Layer *add_canvas(Window *window, LayerUpdateProc draw) {
  Layer *root = window_get_root_layer(window);
  Layer *layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(layer, draw);
  layer_add_child(root, layer);
  return layer;
}

static void remove_canvas(Layer **layer) {
  layer_destroy(*layer);
  *layer = NULL;
}

// Text that scrolls between the title and the bottom, used by the review and detail screens.
typedef struct {
  ScrollLayer *scroll;
  TextLayer *text;
} ScrollText;

static ScrollText s_review_text, s_detail_text;

static ScrollText add_scroll_text(Window *window, const char *text, int bottom_pad) {
  Layer *root = window_get_root_layer(window);
  GRect b = layer_get_bounds(root);
  // A whole number of lines, so none is cut through the middle.
  int line = graphics_text_layout_get_content_size("A\nA", app_font(AF_BODY), GRect(0, 0, 100, 200),
                                                   GTextOverflowModeWordWrap, TEXT_ALIGN).h -
             graphics_text_layout_get_content_size("A", app_font(AF_BODY), GRect(0, 0, 100, 200),
                                                   GTextOverflowModeWordWrap, TEXT_ALIGN).h;
  int room = b.size.h - STATUS_H - 4 - bottom_pad;
  if (line > 0) room = room / line * line + 4;  // 4 for the tails of letters like "y"
  GRect frame = text_column(b, STATUS_H + 4, room);
  ScrollText st = { .scroll = scroll_layer_create(frame) };
  scroll_layer_set_shadow_hidden(st.scroll, true);
  layer_add_child(root, scroll_layer_get_layer(st.scroll));
  st.text = text_layer_create(GRect(0, 0, frame.size.w, 2000));
  text_layer_set_background_color(st.text, GColorClear);
  text_layer_set_text_color(st.text, C_ON_SCREEN);
  text_layer_set_font(st.text, app_font(AF_BODY));
  text_layer_set_overflow_mode(st.text, GTextOverflowModeWordWrap);
  text_layer_set_text_alignment(st.text, TEXT_ALIGN);
  text_layer_set_text(st.text, text);
  int h = graphics_text_layout_get_content_size(text, app_font(AF_BODY), GRect(0, 0, frame.size.w, 2000),
                                               GTextOverflowModeWordWrap, TEXT_ALIGN).h;
  scroll_layer_add_child(st.scroll, text_layer_get_layer(st.text));
  scroll_layer_set_content_size(st.scroll, GSize(frame.size.w, h + 4));
  return st;
}

static void remove_scroll_text(ScrollText *st) {
  text_layer_destroy(st->text);
  scroll_layer_destroy(st->scroll);
  *st = (ScrollText) { 0 };
}

static bool scroll_overflows(const ScrollText *st) {
  return scroll_layer_get_content_size(st->scroll).h > layer_get_frame(scroll_layer_get_layer(st->scroll)).size.h;
}

// The ScrollLayer keeps the offset within the text.
static void scroll_by(const ScrollText *st, int dy) {
  GPoint offset = scroll_layer_get_content_offset(st->scroll);
  scroll_layer_set_content_offset(st->scroll, GPoint(0, offset.y - dy), true);
}

// ---- Review: check the text before it's saved (off by default) ----

static bool s_review_scrolling;

static void review_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  draw_chrome(ctx, b, "REVIEW", C_ON_SCREEN, true);
  int ax = action_bar_icon_x(b);
  GPoint up = GPoint(ax, btn_up_y(b)), select = GPoint(ax, btn_select_y(b)), down = GPoint(ax, btn_down_y(b));
  if (s_review_scrolling) {
    draw_icon_chevron(ctx, up, true, ACTION_ICON_COLOR);
    draw_icon_close(ctx, select, ACTION_ICON_COLOR);
    draw_icon_chevron(ctx, down, false, ACTION_ICON_COLOR);
  } else {
    draw_icon_redo_review(ctx, up, ACTION_ICON_COLOR);
    draw_icon_checkmark(ctx, select, ACTION_ICON_COLOR);
    draw_icon_add_record(ctx, down, ACTION_ICON_COLOR);
  }
  if (s_review_text.scroll && scroll_overflows(&s_review_text)) {
    int h = app_font_h(AF_FOOTER);
    int pad = PBL_IF_ROUND_ELSE(b.size.h * 12 / 100, 4);
    draw_line_of_text(ctx, s_review_scrolling ? "Select: done" : "Hold: scroll", AF_FOOTER,
                      text_column(b, b.size.h - pad - h, h + 2), C_DIM, TEXT_ALIGN, GTextOverflowModeTrailingEllipsis);
  }
}

static void dictate_later(void *context) { start_dictation(); }

static void review_select(ClickRecognizerRef recognizer, void *context) {
  if (s_review_scrolling) {
    s_review_scrolling = false;
    redraw(s_review_layer);
    return;
  }
  save_draft();
  window_stack_remove(s_review_window, true);
}

static void review_hold_select(ClickRecognizerRef recognizer, void *context) {
  if (!scroll_overflows(&s_review_text)) return;
  s_review_scrolling = !s_review_scrolling;
  redraw(s_review_layer);
}

static void review_up_down(ClickRecognizerRef recognizer, void *context) {
  bool down = click_recognizer_get_button_id(recognizer) == BUTTON_ID_DOWN;
  if (s_review_scrolling) {
    scroll_by(&s_review_text, down ? SCROLL_STEP : -SCROLL_STEP);
    return;
  }
  // Up says it again, Down adds to it. The delay lets this screen slide away first.
  s_adding = down;
  window_stack_remove(s_review_window, true);
  app_timer_register(300, dictate_later, NULL);
}

static void review_clicks(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, review_select);
  window_long_click_subscribe(BUTTON_ID_SELECT, 0, review_hold_select, NULL);
  window_single_click_subscribe(BUTTON_ID_UP, review_up_down);
  window_single_click_subscribe(BUTTON_ID_DOWN, review_up_down);
}

static void review_load(Window *window) {
  s_review_scrolling = false;
  s_review_layer = add_canvas(window, review_draw);
  int pad = PBL_IF_ROUND_ELSE(layer_get_bounds(window_get_root_layer(window)).size.h * 12 / 100, 4);
  s_review_text = add_scroll_text(window, s_draft, app_font_h(AF_FOOTER) + pad + 2);
}

static void review_unload(Window *window) {
  remove_scroll_text(&s_review_text);
  remove_canvas(&s_review_layer);
}

static void show_review(void) {
  push_window(&s_review_window, (WindowHandlers) { .load = review_load, .unload = review_unload }, review_clicks);
}

// ---- Added ----

static AppTimer *s_exit_timer;

static void success_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  int w = b.size.w, h = b.size.h;
  int shift = h <= 168 ? 5 : 0;
  int slot = slot_of(s_shown_id);
  if (slot < 0) return;

  draw_chrome(ctx, b, "SAVED", C_DIM, false);
  GPoint c = GPoint(w / 2, h * 27 / 100 + shift);
  graphics_context_set_stroke_color(ctx, C_ON_SCREEN);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, c, 22);
  draw_check_big(ctx, GPoint(c.x, c.y + 2), 22, C_ON_SCREEN);

  int title_h = app_font_h(AF_TITLE);
  int y = h * 41 / 100 + shift;
  draw_line_of_text(ctx, "ADDED", AF_TITLE, GRect(0, y, w, title_h + 6), C_ON_SCREEN, GTextAlignmentCenter,
                    GTextOverflowModeFill);

  // Where it went ("Added 2 tasks to Inbox.md"), then what was said, dimmed, if there's room.
  int inset = PBL_IF_ROUND_ELSE(w / 7, 6);
  y += title_h + 4;
  GRect box = GRect(inset, y, w - 2 * inset, app_font_h(AF_STATUS) * 2 + 4);
  draw_line_of_text(ctx, s_notes[slot].result, AF_STATUS, box, C_ON_SCREEN, GTextAlignmentCenter,
                    GTextOverflowModeTrailingEllipsis);
  y += graphics_text_layout_get_content_size(s_notes[slot].result, app_font(AF_STATUS), box,
                                             GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter).h + 4;
  int room = h - y - PBL_IF_ROUND_ELSE(h * 12 / 100, 2);
  int line = app_font_h(AF_FOOTER);
  if (room >= line) {
    int lines = room / line > 2 ? 2 : room / line;
    draw_line_of_text(ctx, s_texts[slot], AF_FOOTER, GRect(inset, y, w - 2 * inset, lines * line + 2), C_DIM,
                      GTextAlignmentCenter, GTextOverflowModeTrailingEllipsis);
  }
}

static void exit_app(void *context) {
  s_exit_timer = NULL;
  // Older notes that were waiting are still going out. A failure stops that, so this ends.
  if (s_sending_id) {
    s_exit_timer = app_timer_register(1000, exit_app, NULL);
    return;
  }
  // Go back to the watchface instead of the app menu.
  exit_reason_set(APP_EXIT_ACTION_PERFORMED_SUCCESSFULLY);
  window_stack_pop_all(true);
}

static void success_select(ClickRecognizerRef recognizer, void *context) {
  window_stack_remove(s_success_window, true);
  app_timer_register(300, dictate_later, NULL);
}

static void success_clicks(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, success_select);
}

static void success_load(Window *window) {
  s_success_layer = add_canvas(window, success_draw);
  s_exit_timer = app_timer_register(AUTO_EXIT_MS, exit_app, NULL);
}

static void success_unload(Window *window) {
  cancel_timer(&s_exit_timer);
  remove_canvas(&s_success_layer);
}

static void show_success(void) {
  vibes_short_pulse();
  show_ready();
  // Looking at the history or already saying the next thing: the buzz is enough.
  if (window_stack_get_top_window() != s_home_window) return;
  push_window(&s_success_window, (WindowHandlers) { .load = success_load, .unload = success_unload },
              success_clicks);
}

// ---- Not saved ----

static char s_error[ERROR_SIZE];

static void failed_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  draw_chrome(ctx, b, "NOT SAVED", C_ON_SCREEN, true);
  int ax = action_bar_icon_x(b);
  draw_icon_redo_review(ctx, GPoint(ax, btn_up_y(b)), ACTION_ICON_COLOR);
  draw_glyph_clock(ctx, GPoint(ax, btn_select_y(b)), ACTION_ICON_COLOR);

  int h = app_font_h(AF_FOOTER);
  int bottom = b.size.h - PBL_IF_ROUND_ELSE(b.size.h * 14 / 100, 4);
  int top = STATUS_H + 4;
  draw_line_of_text(ctx, s_error, AF_HEADER, text_column(b, top, bottom - 2 * h - 6 - top), C_ON_SCREEN,
                    TEXT_ALIGN, GTextOverflowModeTrailingEllipsis);
  // In button order: Up, then Select.
  draw_line_of_text(ctx, "Up: try again", AF_FOOTER, text_column(b, bottom - 2 * h, h + 2), C_DIM, TEXT_ALIGN,
                    GTextOverflowModeFill);
  draw_line_of_text(ctx, "Select: later", AF_FOOTER, text_column(b, bottom - h, h + 2), C_DIM, TEXT_ALIGN,
                    GTextOverflowModeFill);
}

static void failed_up(ClickRecognizerRef recognizer, void *context) {
  retry_shown();
  window_stack_remove(s_failed_window, true);
}

static void failed_select(ClickRecognizerRef recognizer, void *context) {
  window_stack_remove(s_failed_window, true);
}

static void failed_clicks(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, failed_up);
  window_single_click_subscribe(BUTTON_ID_SELECT, failed_select);
}

static void failed_load(Window *window) { s_failed_layer = add_canvas(window, failed_draw); }
static void failed_unload(Window *window) { remove_canvas(&s_failed_layer); }

static void show_failed(const char *error) {
  vibes_double_pulse();
  copy_text(s_error, sizeof(s_error), error);
  show_ready();
  redraw(s_failed_layer);
  if (window_stack_get_top_window() != s_home_window) return;
  push_window(&s_failed_window, (WindowHandlers) { .load = failed_load, .unload = failed_unload }, failed_clicks);
}

// ---- One note from the history ----

static uint32_t s_detail_id;
static bool s_detail_deleting;
static char s_detail_buf[NOTE_SIZE + RESULT_SIZE + 4];

static void detail_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  int slot = slot_of(s_detail_id);
  const char *title = s_detail_deleting ? "DELETE?" : slot >= 0 && s_notes[slot].saved ? "SAVED" : "WAITING";
  draw_chrome(ctx, b, title, C_ON_SCREEN, true);
  GPoint c = GPoint(action_bar_icon_x(b), btn_select_y(b));
  if (s_detail_deleting) {
    draw_icon_checkmark(ctx, c, ACTION_ICON_COLOR);
  } else {
    draw_icon_trash(ctx, c, ACTION_ICON_COLOR);
  }
}

static void detail_select(ClickRecognizerRef recognizer, void *context) {
  if (!s_detail_deleting) {
    s_detail_deleting = true;
    redraw(s_detail_layer);
    return;
  }
  int slot = slot_of(s_detail_id);
  if (slot >= 0) delete_note(slot);
  show_ready();
  window_stack_remove(s_detail_window, true);
}

static void detail_up(ClickRecognizerRef recognizer, void *context) { scroll_by(&s_detail_text, -SCROLL_STEP); }
static void detail_down(ClickRecognizerRef recognizer, void *context) { scroll_by(&s_detail_text, SCROLL_STEP); }

static void detail_clicks(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, detail_select);
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 100, detail_up);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 100, detail_down);
}

static void detail_load(Window *window) {
  s_detail_layer = add_canvas(window, detail_draw);
  s_detail_text = add_scroll_text(window, s_detail_buf, PBL_IF_ROUND_ELSE(24, 2));
}

static void detail_unload(Window *window) {
  remove_scroll_text(&s_detail_text);
  remove_canvas(&s_detail_layer);
}

static void show_detail(int slot) {
  s_detail_id = s_notes[slot].id;
  s_detail_deleting = false;
  snprintf(s_detail_buf, sizeof(s_detail_buf), "%s%s%s", s_texts[slot], s_notes[slot].saved ? "\n\n" : "",
           s_notes[slot].saved ? s_notes[slot].result : "");
  push_window(&s_detail_window, (WindowHandlers) { .load = detail_load, .unload = detail_unload }, detail_clicks);
}

// ---- History ----

static int s_history_selected;
static int s_history_scroll;

// "Saved · 14:02", with the date when it's from another day.
static void format_meta(const NoteMeta *note, char *buf, size_t size) {
  time_t then_t = (time_t)note->time, now_t = time(NULL);
  struct tm then = *localtime(&then_t);
  struct tm now = *localtime(&now_t);
  bool today = then.tm_year == now.tm_year && then.tm_yday == now.tm_yday;
  bool h24 = clock_is_24h_style();
  char when[24];
  strftime(when, sizeof(when), today ? (h24 ? "%H:%M" : "%l:%M %p") : (h24 ? "%d %b %H:%M" : "%d %b %l:%M %p"), &then);
  snprintf(buf, size, "%s \xC2\xB7 %s", note->saved ? "Saved" : "Waiting", when[0] == ' ' ? when + 1 : when);
}

static void draw_history_row(GContext *ctx, int slot, int y, int w, bool selected) {
  int row_h = MENU_ROW_H;
  graphics_context_set_fill_color(ctx, selected ? C_BAR : C_SCREEN);
  graphics_fill_rect(ctx, GRect(0, y, w, row_h), 0, GCornerNone);
  GColor fg = selected ? C_ON_BAR : C_ON_SCREEN;
  int inset = PBL_IF_ROUND_ELSE(w / 9, 6);
  draw_note_tile(ctx, &s_notes[slot], GPoint(inset + MENU_TILE_SIZE / 2, y + row_h / 2), MENU_TILE_SIZE, fg);

  int x = inset + MENU_TILE_SIZE + 8;
  int text_w = w - x - PBL_IF_ROUND_ELSE(inset, 4);
  int title_h = app_font_h(AF_HEADER), meta_h = app_font_h(AF_FOOTER);
  int pad = (row_h - title_h - meta_h) / 2;
  draw_line_of_text(ctx, s_texts[slot], AF_HEADER, GRect(x, y + pad - 1, text_w, title_h + 2), fg,
                    GTextAlignmentLeft, GTextOverflowModeTrailingEllipsis);
  char meta[40];
  format_meta(&s_notes[slot], meta, sizeof(meta));
  draw_line_of_text(ctx, meta, AF_FOOTER, GRect(x, y + pad + title_h - 5, text_w, meta_h + 2),
                    selected ? C_ON_BAR : C_DIM, GTextAlignmentLeft, GTextOverflowModeTrailingEllipsis);
  if (!selected) {
    graphics_context_set_stroke_color(ctx, GColorDarkGray);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_line(ctx, GPoint(0, y + row_h - 1), GPoint(w, y + row_h - 1));
  }
}

static void history_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  bool empty = s_note_count == 0;
  draw_chrome(ctx, b, "HISTORY", C_ON_SCREEN, empty);
  if (empty) {
    draw_icon_record(ctx, GPoint(action_bar_icon_x(b), btn_select_y(b)), ACTION_ICON_COLOR);
    int w = PBL_IF_ROUND_ELSE(b.size.w, content_area_w(b));
    draw_line_of_text(ctx, "NO NOTES", AF_TITLE, GRect(0, b.size.h / 2 - 22, w, app_font_h(AF_TITLE) + 8),
                      C_ON_SCREEN, GTextAlignmentCenter, GTextOverflowModeFill);
    draw_line_of_text(ctx, "PRESS TO SPEAK", AF_STATUS, GRect(0, b.size.h / 2 + 16, w, app_font_h(AF_STATUS) + 4),
                      C_DIM, GTextAlignmentCenter, GTextOverflowModeFill);
    return;
  }
  for (int i = 0; i < s_note_count; i++) {
    int y = LIST_TOP + i * MENU_ROW_H - s_history_scroll;
    if (y < LIST_TOP || y >= b.size.h) continue;
    draw_history_row(ctx, s_order[i], y, b.size.w, i == s_history_selected);
  }
}

static void history_move(int step) {
  int next = s_history_selected + step;
  if (next < 0 || next >= s_note_count) return;
  s_history_selected = next;
  // Scroll by whole rows, keeping the selected one fully visible.
  int fit = (layer_get_bounds(s_history_layer).size.h - LIST_TOP) / MENU_ROW_H;
  if (fit < 1) fit = 1;
  int first = s_history_scroll / MENU_ROW_H;
  if (next < first) first = next;
  if (next >= first + fit) first = next - fit + 1;
  s_history_scroll = first * MENU_ROW_H;
  redraw(s_history_layer);
}

static void history_up(ClickRecognizerRef recognizer, void *context) { history_move(-1); }
static void history_down(ClickRecognizerRef recognizer, void *context) { history_move(1); }

static void history_select(ClickRecognizerRef recognizer, void *context) {
  if (s_note_count) {
    show_detail(s_order[s_history_selected]);
  } else {
    window_stack_remove(s_history_window, true);
    app_timer_register(300, dictate_later, NULL);
  }
}

static void history_clicks(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 150, history_up);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 150, history_down);
  window_single_click_subscribe(BUTTON_ID_SELECT, history_select);
}

static void history_load(Window *window) {
  s_history_selected = s_history_scroll = 0;
  s_history_layer = add_canvas(window, history_draw);
}

// Also runs when coming back from a note that was just deleted.
static void history_appear(Window *window) {
  if (s_history_selected >= s_note_count) s_history_selected = s_note_count ? s_note_count - 1 : 0;
  if (s_history_scroll > s_history_selected * MENU_ROW_H) s_history_scroll = s_history_selected * MENU_ROW_H;
  redraw(s_history_layer);
}

static void history_unload(Window *window) { remove_canvas(&s_history_layer); }

static void show_history(void) {
  push_window(&s_history_window,
              (WindowHandlers) { .load = history_load, .appear = history_appear, .unload = history_unload },
              history_clicks);
}

// ---- Dictation ----

#if defined(PBL_MICROPHONE)
static void dictation_done(DictationSession *session, DictationSessionStatus status, char *transcription,
                           void *context) {
  bool heard = status == DictationSessionStatusSuccess && transcription && transcription[0];
  if (s_adding) {
    // Whatever happened, go back to the review: a failed addition mustn't lose the note.
    s_adding = false;
    if (heard) {
      size_t len = strlen(s_draft);
      if (len + 2 < sizeof(s_draft)) {
        s_draft[len++] = ' ';
        copy_text(s_draft + len, sizeof(s_draft) - len, transcription);
      }
    }
    show_review();
    return;
  }
  if (heard) {
    copy_text(s_draft, sizeof(s_draft), transcription);
    if (s_review) {
      show_ready();
      show_review();
    } else {
      save_draft();
    }
    return;
  }
  switch (status) {
    case DictationSessionStatusFailureTranscriptionRejected:
    case DictationSessionStatusFailureTranscriptionRejectedWithError:
      show_ready();
      break;
    case DictationSessionStatusSuccess:
    case DictationSessionStatusFailureNoSpeechDetected:
      show_home("READY", "NO SPEECH HEARD");
      break;
    case DictationSessionStatusFailureConnectivityError:
      show_home("READY", "NO PHONE");
      break;
    case DictationSessionStatusFailureDisabled:
      show_home("READY", "DICTATION IS OFF");
      break;
    default:
      show_home("READY", "DICTATION FAILED");
      break;
  }
  send_waiting();
}
#endif

static void start_dictation(void) {
#if defined(PBL_MICROPHONE)
  dictation_session_start(s_dictation);
#else
  show_home("READY", "NO MICROPHONE");
  send_waiting();
#endif
}

// ---- Home window ----

static void home_select(ClickRecognizerRef recognizer, void *context) {
  if (!is_saving()) start_dictation();
}

static void home_up(ClickRecognizerRef recognizer, void *context) {
  if (!is_saving()) show_history();
}

static void home_down(ClickRecognizerRef recognizer, void *context) {
  if (is_saving()) return;
  s_review = !s_review;
  persist_write_bool(PERSIST_REVIEW, s_review);
  show_home("READY", s_review ? "REVIEW FIRST" : "SAVE RIGHT AWAY");
}

static void home_clicks(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, home_select);
  window_single_click_subscribe(BUTTON_ID_UP, home_up);
  window_single_click_subscribe(BUTTON_ID_DOWN, home_down);
}

static void home_load(Window *window) { s_home_layer = add_canvas(window, home_draw); }
static void home_unload(Window *window) { remove_canvas(&s_home_layer); }

#ifndef PBL_ROUND
static void minute_tick(struct tm *tick_time, TimeUnits changed) {
  Window *top = window_stack_get_top_window();
  if (top) layer_mark_dirty(window_get_root_layer(top));
}
#endif

// ---- App ----

#if defined(VT_DEMO)
// Screenshot builds (see .github/workflows/screenshots.yml): show one screen, no dictation.
static void show_demo(void) {
  s_review = false;
  for (int s = 0; s < MAX_NOTES; s++) delete_note(s);
  if (VT_DEMO == 1) return;
  const char *results[] = { "Added 1 note to Projects/Garden", "Added 1 task to Inbox.md", NULL,
                            "Added 2 tasks to Inbox.md" };
  const char *texts[] = { "Idee: Hochbeete am Zaun", "Morgen um halb neun Müll rausbringen", "Call the dentist",
                          "Email Sam on Monday at 10, it's urgent. Buy milk." };
  for (int i = 0; i < 4; i++) {
    s_shown_id = add_note(texts[i]);
    int slot = slot_of(s_shown_id);
    s_tried[slot] = true;
    if (results[i]) {
      s_notes[slot].saved = 1;
      copy_text(s_notes[slot].result, RESULT_SIZE, results[i]);
    }
  }
  copy_text(s_draft, sizeof(s_draft),
            VT_DEMO == 8 ? "Email Sam on Monday at 10, it's urgent. Then buy milk when I get to the grocery store, and "
                           "take the trash out in an hour. Übermorgen Mama anrufen."
                         : "Email Sam on Monday at 10, it's urgent.");
  if (VT_DEMO == 2) {
    s_notes[slot_of(s_shown_id)].saved = 0;
    s_sending_id = s_shown_id;
    show_home("SAVING", "ON YOUR PHONE");
  }
  if (VT_DEMO == 3) {
    show_success();
    cancel_timer(&s_exit_timer);
  }
  if (VT_DEMO == 4) show_failed("Couldn't save: Choose your Obsidian vault folder in Voice Tasks first");
  if (VT_DEMO == 5 || VT_DEMO == 8) show_review();
  if (VT_DEMO == 6) show_history();
  if (VT_DEMO == 7) show_detail(s_order[0]);
}
#endif

static void init(void) {
  s_csize = preferred_content_size();
  s_review = persist_read_bool(PERSIST_REVIEW);
  s_brain = gbitmap_create_with_resource(RESOURCE_ID_IMG_BRAIN_MIC);
  load_notes();

  app_message_register_inbox_received(inbox_received);
  app_message_register_outbox_failed(outbox_failed);
  app_message_open(512, NOTE_SIZE + 64);
  connection_service_subscribe((ConnectionHandlers) { .pebble_app_connection_handler = connection_changed });

#if defined(PBL_MICROPHONE)
  // Recording ends by itself: 2 seconds after you go silent on firmware that detects it (added to
  // PebbleOS on 2026-12-16, after v4.48.4), otherwise at the system's 15-second limit. Select ends
  // it sooner. Without the system's confirmation screen no other press is needed.
  s_dictation = dictation_session_create(NOTE_SIZE, dictation_done, NULL);
  dictation_session_enable_confirmation(s_dictation, false);
#endif

  push_window(&s_home_window, (WindowHandlers) { .load = home_load, .unload = home_unload }, home_clicks);
#ifndef PBL_ROUND
  tick_timer_service_subscribe(MINUTE_UNIT, minute_tick);
#endif

#if defined(VT_DEMO)
  show_demo();
#else
  show_ready();
  // Opening the app is the "capture" button: start listening right away. Notes still waiting go
  // out after the new one, so they don't hold it up.
  start_dictation();
#endif
}

static void deinit(void) {
#ifndef PBL_ROUND
  tick_timer_service_unsubscribe();
#endif
  connection_service_unsubscribe();
#if defined(PBL_MICROPHONE)
  dictation_session_destroy(s_dictation);
#endif
  Window *windows[] = { s_detail_window, s_history_window, s_failed_window, s_success_window, s_review_window,
                        s_home_window };
  for (size_t i = 0; i < ARRAY_LENGTH(windows); i++) {
    if (windows[i]) window_destroy(windows[i]);
  }
  gbitmap_destroy(s_brain);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
