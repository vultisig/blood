// What an app and the desktop tell each other beside frames and input: the app's own menus, the
// status item, the look the system asks for, files dropped, dragged out or opened, and native
// views placed under `View.surface` slots. This header holds the queue and checks every message
// from Blood. The shell of each host includes it once: it defines blood_ui_system_{set,get} over
// the three `ui_system_platform_*` functions the host supplies (stubs where it has none).
// A payload can carry a secret (a link that pairs a device), so every record is overwritten
// before it is freed, and nothing here is ever printed.
// The layouts below match pkg/ui/system.blood. Integers are little-endian; a string is a u32
// length and that many bytes of UTF-8 without NUL.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static SRWLOCK g_sys_mu = SRWLOCK_INIT;
static void sys_lock(void) { AcquireSRWLockExclusive(&g_sys_mu); }
static void sys_unlock(void) { ReleaseSRWLockExclusive(&g_sys_mu); }
#else
#include <pthread.h>
static pthread_mutex_t g_sys_mu = PTHREAD_MUTEX_INITIALIZER;
static void sys_lock(void) { pthread_mutex_lock(&g_sys_mu); }
static void sys_unlock(void) { pthread_mutex_unlock(&g_sys_mu); }
#endif
#include "ui_host_abi.h"

// Taken numbers. Add a new one here first, in the range of its topic; `set` and `get` share them.
//   Keys    1..31  system: 1..15 set, 16..21 get; 22..31 are free
//           32..63 accessibility and input: 32, 33
//           64..95 frame recorder: 64..67
//           96..127 motion that the host carries out: 96..98
//   Records (UI_SYS_EV_*) 1..13
//   Events of the inbox (ui_host_abi.h, ui_inbox.h, window/core.blood) 1..21 and 256; 22 is set
//           aside for accessibility, 23 for secure text; the runner's own 0x4002
// system_host_test.c does not compile when two keys are the same.

// Keys of blood_ui_system_set. Empty data takes the thing away again.
#define UI_SYS_MENU_BAR      1u // u32 rev, items; every top-level item is a submenu
#define UI_SYS_STATUS_ITEM   2u // u32 rev, str symbol, str title, str tooltip, items
#define UI_SYS_POPUP_MENU    3u // u32 rev, f32 x, f32 y (window points), items
#define UI_SYS_ACCEPT_FILES  4u // u8 UI_SYS_TAKES_*
#define UI_SYS_DROP_VERDICT  5u // u8 1 when the view under the drag takes it
#define UI_SYS_SURFACES      6u // UI_SYS_SURFACE_BYTES for each slot
#define UI_SYS_FOCUS_SURFACE 7u // u32 slot
#define UI_SYS_DRAG_FILE     8u // u32 id, str file name, str uniform type identifier
#define UI_SYS_FILE_DONE     9u // u32 token, u8 1 when the file was written
#define UI_SYS_FRAME_LOG     64u // u8 1 starts noting when each frame of the window is shown
#define UI_SYS_FRAME_REPORT  65u // frames of UI_SYS_FRAME_NUMBERS u64 each, added to the file named by BLOOD_UI_FRAMES
#define UI_SYS_FRAME_NUMBERS 13u // ui.FrameLog.pack; an empty frame (number 0) begins a window
#define UI_SYS_FRAME_NAME    10u // str; answers content width << 32 | height in points
#define UI_SYS_DRAG_PICTURE  11u // u32 id, str file name, u32 picture, u32 picture shown at the pointer or 0
// The two below are answered here, on every platform.
#define UI_SYS_PICTURE        12u // the bytes of a PNG, JPEG, ...; answers token | UI_PICTURE_* << 32
#define UI_SYS_PICTURE_FORGET 13u // key | token << 32, no data; token 0 for all
#define UI_SYS_DATE_FIELD    14u // u32 slot, u32 year, u32 month, u32 day, str label; the slot alone takes it away
#define UI_SYS_ALERT         15u // UiSysAlert; nothing: none. Without data too it answers whether the host can
#define UI_SYS_FIELD_TEXT    32u // UTF-8: the focused field's text, for the input method; never a secure field's
#define UI_SYS_FIELD_TEXT_MAX 4096u
#define UI_SYS_FORGET_TEXTS  34u // no data: drop the words that the text caches hold
#define UI_SYS_TEXT_AREA     35u // ui_text_area.h: what changed in the text of an editor of many lines, for a screen reader; never a secret one's
#define UI_SYS_CARET_MOVED   33u // no data: caret or selection of the focused field moved, for a screen reader; never a secret field's

// Keys of blood_ui_system_get: returns the full length, and copies only when `cap` holds it all.
#define UI_SYS_NEXT_EVENT 16u // taken off the queue once copied
#define UI_SYS_APPEARANCE 17u // u32 UI_LOOK_*
#define UI_SYS_IDLE_MS    19u // u32 since the last key, click, wheel or pointer motion in the app
#define UI_SYS_DROP_PATHS 18u // key | token << 32: a str for each path; taken once copied
// UI_SYS_FRAME_TIME_BYTES a frame, oldest first, taken once copied: as many whole ones as fit in
// `cap`, and the bytes copied are returned.
#define UI_SYS_FRAME_TIMES 66u
#define UI_SYS_SPINS        96u // strokes that move by themselves, UiSysSpin each; without data: none, and answers whether the host can
#define UI_SYS_COUNTDOWNS   97u // seconds left that run by themselves, UiSysCountdown each; without data: none, and answers whether the host can
#define UI_SYS_CARET        98u // UiSysCaret, or nothing: none. Without data too it answers whether the host can
#define UI_SYS_FRAME_WANTED 67u // 1 when BLOOD_UI_FRAMES names a file
#define UI_SYS_FRAME_TIME_BYTES 24u // u64 frame number, u64 ns when shown (0: not known, all ones: never, one less: UI_FRAME_UNCHANGED), u64 ns on the GPU
#define UI_SYS_PICTURE_BYTES 20u // key | token << 32: taken once copied
#define UI_SYS_DATE_SIZE     21u // u32 u32 width and height in points of a date field; nothing where there is none

#define UI_SYS_TAKES_FILES    1u
#define UI_SYS_TAKES_PICTURES 2u // picture data that is not a file

// What a picture is, told by its first bytes and nothing else.
#define UI_PICTURE_PNG  1u
#define UI_PICTURE_JPEG 2u
#define UI_PICTURE_HEIC 3u
#define UI_PICTURE_WEBP 4u
#define UI_PICTURE_GIF  5u
#define UI_PICTURE_TIFF 6u

// Menu item stream.
#define UI_SYS_OP_ITEM      1u // u32 id, u8 flags, u8 mods, u32 key, str symbol, str title
#define UI_SYS_OP_SEPARATOR 2u
#define UI_SYS_OP_SUBMENU   3u // str title
#define UI_SYS_OP_END       4u
#define UI_SYS_OP_ROLE      5u // u8 role, str title
#define UI_SYS_OP_HELP      6u // str title: a submenu the system adds its help search to
#define UI_SYS_ITEM_ENABLED 1u
#define UI_SYS_ITEM_CHECKED 2u
#define UI_SYS_ITEM_AT_POINT 4u // a pop-up menu opens with it at the point
#define UI_SYS_MENU_DEPTH   8u

#define UI_SYS_ROLE_ABOUT         1u
#define UI_SYS_ROLE_HIDE          2u
#define UI_SYS_ROLE_HIDE_OTHERS   3u
#define UI_SYS_ROLE_SHOW_ALL      4u
#define UI_SYS_ROLE_QUIT          5u
#define UI_SYS_ROLE_UNDO          6u
#define UI_SYS_ROLE_REDO          7u
#define UI_SYS_ROLE_CUT           8u
#define UI_SYS_ROLE_COPY          9u
#define UI_SYS_ROLE_PASTE         10u
#define UI_SYS_ROLE_SELECT_ALL    11u
#define UI_SYS_ROLE_MINIMIZE      12u
#define UI_SYS_ROLE_ZOOM          13u
#define UI_SYS_ROLE_CLOSE         14u
#define UI_SYS_ROLE_FULL_SCREEN   15u
#define UI_SYS_ROLE_ALL_TO_FRONT  16u
#define UI_SYS_ROLE_SERVICES      17u
#define UI_SYS_ROLE_IMPORT        18u // the system fills it with the cameras of nearby devices
#define UI_SYS_ROLE_LAST          18u

// UI_SYS_NEXT_EVENT records: a u8 kind, then what the kind says.
#define UI_SYS_EV_MENU         1u // u8 key of the menu, u32 rev, u32 id
#define UI_SYS_EV_POPUP_CLOSED 2u // u32 rev
#define UI_SYS_EV_APPEARANCE   3u // u32 UI_LOOK_*
#define UI_SYS_EV_OPEN         4u // u8 1 for a file, str path or link
#define UI_SYS_EV_FILE_WANTED  5u // u32 drag id, u32 token, str path to write
#define UI_SYS_EV_DRAG_ENDED   6u // u32 drag id, u8 1 when something took it
#define UI_SYS_EV_SURFACE      7u // u32 slot, u8 1 when its view got the keyboard, u32 u32 host low, high
#define UI_SYS_EV_REOPEN       8u // u8 1 when a window is showing (Dock click, second launch)
#define UI_SYS_EV_QUIT         9u // the app is asked to quit and no window is open
#define UI_SYS_EV_DATE         10u // u32 slot, u32 year, u32 month, u32 day, u32 u32 host low, high
#define UI_SYS_EV_ALERT        12u // u32 rev, u32 button
#define UI_SYS_EV_ALERT_TEXT   13u // u32 rev, str what the field holds
#define UI_SYS_EV_CARET        11u // u32 rev, u32 u32 host low, high: the host shows the caret of place `rev`

#define UI_LOOK_DARK            1u
#define UI_LOOK_REDUCE_MOTION   2u
#define UI_LOOK_MORE_CONTRAST   4u
#define UI_LOOK_LESS_CLEAR      8u // reduce transparency

// One placed slot: u32 slot, u32 flags, f32 x y w h, f32 radius, f32 clip x y w h, u32 0.
#define UI_SYS_SURFACE_BYTES   52u
#define UI_SYS_SURFACE_VISIBLE 1u
#define UI_SYS_SURFACE_CLIPPED 2u
#define UI_SYS_SURFACE_LEAVING 8u // fades out; seen only
#define UI_SYS_SURFACE_OVERLAY 4u // inside a `Style.overlay` box: above what Blood draws as overlay
#define UI_SYS_MAX_SURFACES    64u
#define UI_SYS_MAX_SPINS       16u
#define UI_SYS_FILL_MIN_NS     50000000uLL
#define UI_SYS_FILL_MAX_NS     3600000000000uLL
#define UI_SYS_MAX_COUNTDOWNS  16u
#define UI_SYS_COUNTDOWN_MAX_S 120u // the host keeps a picture of each number
#define UI_SYS_COUNTDOWN_KEYS  (2u * UI_SYS_COUNTDOWN_MAX_S + 1u)
#define UI_SYS_COUNTDOWN_MOVE  0.25f // of a second: how long the arc takes to its new place

#define UI_SYS_MAX_BYTES   (1u << 20) // one message or payload
#define UI_SYS_MAX_QUEUED  256u       // events not yet read
#define UI_SYS_MAX_DROPS   16u        // drops not yet read

// Pictures not yet read. One too many pushes out the oldest.
#define UI_SYS_MAX_PICTURE       (64u << 20)
#define UI_SYS_MAX_PICTURE_BYTES (256u << 20) // all together
#define UI_SYS_MAX_PICTURES      32u
#define UI_SYS_PICTURE_REF_BYTES 9u // u32 token, u8 UI_PICTURE_*, u32 length

// UI_EV_DROP phases (mods bits 0..1); mods >> 8 is the payload token of a UI_DROP_FILES event. With
// UI_DROP_PICTURES the drag holds pictures, and the payload is UI_SYS_PICTURE_REF_BYTES for each.
#define UI_DROP_OVER  0u
#define UI_DROP_LEAVE 1u
#define UI_DROP_FILES 2u
#define UI_DROP_PICTURES 4u

typedef struct UiSysReader {
    const uint8_t *at;
    const uint8_t *end;
    bool           bad;
} UiSysReader;

typedef struct UiSysStr {
    const uint8_t *ptr;
    uint32_t       len;
} UiSysStr;

typedef struct UiSysItem {
    uint8_t  op;
    uint8_t  flags;
    uint8_t  mods;
    uint8_t  role;
    uint32_t id;
    uint32_t key;
    UiSysStr symbol;
    UiSysStr title;
} UiSysItem;

typedef struct UiSysSurface {
    uint32_t slot;
    uint32_t flags;
    float    rect[4];
    float    radius;
    float    clip[4];
    float    alpha;
    float    scale; // `rect` is the view's own size times this
} UiSysSurface;

#define UI_SYS_TURNS    0u // an arc turns by `rate` radians a second, clockwise as seen
#define UI_SYS_FILLS    1u // an arc fills up from its first angle once every `period_ns`
#define UI_SYS_RUNS_ARC 2u // a window of an arc, `part` of its length, runs along it and off its end
#define UI_SYS_RUNS     3u // the same along a line or a quadratic curve

// In points of the window from its top left, and radians. `at`: centre, radius, first and last angle
// of an arc, or the three points of a curve. Angles are those at time 0 of blood_ui_now_ns, periods
// count from there, and a window has come `gone` of its way then. `ink` is linear sRGB, premultiplied.
typedef struct UiSysSpin {
    uint32_t kind;
    float at[6], half_w, ink[4], rate, part, gone;
    uint64_t period_ns;
} UiSysSpin;

// The seconds left of a period that starts at every multiple of `period` in Unix time, as those of
// one-time codes do: an arc that runs back from the top, round once at the full period, and the number
// at its centre. The arc is in `late` for the last `last` seconds and in `ink` before, the number always
// in `text`. Points of the window; inks linear sRGB, premultiplied.
typedef struct UiSysCountdown {
    float x, y, radius, half_w, size, ink[4], late[4], text[4];
    uint32_t period, last;
} UiSysCountdown;

// Where the caret stands, in points of the window. After UI_SYS_CARET_REST_NS without another one the
// host may show its own there, and says so with UI_SYS_EV_CARET. `ink` linear sRGB, premultiplied.
#define UI_SYS_CARET_BYTES   40u
#define UI_SYS_CARET_REST_NS 500000000uLL
typedef struct UiSysCaret {
    uint32_t rev, overlay; // 1: in a `Style.overlay` box
    float    rect[4], ink[4];
} UiSysCaret;

#define UI_SYS_MAX_ALERT_BUTTONS 4u
#define UI_SYS_BUTTON_PLAIN       0u
#define UI_SYS_BUTTON_DEFAULT     1u // Return
#define UI_SYS_BUTTON_CANCEL      2u // Esc
#define UI_SYS_BUTTON_DESTRUCTIVE 3u
// u32 rev, u32 enabled (a bit a button), str value, str title, str text, u8 1 with a field, str the
// field's label, u8 how many buttons, for each u8 UI_SYS_BUTTON_* and str title. The same rev again
// changes `enabled` alone.
typedef struct UiSysAlert {
    uint32_t rev, enabled, buttons;
    UiSysStr value, title, text, label;
    bool     field;
    uint8_t  role[UI_SYS_MAX_ALERT_BUTTONS];
    UiSysStr name[UI_SYS_MAX_ALERT_BUTTONS];
} UiSysAlert;

// Supplied by the host. `set` sees only messages ui_system_check accepted; `wake` makes the
// app's event wait return, after an event was queued.
static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len);
static bool     ui_system_platform_look(uint32_t *bits_out);
static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap);
static void     ui_system_platform_wake(void);
static bool     ui_system_platform_idle(uint32_t *ms_out);
static bool     ui_system_platform_date_size(uint32_t size_out[2]);

typedef struct UiSysRec {
    struct UiSysRec *next;
    uint64_t         host;
    uint32_t         token;
    uint32_t         len;
    uint8_t          data[];
} UiSysRec;

typedef struct UiSysList {
    UiSysRec *head;
    UiSysRec *tail;
    uint32_t  count;
} UiSysList;

static UiSysList       g_sys_events;
static UiSysList       g_sys_drops;
static UiSysList       g_sys_pictures;
static uint64_t        g_sys_picture_bytes;
static uint32_t        g_sys_picture_token;
static uint32_t        g_sys_token;
static bool            g_sys_reader;

static inline void sys_wipe(void *ptr, size_t len) {
    memset(ptr, 0, len);
    __asm__ volatile("" : : "r"(ptr) : "memory"); // read as far as the compiler knows
}

static inline void sys_rec_free(UiSysRec *rec) {
    sys_wipe(rec, sizeof(*rec) + rec->len);
    free(rec);
}

static inline void sys_list_push(UiSysList *list, UiSysRec *rec) {
    rec->next = NULL;
    if (list->tail) list->tail->next = rec;
    else list->head = rec;
    list->tail = rec;
    list->count++;
}

static inline UiSysRec *sys_list_unlink(UiSysList *list, UiSysRec *prev, UiSysRec *rec) {
    if (prev) prev->next = rec->next;
    else list->head = rec->next;
    if (list->tail == rec) list->tail = prev;
    list->count--;
    return rec->next;
}

static inline bool sys_utf8_ok(const uint8_t *s, uint64_t len) {
    uint64_t i = 0u;
    while (i < len) {
        uint8_t c = s[i];
        if (c == 0u) return false;
        if (c < 0x80u) { i++; continue; }
        uint32_t n = c >= 0xF0u ? 3u : (c >= 0xE0u ? 2u : 1u);
        if (c < 0xC2u || c > 0xF4u || len - i <= n) return false;
        uint8_t c1 = s[i + 1u];
        uint8_t lo = c == 0xE0u ? 0xA0u : (c == 0xF0u ? 0x90u : 0x80u);
        uint8_t hi = c == 0xEDu ? 0x9Fu : (c == 0xF4u ? 0x8Fu : 0xBFu);
        if (c1 < lo || c1 > hi) return false;
        for (uint32_t k = 2u; k <= n; k++) if ((s[i + k] & 0xC0u) != 0x80u) return false;
        i += n + 1u;
    }
    return true;
}

static inline UiSysReader ui_sys_reader(const uint8_t *data, uint64_t len) {
    bool bad = (!data && len > 0u) || len > UI_SYS_MAX_BYTES;
    return (UiSysReader){ .at = data, .end = bad || !data ? data : data + len, .bad = bad };
}

static inline bool sys_reader_need(UiSysReader *r, uint64_t n) {
    if (r->bad || (uint64_t)(r->end - r->at) < n) { r->bad = true; return false; }
    return true;
}

static inline uint8_t ui_sys_u8(UiSysReader *r) {
    return sys_reader_need(r, 1u) ? *r->at++ : 0u;
}

static inline uint32_t ui_sys_u32(UiSysReader *r) {
    if (!sys_reader_need(r, 4u)) return 0u;
    uint32_t v = (uint32_t)r->at[0] | (uint32_t)r->at[1] << 8 | (uint32_t)r->at[2] << 16 | (uint32_t)r->at[3] << 24;
    r->at += 4;
    return v;
}

static inline float ui_sys_f32(UiSysReader *r) {
    uint32_t bits = ui_sys_u32(r);
    float v = 0.0f;
    memcpy(&v, &bits, sizeof(v));
    // Not a number, infinite, or beyond any screen.
    if (!(v >= -1.0e6f && v <= 1.0e6f)) { r->bad = true; return 0.0f; }
    return v;
}

static inline UiSysStr ui_sys_str(UiSysReader *r) {
    uint32_t len = ui_sys_u32(r);
    if (!sys_reader_need(r, len)) return (UiSysStr){ 0 };
    UiSysStr out = { .ptr = r->at, .len = len };
    if (!sys_utf8_ok(out.ptr, len)) { r->bad = true; return (UiSysStr){ 0 }; }
    r->at += len;
    return out;
}

// The next menu item, or false at the end or when `r->bad`.
static inline bool ui_sys_item(UiSysReader *r, UiSysItem *out) {
    *out = (UiSysItem){ 0 };
    if (r->bad || r->at == r->end) return false;
    out->op = ui_sys_u8(r);
    switch (out->op) {
        case UI_SYS_OP_ITEM:
            out->id = ui_sys_u32(r);
            out->flags = ui_sys_u8(r);
            out->mods = ui_sys_u8(r);
            out->key = ui_sys_u32(r);
            out->symbol = ui_sys_str(r);
            out->title = ui_sys_str(r);
            if (out->flags > (UI_SYS_ITEM_ENABLED | UI_SYS_ITEM_CHECKED | UI_SYS_ITEM_AT_POINT) || out->mods > 15u ||
                out->key > 0xFFFFu || (out->key >= 0xD800u && out->key < 0xE000u) || out->title.len == 0u) r->bad = true;
            break;
        case UI_SYS_OP_SEPARATOR:
        case UI_SYS_OP_END:
            break;
        case UI_SYS_OP_SUBMENU:
        case UI_SYS_OP_HELP:
            out->title = ui_sys_str(r);
            break;
        case UI_SYS_OP_ROLE:
            out->role = ui_sys_u8(r);
            out->title = ui_sys_str(r);
            if (out->role == 0u || out->role > UI_SYS_ROLE_LAST || out->title.len == 0u) r->bad = true;
            break;
        default:
            r->bad = true;
    }
    return !r->bad;
}

static inline bool ui_sys_surface(UiSysReader *r, UiSysSurface *out) {
    if (r->bad || r->at == r->end) return false;
    out->slot = ui_sys_u32(r);
    out->flags = ui_sys_u32(r);
    for (int i = 0; i < 4; i++) out->rect[i] = ui_sys_f32(r);
    out->radius = ui_sys_f32(r);
    for (int i = 0; i < 4; i++) out->clip[i] = ui_sys_f32(r);
    out->alpha = ui_sys_f32(r);
    out->scale = ui_sys_f32(r);
    if (out->flags > 15u || !(out->alpha >= 0.0f && out->alpha <= 1.0f) || !(out->scale > 0.0f) || out->rect[2] < 0.0f || out->rect[3] < 0.0f ||
        out->radius < 0.0f || out->clip[2] < 0.0f || out->clip[3] < 0.0f) r->bad = true;
    return !r->bad;
}

static inline bool ui_sys_spin(UiSysReader *r, UiSysSpin *out) {
    if (r->bad || r->at == r->end) return false;
    out->kind = ui_sys_u32(r);
    for (int i = 0; i < 6; i++) out->at[i] = ui_sys_f32(r);
    out->half_w = ui_sys_f32(r);
    for (int i = 0; i < 4; i++) out->ink[i] = ui_sys_f32(r);
    out->rate = ui_sys_f32(r);
    out->part = ui_sys_f32(r);
    out->gone = ui_sys_f32(r);
    out->period_ns = ui_sys_u32(r);
    out->period_ns |= (uint64_t)ui_sys_u32(r) << 32;
    if (r->bad) return false;
    const float speed = out->rate < 0.0f ? -out->rate : out->rate;
    const bool runs = out->kind == UI_SYS_RUNS || out->kind == UI_SYS_RUNS_ARC;
    bool ok = out->kind <= UI_SYS_RUNS && out->half_w > 0.0f;
    if (out->kind != UI_SYS_RUNS) ok = ok && out->at[2] > 0.0f && out->at[4] > out->at[3];
    if (out->kind == UI_SYS_TURNS) ok = ok && speed >= 0.1f && speed <= 100.0f && out->period_ns == 0u;
    else ok = ok && speed == 0.0f && out->period_ns >= UI_SYS_FILL_MIN_NS && out->period_ns <= UI_SYS_FILL_MAX_NS;
    ok = ok && (runs ? out->part > 0.0f && out->part <= 1.0f && out->gone >= 0.0f && out->gone <= 1.0f : out->part == 0.0f && out->gone == 0.0f);
    for (int i = 0; i < 4; i++) ok = ok && out->ink[i] >= 0.0f && out->ink[i] <= 1.0f;
    if (!ok) r->bad = true;
    return ok;
}

static inline bool ui_sys_countdown(UiSysReader *r, UiSysCountdown *out) {
    if (r->bad || r->at == r->end) return false;
    float v[17];
    bool ok = true;
    for (int i = 0; i < 17; i++) v[i] = ui_sys_f32(r);
    *out = (UiSysCountdown){ v[0], v[1], v[2], v[3], v[4], { v[5], v[6], v[7], v[8] }, { v[9], v[10], v[11], v[12] }, { v[13], v[14], v[15], v[16] }, 0u, 0u };
    out->period = ui_sys_u32(r);
    out->last = ui_sys_u32(r);
    for (int i = 5; i < 17; i++) ok = ok && v[i] >= 0.0f && v[i] <= 1.0f;
    ok = ok && out->radius > 0.0f && out->half_w > 0.0f && out->size > 0.0f && out->size <= 100.0f &&
         out->period >= 2u && out->period <= UI_SYS_COUNTDOWN_MAX_S && out->last < out->period;
    if (!ok) r->bad = true;
    return !r->bad;
}

static inline bool ui_sys_alert(UiSysReader *r, UiSysAlert *out) {
    *out = (UiSysAlert){ 0 };
    out->rev = ui_sys_u32(r);
    out->enabled = ui_sys_u32(r);
    out->value = ui_sys_str(r);
    out->title = ui_sys_str(r);
    out->text = ui_sys_str(r);
    uint8_t field = ui_sys_u8(r);
    out->field = field == 1u;
    out->label = ui_sys_str(r);
    out->buttons = ui_sys_u8(r);
    if (r->bad || field > 1u || out->title.len == 0u || out->buttons == 0u || out->buttons > UI_SYS_MAX_ALERT_BUTTONS) { r->bad = true; return false; }
    for (uint32_t i = 0u; i < out->buttons; i++) {
        out->role[i] = ui_sys_u8(r);
        out->name[i] = ui_sys_str(r);
        if (out->role[i] > UI_SYS_BUTTON_DESTRUCTIVE || out->name[i].len == 0u) r->bad = true;
    }
    if (out->enabled >> out->buttons != 0u || r->at != r->end) r->bad = true;
    return !r->bad;
}

static inline bool ui_sys_caret(UiSysReader *r, UiSysCaret *out) {
    out->rev = ui_sys_u32(r);
    out->overlay = ui_sys_u32(r);
    for (int i = 0; i < 4; i++) out->rect[i] = ui_sys_f32(r);
    for (int i = 0; i < 4; i++) out->ink[i] = ui_sys_f32(r);
    bool ok = out->overlay <= 1u && out->rect[2] > 0.0f && out->rect[3] > 0.0f;
    for (int i = 0; i < 4; i++) ok = ok && out->ink[i] >= 0.0f && out->ink[i] <= 1.0f;
    if (!ok) r->bad = true;
    return !r->bad;
}

// The arc's way through one period: how much of it is seen (`level`, 1 all round) at each `at`, 0 to 1
// of the period, and in a straight line between. Returns how many, UI_SYS_COUNTDOWN_KEYS at most.
static inline uint32_t ui_sys_countdown_keys(uint32_t period, float *at, float *level) {
    uint32_t n = 0u;
    const float p = (float)period;
    for (uint32_t k = 0u; k < period; k++) {
        at[n] = (float)k / p;
        level[n++] = k == 0u ? 1.0f / p : (float)(period - k + 1u) / p;
        at[n] = ((float)k + UI_SYS_COUNTDOWN_MOVE) / p;
        level[n++] = (float)(period - k) / p;
    }
    at[n] = 1.0f;
    level[n++] = 1.0f / p;
    return n;
}

// The name becomes one component of a path the receiver chose.
static inline bool sys_file_name_ok(UiSysStr name) {
    return name.len > 0u && name.len <= 255u && !memchr(name.ptr, '/', name.len) &&
           !memchr(name.ptr, ':', name.len) && name.ptr[0] != '.';
}

static inline bool sys_check_items(UiSysReader *r, bool bar) {
    uint32_t depth = 0u;
    UiSysItem it;
    while (ui_sys_item(r, &it)) {
        bool opens = it.op == UI_SYS_OP_SUBMENU || it.op == UI_SYS_OP_HELP;
        if (bar && depth == 0u && !opens) return false;
        if (opens && ++depth > UI_SYS_MENU_DEPTH) return false;
        if (it.op == UI_SYS_OP_END && depth-- == 0u) return false;
    }
    return !r->bad && depth == 0u;
}

// A real day of the Gregorian calendar.
static inline bool ui_system_day_ok(uint32_t year, uint32_t month, uint32_t day) {
    static const uint8_t days[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (year < 1u || year > 9999u || month < 1u || month > 12u || day < 1u || day > days[month - 1u]) return false;
    bool leap = (year % 4u == 0u && year % 100u != 0u) || year % 400u == 0u;
    return month != 2u || day < 29u || leap;
}

// Whether `data` is a whole, well-formed message for `key`.
static inline bool ui_system_check(uint64_t key, const uint8_t *data, uint64_t len) {
    UiSysReader r = ui_sys_reader(data, len);
    if (r.bad) return false;
    if (key == UI_SYS_FIELD_TEXT) return len <= UI_SYS_FIELD_TEXT_MAX;
    if (key == UI_SYS_CARET_MOVED || key == UI_SYS_FORGET_TEXTS) return len == 0u;
    if (key == UI_SYS_TEXT_AREA) return len == 8u || len >= 32u; // The area itself checks the rest, against the text it has.
    if (len == 0u) return (key >= UI_SYS_MENU_BAR && key <= UI_SYS_FOCUS_SURFACE) || key == UI_SYS_FRAME_LOG || key == UI_SYS_SPINS || key == UI_SYS_COUNTDOWNS || key == UI_SYS_CARET || key == UI_SYS_ALERT;
    // A name for the user's settings: letters, digits, '.', '-' and '_'.
    if (key == UI_SYS_FRAME_NAME) {
        UiSysStr name = ui_sys_str(&r);
        if (r.bad || r.at != r.end || name.len == 0u || name.len > 64u) return false;
        for (uint32_t i = 0u; i < name.len; i++) {
            uint8_t c = name.ptr[i];
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
            if (!ok) return false;
        }
        return true;
    }
    switch (key) {
        case UI_SYS_MENU_BAR:
            (void)ui_sys_u32(&r);
            return sys_check_items(&r, true);
        case UI_SYS_STATUS_ITEM: {
            (void)ui_sys_u32(&r);
            UiSysStr symbol = ui_sys_str(&r);
            UiSysStr title = ui_sys_str(&r);
            (void)ui_sys_str(&r);
            return !r.bad && symbol.len + title.len > 0u && sys_check_items(&r, false);
        }
        case UI_SYS_POPUP_MENU:
            (void)ui_sys_u32(&r);
            (void)ui_sys_f32(&r);
            (void)ui_sys_f32(&r);
            return !r.bad && r.at != r.end && sys_check_items(&r, false);
        case UI_SYS_ACCEPT_FILES:
            return ui_sys_u8(&r) <= 3u && !r.bad && r.at == r.end;
        case UI_SYS_DROP_VERDICT:
        case UI_SYS_FRAME_LOG:
            return ui_sys_u8(&r) <= 1u && !r.bad && r.at == r.end;
        case UI_SYS_SURFACES: {
            UiSysSurface sf;
            uint32_t seen[UI_SYS_MAX_SURFACES];
            uint32_t n = 0u;
            while (ui_sys_surface(&r, &sf)) {
                if (n == UI_SYS_MAX_SURFACES) return false;
                for (uint32_t i = 0u; i < n; i++) if (seen[i] == sf.slot) return false;
                seen[n++] = sf.slot;
            }
            return !r.bad;
        }
        case UI_SYS_SPINS: {
            UiSysSpin sp;
            uint32_t n = 0u;
            while (ui_sys_spin(&r, &sp)) if (++n > UI_SYS_MAX_SPINS) return false;
            return !r.bad;
        }
        case UI_SYS_ALERT: {
            UiSysAlert al;
            return ui_sys_alert(&r, &al);
        }
        case UI_SYS_CARET: {
            UiSysCaret ct;
            return ui_sys_caret(&r, &ct) && r.at == r.end;
        }
        case UI_SYS_COUNTDOWNS: {
            UiSysCountdown cd;
            uint32_t n = 0u;
            while (ui_sys_countdown(&r, &cd)) if (++n > UI_SYS_MAX_COUNTDOWNS) return false;
            return !r.bad;
        }
        case UI_SYS_FOCUS_SURFACE:
            (void)ui_sys_u32(&r);
            return !r.bad && r.at == r.end;
        case UI_SYS_DRAG_FILE: {
            (void)ui_sys_u32(&r);
            UiSysStr name = ui_sys_str(&r);
            UiSysStr type = ui_sys_str(&r);
            return !r.bad && r.at == r.end && sys_file_name_ok(name) && type.len > 0u && type.len <= 255u;
        }
        case UI_SYS_DRAG_PICTURE: {
            (void)ui_sys_u32(&r);
            UiSysStr name = ui_sys_str(&r);
            uint32_t token = ui_sys_u32(&r);
            (void)ui_sys_u32(&r);
            return !r.bad && r.at == r.end && sys_file_name_ok(name) && token != 0u;
        }
        case UI_SYS_DATE_FIELD: {
            (void)ui_sys_u32(&r);
            if (!r.bad && r.at == r.end) return true;
            uint32_t year = ui_sys_u32(&r), month = ui_sys_u32(&r), day = ui_sys_u32(&r);
            UiSysStr label = ui_sys_str(&r);
            return !r.bad && r.at == r.end && label.len <= 255u && ui_system_day_ok(year, month, day);
        }
        case UI_SYS_FILE_DONE:
            (void)ui_sys_u32(&r);
            return ui_sys_u8(&r) <= 1u && !r.bad && r.at == r.end;
        case UI_SYS_FRAME_REPORT:
            return len % (UI_SYS_FRAME_NUMBERS * 8u) == 0u;
        default:
            return false;
    }
}

static inline uint8_t *sys_put_u32(uint8_t *at, uint32_t v) {
    for (int i = 0; i < 4; i++) at[i] = (uint8_t)(v >> (8 * i));
    return at + 4;
}

// Callers keep `len` within the limit of what they store.
static inline UiSysRec *sys_rec_new(uint64_t host, uint64_t len) {
    if (len > UI_SYS_MAX_PICTURE) return NULL;
    UiSysRec *rec = calloc(1u, sizeof(*rec) + (size_t)len);
    if (rec) {
        rec->host = host;
        rec->len = (uint32_t)len;
    }
    return rec;
}

// Queues `head` followed by `text` as a string when there is one.
static inline bool sys_emit(const uint8_t *head, uint32_t head_len, const uint8_t *text, uint64_t text_len, bool has_text) {
    if (has_text && (!text || text_len == 0u || text_len > UI_SYS_MAX_BYTES - 64u || !sys_utf8_ok(text, text_len))) return false;
    UiSysRec *rec = sys_rec_new(0u, head_len + (has_text ? 4u + text_len : 0u));
    if (!rec) return false;
    memcpy(rec->data, head, head_len);
    if (has_text) memcpy(sys_put_u32(rec->data + head_len, (uint32_t)text_len), text, (size_t)text_len);
    sys_lock();
    if (rec->data[0] == UI_SYS_EV_APPEARANCE) {
        // Only the latest look matters.
        for (UiSysRec *prev = NULL, *at = g_sys_events.head; at;) {
            if (at->data[0] != UI_SYS_EV_APPEARANCE) { prev = at; at = at->next; continue; }
            UiSysRec *gone = at;
            at = sys_list_unlink(&g_sys_events, prev, at);
            sys_rec_free(gone);
        }
    }
    bool room = g_sys_events.count < UI_SYS_MAX_QUEUED;
    if (room) sys_list_push(&g_sys_events, rec);
    sys_unlock();
    if (!room) { sys_rec_free(rec); return false; }
    ui_system_platform_wake();
    return true;
}

// Host to Blood; any thread. Each returns false (or 0) and keeps nothing when the queue is full or
// a string is not UTF-8.
static inline bool ui_system_emit_menu(uint32_t menu_key, uint32_t rev, uint32_t id) {
    uint8_t head[10] = { UI_SYS_EV_MENU, (uint8_t)menu_key };
    sys_put_u32(sys_put_u32(head + 2, rev), id);
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_popup_closed(uint32_t rev) {
    uint8_t head[5] = { UI_SYS_EV_POPUP_CLOSED };
    sys_put_u32(head + 1, rev);
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_appearance(uint32_t bits) {
    uint8_t head[5] = { UI_SYS_EV_APPEARANCE };
    sys_put_u32(head + 1, bits);
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_open(bool is_file, const uint8_t *target, uint64_t len) {
    uint8_t head[2] = { UI_SYS_EV_OPEN, is_file ? 1u : 0u };
    return sys_emit(head, sizeof(head), target, len, true);
}

static inline bool ui_system_emit_file_wanted(uint32_t drag_id, uint32_t token, const uint8_t *path, uint64_t len) {
    uint8_t head[9] = { UI_SYS_EV_FILE_WANTED };
    sys_put_u32(sys_put_u32(head + 1, drag_id), token);
    return sys_emit(head, sizeof(head), path, len, true);
}

static inline bool ui_system_emit_surface(uint64_t host, uint32_t slot, bool gained) {
    uint8_t head[14] = { UI_SYS_EV_SURFACE };
    uint8_t *at = sys_put_u32(head + 1, slot);
    *at++ = gained ? 1u : 0u;
    sys_put_u32(sys_put_u32(at, (uint32_t)host), (uint32_t)(host >> 32));
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_date(uint64_t host, uint32_t slot, uint32_t year, uint32_t month, uint32_t day) {
    if (!ui_system_day_ok(year, month, day)) return false;
    uint8_t head[25] = { UI_SYS_EV_DATE };
    uint8_t *at = sys_put_u32(sys_put_u32(head + 1, slot), year);
    at = sys_put_u32(sys_put_u32(at, month), day);
    sys_put_u32(sys_put_u32(at, (uint32_t)host), (uint32_t)(host >> 32));
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_caret(uint64_t host, uint32_t rev) {
    uint8_t head[13] = { UI_SYS_EV_CARET };
    sys_put_u32(sys_put_u32(sys_put_u32(head + 1, rev), (uint32_t)host), (uint32_t)(host >> 32));
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_alert(uint32_t rev, uint32_t button) {
    uint8_t head[9] = { UI_SYS_EV_ALERT };
    sys_put_u32(sys_put_u32(head + 1, rev), button);
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_alert_text(uint32_t rev, const uint8_t *text, uint64_t len) {
    uint8_t head[9] = { UI_SYS_EV_ALERT_TEXT };
    sys_put_u32(sys_put_u32(head + 1, rev), 0u);
    if (len == 0u) return sys_emit(head, 9u, NULL, 0u, false); // cleared
    return sys_emit(head, 5u, text, len, true);
}

static inline bool ui_system_emit_reopen(bool visible) {
    const uint8_t head[2] = { UI_SYS_EV_REOPEN, visible ? 1u : 0u };
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

static inline bool ui_system_emit_quit(void) {
    const uint8_t head[1] = { UI_SYS_EV_QUIT };
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

// Whether the program reads events at all; one that does not must be ended by the system.
static inline bool ui_system_has_reader(void) {
    sys_lock();
    bool any = g_sys_reader;
    sys_unlock();
    return any;
}

static inline bool ui_system_emit_drag_ended(uint32_t drag_id, bool taken) {
    uint8_t head[6] = { UI_SYS_EV_DRAG_ENDED };
    *sys_put_u32(head + 1, drag_id) = taken ? 1u : 0u;
    return sys_emit(head, sizeof(head), NULL, 0u, false);
}

// UI_PICTURE_*, or 0 for what is no picture.
static inline uint32_t ui_system_picture_kind(const uint8_t *p, uint64_t len) {
    if (!p || len < 16u) return 0u;
    if (memcmp(p, "\x89PNG\r\n\x1a\n", 8u) == 0) return UI_PICTURE_PNG;
    if (memcmp(p, "\xff\xd8\xff", 3u) == 0) return UI_PICTURE_JPEG;
    if (memcmp(p, "GIF87a", 6u) == 0 || memcmp(p, "GIF89a", 6u) == 0) return UI_PICTURE_GIF;
    if (memcmp(p, "II*\0", 4u) == 0 || memcmp(p, "MM\0*", 4u) == 0) return UI_PICTURE_TIFF;
    if (memcmp(p, "RIFF", 4u) == 0 && memcmp(p + 8, "WEBP", 4u) == 0) return UI_PICTURE_WEBP;
    if (memcmp(p + 4, "ftyp", 4u) == 0) {
        static const char brands[6][5] = { "heic", "heix", "heim", "heis", "mif1", "msf1" };
        for (int i = 0; i < 6; i++) if (memcmp(p + 8, brands[i], 4u) == 0) return UI_PICTURE_HEIC;
    }
    return 0u;
}

// With the lock held.
static inline UiSysRec *sys_picture_unlink(UiSysRec *prev, UiSysRec *rec) {
    g_sys_picture_bytes -= rec->len;
    return sys_list_unlink(&g_sys_pictures, prev, rec);
}

// Any thread. Copies a picture, in memory only, until it is read, forgotten, or the window `host`
// closes (0 for no window). Returns its token, or 0 when it is none or too large.
static inline uint32_t ui_system_put_picture(uint64_t host, const uint8_t *data, uint64_t len) {
    if (ui_system_picture_kind(data, len) == 0u) return 0u;
    UiSysRec *rec = sys_rec_new(host, len);
    if (!rec) return 0u;
    memcpy(rec->data, data, (size_t)len);
    UiSysRec *out = NULL;
    sys_lock();
    while (g_sys_pictures.head && (g_sys_pictures.count >= UI_SYS_MAX_PICTURES || g_sys_picture_bytes + len > UI_SYS_MAX_PICTURE_BYTES)) {
        UiSysRec *old = g_sys_pictures.head;
        (void)sys_picture_unlink(NULL, old);
        old->next = out;
        out = old;
    }
    g_sys_picture_token = g_sys_picture_token == 0xFFFFFFFFu ? 1u : g_sys_picture_token + 1u;
    uint32_t token = g_sys_picture_token;
    rec->token = token;
    sys_list_push(&g_sys_pictures, rec);
    g_sys_picture_bytes += len;
    sys_unlock();
    while (out) {
        UiSysRec *old = out;
        out = old->next;
        sys_rec_free(old);
    }
    return token;
}

// Any thread. The picture itself, now the caller's to end with sys_rec_free; NULL when it is gone.
static inline UiSysRec *ui_system_take_picture(uint32_t token) {
    if (token == 0u) return NULL;
    sys_lock();
    UiSysRec *prev = NULL, *at = g_sys_pictures.head;
    while (at && at->token != token) { prev = at; at = at->next; }
    if (at) (void)sys_picture_unlink(prev, at);
    sys_unlock();
    return at;
}

// Wipes one picture, or with token 0 all of `host`, or with host 0 as well every one.
static inline void ui_system_forget_pictures(uint64_t host, uint32_t token) {
    UiSysRec *gone = NULL;
    sys_lock();
    for (UiSysRec *prev = NULL, *at = g_sys_pictures.head; at;) {
        if ((token != 0u && at->token != token) || (host != 0u && at->host != host)) { prev = at; at = at->next; continue; }
        UiSysRec *rec = at;
        at = sys_picture_unlink(prev, at);
        rec->next = gone;
        gone = rec;
    }
    sys_unlock();
    while (gone) {
        UiSysRec *rec = gone;
        gone = rec->next;
        sys_rec_free(rec);
    }
}

static inline uint8_t *sys_put_picture_ref(uint8_t *at, uint32_t token, const uint8_t *data, uint64_t len) {
    at = sys_put_u32(at, token);
    *at++ = (uint8_t)ui_system_picture_kind(data, len);
    return sys_put_u32(at, (uint32_t)len);
}

static inline uint32_t sys_keep_drop(UiSysRec *rec) {
    UiSysRec *old = NULL;
    sys_lock();
    g_sys_token = g_sys_token == 0xFFFFFFu ? 1u : g_sys_token + 1u;
    uint32_t token = g_sys_token;
    rec->token = token;
    if (g_sys_drops.count == UI_SYS_MAX_DROPS) {
        old = g_sys_drops.head;
        (void)sys_list_unlink(&g_sys_drops, NULL, old);
    }
    sys_list_push(&g_sys_drops, rec);
    sys_unlock();
    if (old) sys_rec_free(old);
    return token;
}

// Keeps the pictures of one drop on `host` until Blood reads them, like ui_system_put_drop. What is
// no picture, and what is beyond the limits, is left out; 0 when nothing remains.
static inline uint32_t ui_system_put_picture_drop(uint64_t host, const UiSysStr *pictures, uint32_t count) {
    if (host == 0u || !pictures) return 0u;
    uint8_t refs[UI_SYS_MAX_PICTURES * UI_SYS_PICTURE_REF_BYTES];
    uint8_t *at = refs;
    uint64_t total = 0u;
    for (uint32_t i = 0u; i < count && at < refs + sizeof(refs); i++) {
        if (total + pictures[i].len > UI_SYS_MAX_PICTURE_BYTES) continue;
        uint32_t token = ui_system_put_picture(host, pictures[i].ptr, pictures[i].len);
        if (token == 0u) continue;
        total += pictures[i].len;
        at = sys_put_picture_ref(at, token, pictures[i].ptr, pictures[i].len);
    }
    if (at == refs) return 0u;
    UiSysRec *rec = sys_rec_new(host, (uint64_t)(at - refs));
    if (!rec) { ui_system_forget_pictures(host, 0u); return 0u; }
    memcpy(rec->data, refs, rec->len);
    return sys_keep_drop(rec);
}

// Keeps the paths of one drop on `host` until Blood reads them; the token goes into UI_EV_DROP.
static inline uint32_t ui_system_put_drop(uint64_t host, const UiSysStr *paths, uint32_t count) {
    if (host == 0u || !paths || count == 0u) return 0u;
    uint64_t total = 0u;
    for (uint32_t i = 0u; i < count; i++) {
        if (paths[i].len == 0u || !sys_utf8_ok(paths[i].ptr, paths[i].len)) return 0u;
        total += 4u + (uint64_t)paths[i].len;
        if (total > UI_SYS_MAX_BYTES) return 0u;
    }
    UiSysRec *rec = sys_rec_new(host, total);
    if (!rec) return 0u;
    uint8_t *at = rec->data;
    for (uint32_t i = 0u; i < count; i++) {
        at = sys_put_u32(at, paths[i].len);
        memcpy(at, paths[i].ptr, paths[i].len);
        at += paths[i].len;
    }
    return sys_keep_drop(rec);
}

// Whether a program that reads events has some to read. What nobody reads must not end every wait:
// the run loop would get no turn, and a quit that is to happen in it would never come.
static inline bool ui_system_pending(void) {
    sys_lock();
    bool any = g_sys_reader && g_sys_events.count > 0u;
    sys_unlock();
    return any;
}

// Wipes and drops what is still queued for `host`.
static inline void ui_system_forget_host(uint64_t host) {
    if (host == 0u) return;
    ui_system_forget_pictures(host, 0u);
    sys_lock();
    for (UiSysRec *prev = NULL, *at = g_sys_drops.head; at;) {
        if (at->host != host) { prev = at; at = at->next; continue; }
        UiSysRec *gone = at;
        at = sys_list_unlink(&g_sys_drops, prev, at);
        sys_rec_free(gone);
    }
    sys_unlock();
}

// The frame recorder's file. Only the environment names it, so a program cannot be made to write
// elsewhere through this key. The first report of the process replaces what the file held.
static const char *sys_frame_file(void) {
    const char *path = getenv("BLOOD_UI_FRAMES");
    return path && path[0] ? path : NULL;
}

static uint64_t sys_frame_report(const uint8_t *data, uint64_t len) {
    static bool begun = false; // under g_sys_mu
    const char *path = sys_frame_file();
    if (!path) return 0u;
    sys_lock();
    FILE *f = fopen(path, begun ? "ab" : "wb");
    bool ok = f != NULL;
    for (uint64_t at = 0u; ok && at + UI_SYS_FRAME_NUMBERS * 8u <= len; at += UI_SYS_FRAME_NUMBERS * 8u) {
        uint64_t n[UI_SYS_FRAME_NUMBERS] = { 0 };
        for (uint32_t i = 0u; i < UI_SYS_FRAME_NUMBERS * 8u; i++) n[i / 8u] |= (uint64_t)data[at + i] << (8u * (i % 8u));
        if (n[0] == 0u) {
            ok = fputs("window,kind,after,clock_ns,submit_ns,shown_ns,gpu_ns,update_ns,draw_ns,layout_ns,encode_ns,submit_work_ns,allocs\n", f) >= 0;
            continue;
        }
        for (uint32_t i = 0u; ok && i < UI_SYS_FRAME_NUMBERS; i++) {
            ok = fprintf(f, "%llu%c", (unsigned long long)n[i], i + 1u < UI_SYS_FRAME_NUMBERS ? ',' : '\n') > 0;
        }
    }
    if (f && fclose(f) != 0) ok = false;
    if (ok) begun = true;
    sys_unlock();
    return ok ? 1u : 0u;
}

uint64_t blood_ui_system_set(uint64_t host, uint64_t key, const uint8_t *data, uint64_t len) {
    if (key == UI_SYS_PICTURE) {
        uint32_t token = ui_system_put_picture(0u, data, len);
        return token == 0u ? 0u : ((uint64_t)ui_system_picture_kind(data, len) << 32 | token);
    }
    if ((key & 0xFFFFFFFFu) == UI_SYS_PICTURE_FORGET) {
        ui_system_forget_pictures(0u, (uint32_t)(key >> 32));
        return 1u;
    }
    if (!ui_system_check(key, data, len)) return 0u;
    if (key == UI_SYS_FRAME_REPORT) return sys_frame_report(data, len);
    uint64_t done = ui_system_platform_set(host, (uint32_t)key, data, len);
    if (key == UI_SYS_DRAG_PICTURE) {
        // The platform took them out if it is dragging them; if not, nobody else will.
        UiSysReader r = ui_sys_reader(data + len - 8u, 8u);
        for (int i = 0; i < 2; i++) {
            uint32_t token = ui_sys_u32(&r);
            if (token != 0u) ui_system_forget_pictures(0u, token);
        }
    }
    return done;
}

uint64_t blood_ui_system_get(uint64_t host, uint64_t key, uint8_t *out, uint64_t cap) {
    if (key == UI_SYS_APPEARANCE) {
        uint32_t bits = 0u;
        if (!ui_system_platform_look(&bits)) return 0u;
        if (out && cap >= 4u) sys_put_u32(out, bits);
        return 4u;
    }
    if (key == UI_SYS_FRAME_WANTED) return sys_frame_file() ? 1u : 0u;
    if (key == UI_SYS_FRAME_TIMES) return out ? ui_system_platform_frame_times(host, out, cap) : 0u;
    if (key == UI_SYS_IDLE_MS) {
        uint32_t ms = 0u;
        if (!ui_system_platform_idle(&ms)) return 0u;
        if (out && cap >= 4u) sys_put_u32(out, ms);
        return 4u;
    }
    if (key == UI_SYS_DATE_SIZE) {
        uint32_t size[2] = { 0u, 0u };
        if (!ui_system_platform_date_size(size)) return 0u;
        if (out && cap >= 8u) sys_put_u32(sys_put_u32(out, size[0]), size[1]);
        return 8u;
    }
    if ((key & 0xFFFFFFFFu) == UI_SYS_PICTURE_BYTES) {
        uint32_t token = (uint32_t)(key >> 32);
        uint64_t size = 0u;
        sys_lock();
        for (UiSysRec *at = g_sys_pictures.head; at && token != 0u; at = at->next) if (at->token == token) size = at->len;
        sys_unlock();
        if (size == 0u || !out || cap < size) return size;
        UiSysRec *rec = ui_system_take_picture(token);
        if (!rec) return 0u;
        memcpy(out, rec->data, (size_t)size);
        sys_rec_free(rec);
        return size;
    }
    bool drop = (key & 0xFFFFFFFFu) == UI_SYS_DROP_PATHS;
    if (!drop && key != UI_SYS_NEXT_EVENT) return 0u;
    UiSysList *list = drop ? &g_sys_drops : &g_sys_events;
    UiSysRec *taken = NULL;
    uint64_t len = 0u;
    sys_lock();
    if (!drop) g_sys_reader = true;
    UiSysRec *prev = NULL, *at = list->head;
    while (drop && at && (at->host != host || at->token != key >> 32)) { prev = at; at = at->next; }
    if (at) {
        len = at->len;
        if (out && cap >= len) {
            memcpy(out, at->data, (size_t)len);
            (void)sys_list_unlink(list, prev, at);
            taken = at;
        }
    }
    sys_unlock();
    if (taken) sys_rec_free(taken);
    return len;
}

#ifndef UI_SYSTEM_HAS_PLATFORM
// Linux and Windows have no native half yet: every request answers 0, and no event is ever queued.
// A host whose text caches can be emptied names the function that does it.
static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len) {
    (void)host; (void)key; (void)data; (void)len;
#ifdef UI_SYSTEM_FORGET_TEXTS
    if (key == UI_SYS_FORGET_TEXTS) return UI_SYSTEM_FORGET_TEXTS(host);
#endif
    return 0u;
}
static bool ui_system_platform_look(uint32_t *bits_out) { (void)bits_out; return false; }
static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap) {
    (void)host; (void)out; (void)cap;
    return 0u;
}
static void ui_system_platform_wake(void) {}
static bool ui_system_platform_idle(uint32_t *ms_out) { (void)ms_out; return false; }
static bool ui_system_platform_date_size(uint32_t size_out[2]) { (void)size_out; return false; }
#endif
