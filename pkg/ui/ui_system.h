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

// Keys of blood_ui_system_set. Empty data takes the thing away again.
#define UI_SYS_MENU_BAR      1u // u32 rev, items; every top-level item is a submenu
#define UI_SYS_STATUS_ITEM   2u // u32 rev, str symbol, str title, str tooltip, items
#define UI_SYS_POPUP_MENU    3u // u32 rev, f32 x, f32 y (window points), items
#define UI_SYS_ACCEPT_FILES  4u // u8 1
#define UI_SYS_DROP_VERDICT  5u // u8 1 when the view under the drag takes it
#define UI_SYS_SURFACES      6u // UI_SYS_SURFACE_BYTES for each slot
#define UI_SYS_FOCUS_SURFACE 7u // u32 slot
#define UI_SYS_DRAG_FILE     8u // u32 id, str file name, str uniform type identifier
#define UI_SYS_FILE_DONE     9u // u32 token, u8 1 when the file was written
#define UI_SYS_FRAME_LOG     12u // u8 1 starts noting when each frame of the window is shown
#define UI_SYS_FRAME_REPORT  11u // frames of UI_SYS_FRAME_NUMBERS u64 each, added to the file named by BLOOD_UI_FRAMES
#define UI_SYS_FRAME_NUMBERS 13u // ui.FrameLog.pack; an empty frame (number 0) begins a window
#define UI_SYS_FRAME_NAME    10u // str; answers content width << 32 | height in points
#define UI_SYS_FIELD_TEXT    32u // UTF-8: the focused field's text, for the input method; never a secure field's
#define UI_SYS_FIELD_TEXT_MAX 4096u

// Keys of blood_ui_system_get: returns the full length, and copies only when `cap` holds it all.
#define UI_SYS_NEXT_EVENT 16u // taken off the queue once copied
#define UI_SYS_APPEARANCE 17u // u32 UI_LOOK_*
#define UI_SYS_IDLE_MS    19u // u32 since the last key, click, wheel or pointer motion in the app
#define UI_SYS_DROP_PATHS 18u // key | token << 32: a str for each path; taken once copied
// UI_SYS_FRAME_TIME_BYTES a frame, oldest first, taken once copied: as many whole ones as fit in
// `cap`, and the bytes copied are returned.
#define UI_SYS_FRAME_TIMES 21u
#define UI_SYS_FRAME_WANTED 20u // 1 when BLOOD_UI_FRAMES names a file
#define UI_SYS_FRAME_TIME_BYTES 24u // u64 frame number, u64 ns when shown (all ones: never), u64 ns on the GPU

// Menu item stream.
#define UI_SYS_OP_ITEM      1u // u32 id, u8 flags, u8 mods, u32 key, str symbol, str title
#define UI_SYS_OP_SEPARATOR 2u
#define UI_SYS_OP_SUBMENU   3u // str title
#define UI_SYS_OP_END       4u
#define UI_SYS_OP_ROLE      5u // u8 role, str title
#define UI_SYS_OP_HELP      6u // str title: a submenu the system adds its help search to
#define UI_SYS_ITEM_ENABLED 1u
#define UI_SYS_ITEM_CHECKED 2u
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
#define UI_SYS_ROLE_LAST          17u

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

#define UI_LOOK_DARK            1u
#define UI_LOOK_REDUCE_MOTION   2u
#define UI_LOOK_MORE_CONTRAST   4u
#define UI_LOOK_LESS_CLEAR      8u // reduce transparency

// One placed slot: u32 slot, u32 flags, f32 x y w h, f32 radius, f32 clip x y w h, u32 0.
#define UI_SYS_SURFACE_BYTES   48u
#define UI_SYS_SURFACE_VISIBLE 1u
#define UI_SYS_SURFACE_CLIPPED 2u
#define UI_SYS_MAX_SURFACES    64u

#define UI_SYS_MAX_BYTES   (1u << 20) // one message or payload
#define UI_SYS_MAX_QUEUED  256u       // events not yet read
#define UI_SYS_MAX_DROPS   16u        // drops not yet read

// UI_EV_DROP phases (mods bits 0..1); mods >> 8 is the payload token of a UI_DROP_FILES event.
#define UI_DROP_OVER  0u
#define UI_DROP_LEAVE 1u
#define UI_DROP_FILES 2u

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
} UiSysSurface;

// Supplied by the host. `set` sees only messages ui_system_check accepted; `wake` makes the
// app's event wait return, after an event was queued.
static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len);
static bool     ui_system_platform_look(uint32_t *bits_out);
static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap);
static void     ui_system_platform_wake(void);
static bool     ui_system_platform_idle(uint32_t *ms_out);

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
static uint32_t        g_sys_token;
static bool            g_sys_reader;

static inline void sys_wipe(void *ptr, size_t len) {
    volatile uint8_t *p = ptr;
    while (len-- > 0u) *p++ = 0u;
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
            if (out->flags > (UI_SYS_ITEM_ENABLED | UI_SYS_ITEM_CHECKED) || out->mods > 15u ||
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
    if (ui_sys_u32(r) != 0u || out->flags > 3u || out->rect[2] < 0.0f || out->rect[3] < 0.0f ||
        out->radius < 0.0f || out->clip[2] < 0.0f || out->clip[3] < 0.0f) r->bad = true;
    return !r->bad;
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

// Whether `data` is a whole, well-formed message for `key`.
static inline bool ui_system_check(uint64_t key, const uint8_t *data, uint64_t len) {
    UiSysReader r = ui_sys_reader(data, len);
    if (r.bad) return false;
    if (key == UI_SYS_FIELD_TEXT) return len <= UI_SYS_FIELD_TEXT_MAX;
    if (len == 0u) return (key >= UI_SYS_MENU_BAR && key <= UI_SYS_FOCUS_SURFACE) || key == UI_SYS_FRAME_LOG;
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
        case UI_SYS_FOCUS_SURFACE:
            (void)ui_sys_u32(&r);
            return !r.bad && r.at == r.end;
        case UI_SYS_DRAG_FILE: {
            (void)ui_sys_u32(&r);
            UiSysStr name = ui_sys_str(&r);
            UiSysStr type = ui_sys_str(&r);
            if (r.bad || r.at != r.end || name.len == 0u || name.len > 255u || type.len == 0u || type.len > 255u) return false;
            // The name becomes one component of a path the receiver chose.
            if (memchr(name.ptr, '/', name.len) || memchr(name.ptr, ':', name.len) || name.ptr[0] == '.') return false;
            return true;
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

static inline UiSysRec *sys_rec_new(uint64_t host, uint64_t len) {
    if (len > UI_SYS_MAX_BYTES) return NULL;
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

static inline bool ui_system_pending(void) {
    sys_lock();
    bool any = g_sys_events.count > 0u;
    sys_unlock();
    return any;
}

// Wipes and drops what is still queued for `host`.
static inline void ui_system_forget_host(uint64_t host) {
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
    if (!ui_system_check(key, data, len)) return 0u;
    if (key == UI_SYS_FRAME_REPORT) return sys_frame_report(data, len);
    return ui_system_platform_set(host, (uint32_t)key, data, len);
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
static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len) {
    (void)host; (void)key; (void)data; (void)len;
    return 0u;
}
static bool ui_system_platform_look(uint32_t *bits_out) { (void)bits_out; return false; }
static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap) {
    (void)host; (void)out; (void)cap;
    return 0u;
}
static void ui_system_platform_wake(void) {}
static bool ui_system_platform_idle(uint32_t *ms_out) { (void)ms_out; return false; }
#endif
