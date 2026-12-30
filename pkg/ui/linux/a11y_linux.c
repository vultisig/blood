// The accessibility tree for Linux screen readers: AT-SPI2 over D-Bus. The app keeps the tree the
// toolkit sends; a thread of its own answers for it. The accessibility bus is joined when the desktop
// says that something reads (org.a11y.Status: IsEnabled or ScreenReaderEnabled), so a desktop where
// nobody does pays for one question. What counts as an element, what a control's name covers and what
// may be pressed is shared with macOS (../mac/a11y_map.h, plain C).
// Not told: a caret and a selection, the value of a password or of a shown secret, rows not built yet.
#define _POSIX_C_SOURCE 200809L
#include "ui_linux.h"
#include <errno.h>

#if UI_LINUX_HAS_ATSPI
UI_LINUX_DEP_LIB("dbus-1");
#include <dbus/dbus.h>
#include "../ui_ime.h"
#include "../mac/a11y_map.h"
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ROOT "/org/a11y/atspi/accessible/root"
#define NODE "/org/a11y/atspi/accessible/"
#define NOBODY "/org/a11y/atspi/null"
#define I_ACC "org.a11y.atspi.Accessible"
#define I_APP "org.a11y.atspi.Application"
#define I_CMP "org.a11y.atspi.Component"
#define I_ACT "org.a11y.atspi.Action"
#define I_TXT "org.a11y.atspi.Text"
#define I_VAL "org.a11y.atspi.Value"
#define I_PROPS "org.freedesktop.DBus.Properties"
#define WINDOW_ID UINT64_MAX   // the window's own place, between the application and the tree
#define NONE UINT32_MAX
#define DEEP 256u
#define NEWS_CAP 1024u

// AtspiStateType and AtspiRole, by number: their header is no part of a build of this file.
enum { ST_ACTIVE = 1, ST_CHECKED = 4, ST_COLLAPSED = 5, ST_EDITABLE = 7, ST_ENABLED = 8, ST_EXPANDABLE = 9, ST_EXPANDED = 10, ST_FOCUSABLE = 11,
       ST_FOCUSED = 12, ST_MODAL = 16, ST_SELECTABLE = 22, ST_SELECTED = 23, ST_SENSITIVE = 24, ST_SHOWING = 25, ST_VISIBLE = 30, ST_INDETERMINATE = 32,
       ST_CHECKABLE = 41, ST_HAS_POPUP = 42, ST_READ_ONLY = 43 };
typedef struct { uint32_t n; const char *name; } Role;
static Role role_of(uint8_t role) {
    switch (role) {
        case UI_A11Y_ROLE_GRID:          return (Role){ 55, "table" };
        case UI_A11Y_ROLE_SCROLL_VIEW:   return (Role){ 49, "scroll pane" };
        case UI_A11Y_ROLE_LIST:          return (Role){ 31, "list" };
        case UI_A11Y_ROLE_LIST_ITEM:     return (Role){ 32, "list item" };
        case UI_A11Y_ROLE_HEADING:       return (Role){ 83, "heading" };
        case UI_A11Y_ROLE_LABEL:         return (Role){ 29, "label" };
        case UI_A11Y_ROLE_BUTTON:        return (Role){ 43, "push button" };
        case UI_A11Y_ROLE_TEXT_FIELD:    return (Role){ 79, "entry" };
        case UI_A11Y_ROLE_SECURE_FIELD:  return (Role){ 40, "password text" };
        case UI_A11Y_ROLE_SWITCH:        return (Role){ 62, "toggle button" };
        case UI_A11Y_ROLE_CHECK_BOX:     return (Role){ 7, "check box" };
        case UI_A11Y_ROLE_RADIO_BUTTON:  return (Role){ 44, "radio button" };
        case UI_A11Y_ROLE_DIALOG:        return (Role){ 16, "dialog" };
        case UI_A11Y_ROLE_EMBED:         return (Role){ 78, "embedded" };
        case UI_A11Y_ROLE_IMAGE:         return (Role){ 27, "image" };
        case UI_A11Y_ROLE_LINK:          return (Role){ 88, "link" };
        case UI_A11Y_ROLE_TAB:           return (Role){ 37, "page tab" };
        case UI_A11Y_ROLE_TAB_LIST:      return (Role){ 38, "page tab list" };
        case UI_A11Y_ROLE_MENU:          return (Role){ 33, "menu" };
        case UI_A11Y_ROLE_MENU_ITEM:     return (Role){ 35, "menu item" };
        case UI_A11Y_ROLE_SLIDER:        return (Role){ 51, "slider" };
        case UI_A11Y_ROLE_PROGRESS:      return (Role){ 42, "progress bar" };
        case UI_A11Y_ROLE_POP_UP_BUTTON: return (Role){ 11, "combo box" };
        default:                         return (Role){ 39, "panel" };
    }
}

typedef struct {
    UiA11yNode node;
    char      *label, *value, *help, *tag;
    uint32_t   up, first, last, next;   // places in `all`, right while `linked`
    uint64_t   seen;                    // the update that named it last
    bool       fresh;                   // came with that update
} Entry;

// What the thread tells the readers, in order.
typedef enum { NEWS_STATE, NEWS_NAME, NEWS_CHILDREN, NEWS_WINDOW, NEWS_SAY } NewsKind;
typedef struct { NewsKind kind; uint64_t id; const char *detail; int32_t a; char *text; } News;

struct UiLinuxA11y {
    pthread_mutex_t mu;        // the tree and the news; the thread never holds it while it waits
    pthread_t       thread;
    int             bell[2];
    bool            stop, heard, active;
    UiLinuxA11yHost host;
    char            title[256];
    Entry          *all;       // in the order the app declares them
    uint32_t        len, cap;
    uint32_t       *slots;     // id -> place + 1; a power of two
    uint32_t        slot_cap;
    bool            slotted, linked;
    uint32_t        first;     // of those with no parent
    uint64_t        focus, turn;
    News            news[NEWS_CAP];
    uint32_t        news_len;
    // The thread's own.
    DBusConnection *session, *bus;
    char            desk_name[256], desk_path[256];
};

static void drop_words(char **p) {
    if (*p) { ui_linux_wipe(*p, strlen(*p)); free(*p); *p = NULL; }
}
static void drop_entry(Entry *e) { drop_words(&e->label); drop_words(&e->value); drop_words(&e->help); drop_words(&e->tag); }

static char *dup_words(const uint8_t *bytes, uint64_t total, uint64_t at, uint64_t len) {
    if (!bytes || len == 0u || at > total || len > total - at || len >= (uint64_t)SIZE_MAX) return NULL;
    const uint8_t *p = bytes + at;
    const uint8_t *nul = memchr(p, 0, (size_t)len);
    size_t raw = nul ? (size_t)(nul - p) : (size_t)len;
    // libdbus ends the program when it is given bytes that are not UTF-8.
    size_t valid = ui_utf8_clamp(p, raw, raw);
    char *out = valid ? malloc(valid + 1u) : NULL;
    if (!out) return NULL;
    memcpy(out, p, valid);
    out[valid] = '\0';
    return out;
}

// ---- the tree

static uint32_t slot_of(uint64_t id, uint32_t cap) { return (uint32_t)((id * 0x9E3779B97F4A7C15uLL) >> 32) & (cap - 1u); }
static bool slot_all(UiLinuxA11y *a) {
    uint32_t want = 64u;
    while (want < a->cap * 2u) want *= 2u;
    if (want != a->slot_cap) {
        uint32_t *s = malloc((size_t)want * sizeof *s);
        if (!s) return false;
        free(a->slots);
        a->slots = s;
        a->slot_cap = want;
    }
    memset(a->slots, 0, (size_t)a->slot_cap * sizeof *a->slots);
    for (uint32_t i = 0u; i < a->len; i++) {
        uint32_t k = slot_of(a->all[i].node.id, a->slot_cap);
        while (a->slots[k]) k = (k + 1u) & (a->slot_cap - 1u);
        a->slots[k] = i + 1u;
    }
    a->slotted = true;
    return true;
}
static uint32_t place_of(UiLinuxA11y *a, uint64_t id) {
    if (!a->slotted && !slot_all(a)) {
        for (uint32_t i = 0u; i < a->len; i++) if (a->all[i].node.id == id) return i;
        return NONE;
    }
    if (!a->slot_cap) return NONE;
    for (uint32_t k = slot_of(id, a->slot_cap); a->slots[k]; k = (k + 1u) & (a->slot_cap - 1u))
        if (a->all[a->slots[k] - 1u].node.id == id) return a->slots[k] - 1u;
    return NONE;
}

// Parents and children by place. A ring of parents hangs nobody: its first edge that closes it is cut.
static void link_all(UiLinuxA11y *a) {
    if (a->linked) return;
    uint32_t last = NONE;
    a->first = NONE;
    for (uint32_t i = 0u; i < a->len; i++) {
        Entry *e = &a->all[i];
        e->first = e->last = e->next = NONE;
        e->up = e->node.parent ? place_of(a, e->node.parent) : NONE;
        if (e->up == i) e->up = NONE;
    }
    for (uint32_t i = 0u; i < a->len; i++) {
        uint32_t steps = 0u;
        for (uint32_t u = a->all[i].up; u != NONE; u = a->all[u].up)
            if (u == i || ++steps > DEEP) { a->all[i].up = NONE; break; }
    }
    for (uint32_t i = 0u; i < a->len; i++) {
        uint32_t u = a->all[i].up;
        uint32_t *f = u == NONE ? &a->first : &a->all[u].first, *l = u == NONE ? &last : &a->all[u].last;
        if (*l == NONE) *f = i; else a->all[*l].next = i;
        *l = i;
    }
    a->linked = true;
}

// The children a reader sees: a box that only lays things out gives its own instead, and what a
// control's name says is not said again. Counts them, and fills `out` up to `cap`.
static uint32_t shown(UiLinuxA11y *a, uint32_t from, uint32_t owner, uint64_t *out, uint32_t cap, uint32_t n, uint32_t deep) {
    for (uint32_t i = from; i != NONE && deep < DEEP; i = a->all[i].next) {
        const Entry *e = &a->all[i];
        if (ui_ax_is_layout(&e->node)) { n = shown(a, e->first, owner, out, cap, n, deep + 1u); continue; }
        if (owner != NONE && ui_ax_hides(a->all[owner].node.role, a->all[owner].label != NULL, e->node.role)) continue;
        if (n < cap) out[n] = e->node.id;
        n++;
    }
    return n;
}
static uint32_t kids_of(UiLinuxA11y *a, uint64_t id, uint64_t **out) {
    link_all(a);
    uint32_t at = id == WINDOW_ID ? NONE : place_of(a, id);
    *out = NULL;
    if (id != WINDOW_ID && at == NONE) return 0u;
    uint32_t from = at == NONE ? a->first : a->all[at].first, n = shown(a, from, at, NULL, 0u, 0u, 0u);
    if (n && (*out = malloc((size_t)n * sizeof **out))) (void)shown(a, from, at, *out, n, 0u, 0u);
    return *out ? n : 0u;
}
static uint64_t up_of(UiLinuxA11y *a, uint32_t at) {
    link_all(a);
    for (uint32_t u = a->all[at].up; u != NONE; u = a->all[u].up) if (!ui_ax_is_layout(&a->all[u].node)) return a->all[u].node.id;
    return WINDOW_ID;
}

typedef struct { double x, y, w, h; } Box;
static double sane(float v) { return isfinite(v) ? (double)v : 0.0; }
// In pixels, of the window's or of the screen's corner.
static Box box_of(UiLinuxA11y *a, uint32_t at, const UiLinuxA11yPlace *p, bool screen) {
    double s = p->scale > 0.0f ? (double)p->scale : 1.0;
    Box b = { 0.0, 0.0, (double)p->w * s, (double)p->h * s };
    if (at != NONE) {
        link_all(a);
        b.w = fmax(0.0, sane(a->all[at].node.w)) * s;
        b.h = fmax(0.0, sane(a->all[at].node.h)) * s;
        for (uint32_t u = at; u != NONE; u = a->all[u].up) { b.x += sane(a->all[u].node.x) * s; b.y += sane(a->all[u].node.y) * s; }
    }
    if (screen) { b.x += (double)p->x; b.y += (double)p->y; }
    return b;
}
static int32_t px(double v) { return v <= -1.0e9 ? -1000000000 : v >= 1.0e9 ? 1000000000 : (int32_t)lround(v); }

// ---- the news

static void ring(UiLinuxA11y *a) { uint8_t one = 1u; ssize_t n = write(a->bell[1], &one, 1u); (void)n; }
static void tell(UiLinuxA11y *a, NewsKind kind, uint64_t id, const char *detail, int32_t v, char *text) {
    // Nobody hears it, or nobody keeps up: what is asked for next is answered from the tree.
    if (!a->heard || a->news_len == NEWS_CAP) { drop_words(&text); return; }
    a->news[a->news_len++] = (News){ kind, id, detail, v, text };
}

static bool mixed(const Entry *e) { return e->value && strcmp(e->value, "mixed") == 0; }
static bool same(const char *a, const char *b) { return a == b || (a && b && strcmp(a, b) == 0); }

static bool take_order(UiLinuxA11y *a, const UiA11yNode *nodes, uint64_t count) {
    // Those that were there keep the places they hold among them, in the order now told; a new one
    // stands before the next old one of the update, else at the end.
    uint32_t n = 0u, olds = 0u;
    Entry *to = malloc((size_t)a->cap * sizeof *to);
    uint32_t *told = malloc((size_t)a->cap * sizeof *told);
    if (!to || !told) { free(to); free(told); return false; }
    for (uint64_t i = 0u; i < count; i++) {
        uint32_t at = nodes[i].id ? place_of(a, nodes[i].id) : NONE;
        if (at == NONE || a->all[at].seen != a->turn) continue;
        a->all[at].seen = a->turn + 1u;
        told[olds++] = at;
    }
    uint32_t t = 0u;
    for (uint32_t i = 0u; i < a->len; i++) {
        const Entry *e = &a->all[i];
        if (e->seen != a->turn + 1u) { to[n++] = *e; continue; }
        if (e->fresh) continue;
        while (t < olds) { const Entry *x = &a->all[told[t++]]; to[n++] = *x; if (!x->fresh) break; }
    }
    while (t < olds) to[n++] = a->all[told[t++]];
    memcpy(a->all, to, (size_t)n * sizeof *to);
    a->turn++;
    free(to);
    free(told);
    a->slotted = false;
    return true;
}

bool ui_linux_a11y_update(
    UiLinuxA11y *a,
    const UiA11yNode *nodes, uint64_t node_count,
    const uint64_t *removed, uint64_t removed_count,
    const uint8_t *text, uint64_t text_len,
    uint64_t focus_id, bool focus_changed
) {
    if (!a) { errno = ENOSYS; return false; }
    if ((node_count > 0 && !nodes) || (removed_count > 0 && !removed)) return false;
    pthread_mutex_lock(&a->mu);
    bool ok = true, moved = false;
    uint32_t gone = 0u;
    for (uint64_t i = 0u; i < removed_count; i++) {
        uint32_t at = removed[i] ? place_of(a, removed[i]) : NONE;
        if (at == NONE || a->all[at].node.role == UINT8_MAX) continue;
        drop_entry(&a->all[at]);
        a->all[at].node.role = UINT8_MAX;   // out below; until then its place still stands
        gone++;
        if (a->focus == removed[i]) a->focus = 0uLL;
    }
    if (gone) {
        uint32_t n = 0u;
        for (uint32_t i = 0u; i < a->len; i++) if (a->all[i].node.role != UINT8_MAX) a->all[n++] = a->all[i];
        a->len = n;
        a->slotted = false;
        moved = true;
    }
    a->turn++;
    uint32_t before = 0u;
    bool any = false, reordered = false;
    for (uint64_t i = 0u; i < node_count; i++) {
        const UiA11yNode *n = &nodes[i];
        if (n->id == 0uLL || n->id == WINDOW_ID || n->role == UINT8_MAX) continue;
        uint32_t at = place_of(a, n->id);
        bool fresh = at == NONE;
        if (fresh) {
            if (a->len == a->cap) {
                uint32_t cap = a->cap ? a->cap * 2u : 64u;
                Entry *grown = cap > (1u << 24) ? NULL : realloc(a->all, (size_t)cap * sizeof *grown);
                if (!grown) { ok = false; break; }
                a->all = grown;
                a->cap = cap;
                a->slotted = false;
            }
            at = a->len++;
            a->all[at] = (Entry){ .node = { .id = n->id }, .fresh = true };
            if (a->slotted) {
                uint32_t k = slot_of(n->id, a->slot_cap);
                while (a->slots[k]) k = (k + 1u) & (a->slot_cap - 1u);
                a->slots[k] = at + 1u;
            }
            moved = true;
        }
        Entry *e = &a->all[at];
        if (e->seen != a->turn) {
            if (!fresh) e->fresh = false;
            if (any && at < before) reordered = true;
            before = at;
            any = true;
        }
        e->seen = a->turn;
        if (e->node.parent != n->parent) moved = true;
        Entry was = *e;
        bool secret = n->role == UI_A11Y_ROLE_SECURE_FIELD || (n->flags & UI_A11Y_FLAG_SECURE) != 0u;
        e->node = *n;
        e->label = dup_words(text, text_len, n->label_at, n->label_len);
        e->value = secret ? NULL : dup_words(text, text_len, n->value_at, n->value_len);
        e->help = dup_words(text, text_len, n->help_at, n->help_len);
        e->tag = dup_words(text, text_len, n->tag_at, n->tag_len);
        if (!fresh && a->heard) {
            if (!same(was.label, e->label)) tell(a, NEWS_NAME, n->id, "accessible-name", 0, e->label ? strdup(e->label) : NULL);
            uint8_t diff = was.node.flags ^ n->flags;
            if (ui_ax_has_state(n->role) && ui_ax_state(&was.node, mixed(&was)) != ui_ax_state(n, mixed(e)))
                tell(a, NEWS_STATE, n->id, n->role == UI_A11Y_ROLE_TAB ? "selected" : "checked", ui_ax_state(n, mixed(e)) == 1, NULL);
            else if (diff & UI_A11Y_FLAG_SELECTED) tell(a, NEWS_STATE, n->id, "selected", (n->flags & UI_A11Y_FLAG_SELECTED) != 0u, NULL);
            if (diff & UI_A11Y_FLAG_EXPANDED) tell(a, NEWS_STATE, n->id, "expanded", (n->flags & UI_A11Y_FLAG_EXPANDED) != 0u, NULL);
            if (diff & UI_A11Y_FLAG_DISABLED) tell(a, NEWS_STATE, n->id, "sensitive", (n->flags & UI_A11Y_FLAG_DISABLED) == 0u, NULL);
        }
        if (!fresh) drop_entry(&was);
    }
    if (reordered && ok) { ok = take_order(a, nodes, node_count); moved = true; }
    if (moved) { a->linked = false; tell(a, NEWS_CHILDREN, WINDOW_ID, "add", 0, NULL); }
    if (focus_changed) {
        uint64_t next = focus_id && place_of(a, focus_id) != NONE ? focus_id : 0uLL;
        if (next != a->focus) {
            if (a->focus) tell(a, NEWS_STATE, a->focus, "focused", 0, NULL);
            a->focus = next;
            if (next) tell(a, NEWS_STATE, next, "focused", 1, NULL);
        }
    }
    bool news = a->news_len > 0u;
    pthread_mutex_unlock(&a->mu);
    if (news) ring(a);
    return ok;
}

bool ui_linux_a11y_announce(UiLinuxA11y *a, const uint8_t *text, uint64_t text_len, bool polite) {
    if (!a) { errno = ENOSYS; return false; }
    char *words = dup_words(text, text_len, 0u, text_len > 4096uLL ? 4096uLL : text_len);
    if (!words) return false;
    pthread_mutex_lock(&a->mu);
    bool heard = a->heard;
    tell(a, NEWS_SAY, WINDOW_ID, "", polite ? 1 : 2, words);
    pthread_mutex_unlock(&a->mu);
    if (heard) ring(a);
    return true;
}

void ui_linux_a11y_active(UiLinuxA11y *a, bool active) {
    if (!a) return;
    pthread_mutex_lock(&a->mu);
    bool news = a->active != active;
    a->active = active;
    if (news) tell(a, NEWS_WINDOW, WINDOW_ID, active ? "Activate" : "Deactivate", 0, NULL);
    pthread_mutex_unlock(&a->mu);
    if (news) ring(a);
}

// ---- answers

typedef DBusMessageIter It;
static void put(It *to, int type, const void *v) { (void)dbus_message_iter_append_basic(to, type, v); }
static void put_s(It *to, const char *s) { if (!s) s = ""; put(to, DBUS_TYPE_STRING, &s); }
static void put_i(It *to, int32_t v) { put(to, DBUS_TYPE_INT32, &v); }
static void put_u(It *to, uint32_t v) { put(to, DBUS_TYPE_UINT32, &v); }
static void put_b(It *to, bool v) { dbus_bool_t b = v; put(to, DBUS_TYPE_BOOLEAN, &b); }
static void put_d(It *to, double v) { put(to, DBUS_TYPE_DOUBLE, &v); }
static void put_ref(It *to, const char *name, const char *path) {
    It in;
    (void)dbus_message_iter_open_container(to, DBUS_TYPE_STRUCT, NULL, &in);
    put_s(&in, name);
    put(&in, DBUS_TYPE_OBJECT_PATH, &path);
    (void)dbus_message_iter_close_container(to, &in);
}
static void path_of(char out[96], uint64_t id) {
    if (id == WINDOW_ID) snprintf(out, 96u, NODE "window"); else snprintf(out, 96u, NODE "%llu", (unsigned long long)id);
}
static void put_node(UiLinuxA11y *a, It *to, uint64_t id) {
    char path[96];
    path_of(path, id);
    put_ref(to, id ? dbus_bus_get_unique_name(a->bus) : "", id ? path : NOBODY);
}
static void open_var(It *to, It *v, const char *sig) { (void)dbus_message_iter_open_container(to, DBUS_TYPE_VARIANT, sig, v); }
static void open_list(It *to, It *v, const char *sig) { (void)dbus_message_iter_open_container(to, DBUS_TYPE_ARRAY, sig, v); }
static void shut(It *to, It *v) { (void)dbus_message_iter_close_container(to, v); }
static void put_pair(It *to, const char *k, const char *v) {
    It p;
    (void)dbus_message_iter_open_container(to, DBUS_TYPE_DICT_ENTRY, NULL, &p);
    put_s(&p, k);
    put_s(&p, v);
    shut(to, &p);
}

// Which one a path names: the application (`app`), the window, or a node by its place.
typedef struct { bool app, there; uint64_t id; uint32_t at; } Who;
static Who who(UiLinuxA11y *a, const char *path) {
    Who w = { false, false, 0uLL, NONE };
    if (!path || strncmp(path, NODE, sizeof NODE - 1u) != 0) return w;
    path += sizeof NODE - 1u;
    if (strcmp(path, "root") == 0) { w.app = w.there = true; return w; }
    if (strcmp(path, "window") == 0) { w.there = true; w.id = WINDOW_ID; return w; }
    char *end = NULL;
    w.id = strtoull(path, &end, 10);
    if (!*path || *end || w.id == 0uLL || w.id == WINDOW_ID) return w;
    w.at = place_of(a, w.id);
    w.there = w.at != NONE;
    return w;
}
static const Entry *entry(UiLinuxA11y *a, Who w) { return w.at == NONE ? NULL : &a->all[w.at]; }
static bool can_press(const Entry *e) { return e && ui_ax_can_press(e->node.role); }
static uint32_t acts_of(const Entry *e, uint32_t out[4]) {
    uint32_t n = 0u;
    if (!e || (e->node.flags & UI_A11Y_FLAG_DISABLED)) return 0u;
    if (can_press(e)) out[n++] = UI_A11Y_ACT_PRESS;
    if (e->node.actions & UI_A11Y_CAN_SHOW_MENU) out[n++] = UI_A11Y_ACT_SHOW_MENU;
    if (e->node.actions & UI_A11Y_CAN_INCREMENT) out[n++] = UI_A11Y_ACT_INCREMENT;
    if (e->node.actions & UI_A11Y_CAN_DECREMENT) out[n++] = UI_A11Y_ACT_DECREMENT;
    return n;
}
static const char *act_name(uint32_t act) {
    return act == UI_A11Y_ACT_PRESS ? "click" : act == UI_A11Y_ACT_SHOW_MENU ? "menu" : act == UI_A11Y_ACT_INCREMENT ? "increment" : "decrement";
}
static bool is_field(const Entry *e) { return e && (e->node.role == UI_A11Y_ROLE_TEXT_FIELD || e->node.role == UI_A11Y_ROLE_SECURE_FIELD); }
static bool has_iface(const Entry *e, Who w, const char *i) {
    uint32_t some[4];
    if (strcmp(i, I_ACC) == 0) return true;
    if (w.app) return strcmp(i, I_APP) == 0;
    if (strcmp(i, I_CMP) == 0) return true;
    if (strcmp(i, I_ACT) == 0) return acts_of(e, some) > 0u;
    if (strcmp(i, I_TXT) == 0) return is_field(e);
    return strcmp(i, I_VAL) == 0 && e && ui_ax_has_range(&e->node);
}
static const char *name_of(UiLinuxA11y *a, Who w) { const Entry *e = entry(a, w); return e ? (e->label ? e->label : "") : a->title; }
// What is said besides the name: the help, and the value of what shows none of its own.
static const char *more_of(const Entry *e) {
    if (!e) return "";
    if (e->help) return e->help;
    return e->value && !is_field(e) && !ui_ax_has_state(e->node.role) && !same(e->label, e->value) ? e->value : "";
}

static uint64_t states_of(UiLinuxA11y *a, Who w) {
#define BIT(n) (1uLL << (n))
    uint64_t s = BIT(ST_ENABLED) | BIT(ST_SENSITIVE) | BIT(ST_SHOWING) | BIT(ST_VISIBLE);
    const Entry *e = entry(a, w);
    if (!e) return w.id == WINDOW_ID && a->active ? s | BIT(ST_ACTIVE) : s;
    uint8_t f = e->node.flags, r = e->node.role;
    if (f & UI_A11Y_FLAG_DISABLED) s &= ~(BIT(ST_ENABLED) | BIT(ST_SENSITIVE));
    if (can_press(e) || is_field(e) || r == UI_A11Y_ROLE_SLIDER) s |= BIT(ST_FOCUSABLE);
    if (w.id == a->focus) s |= BIT(ST_FOCUSED) | BIT(ST_FOCUSABLE);
    if (ui_ax_has_state(r)) {
        int on = ui_ax_state(&e->node, mixed(e));
        if (r != UI_A11Y_ROLE_TAB) s |= BIT(ST_CHECKABLE);
        if (on == 1) s |= r == UI_A11Y_ROLE_TAB ? BIT(ST_SELECTED) : BIT(ST_CHECKED);
        if (on == 2) s |= BIT(ST_INDETERMINATE);
    }
    if (f & (UI_A11Y_FLAG_SELECTABLE | UI_A11Y_FLAG_SELECTED)) s |= BIT(ST_SELECTABLE);
    if (f & UI_A11Y_FLAG_SELECTED) s |= BIT(ST_SELECTED);
    if (r == UI_A11Y_ROLE_POP_UP_BUTTON) s |= BIT(ST_HAS_POPUP) | BIT(ST_EXPANDABLE) | ((f & UI_A11Y_FLAG_EXPANDED) ? 0uLL : BIT(ST_COLLAPSED));
    if (f & UI_A11Y_FLAG_EXPANDED) s |= BIT(ST_EXPANDABLE) | BIT(ST_EXPANDED);
    if (is_field(e)) s |= (f & UI_A11Y_FLAG_READ_ONLY) ? BIT(ST_READ_ONLY) : BIT(ST_EDITABLE);
    if (r == UI_A11Y_ROLE_DIALOG) s |= BIT(ST_MODAL);
    return s;
#undef BIT
}

// Characters, as AT-SPI counts them.
static int32_t chars(const char *s) { int32_t n = 0; for (; s && *s; s++) if (((uint8_t)*s & 0xC0u) != 0x80u) n++; return n; }
static const char *skip(const char *s, int32_t n) {
    while (*s && n > 0) { s++; while (((uint8_t)*s & 0xC0u) == 0x80u) s++; n--; }
    return s;
}
static void put_part(It *to, const char *s, int32_t from, int32_t end) {
    int32_t all = chars(s);
    if (end < 0 || end > all) end = all;
    if (from < 0) from = 0;
    if (from > end) from = end;
    const char *b = skip(s, from), *e = skip(b, end - from);
    char *part = malloc((size_t)(e - b) + 1u);
    if (part) { memcpy(part, b, (size_t)(e - b)); part[e - b] = '\0'; }
    put_s(to, part);
    drop_words(&part);
}

static const char *const PROPS_ACC[] = { "Name", "Description", "Parent", "ChildCount", "Locale", "AccessibleId", "HelpText", NULL };
static const char *const PROPS_APP[] = { "ToolkitName", "Version", "AtspiVersion", "Id", NULL };
static const char *const PROPS_ACT[] = { "NActions", NULL };
static const char *const PROPS_TXT[] = { "CharacterCount", "CaretOffset", NULL };
static const char *const PROPS_VAL[] = { "CurrentValue", "MinimumValue", "MaximumValue", "MinimumIncrement", "Text", NULL };
static const char *const PROPS_CMP[] = { NULL };
static const char *const *props_of(const char *i) {
    return strcmp(i, I_ACC) == 0 ? PROPS_ACC : strcmp(i, I_APP) == 0 ? PROPS_APP : strcmp(i, I_ACT) == 0 ? PROPS_ACT : strcmp(i, I_TXT) == 0 ? PROPS_TXT
        : strcmp(i, I_VAL) == 0 ? PROPS_VAL : PROPS_CMP;
}

static uint32_t count_kids(UiLinuxA11y *a, Who w) {
    if (w.app) return 1u;
    uint64_t *k;
    uint32_t n = kids_of(a, w.id, &k);
    free(k);
    return n;
}

static bool put_prop(UiLinuxA11y *a, Who w, const char *p, It *to) {
    const Entry *e = entry(a, w);
    It v;
    const char *s = NULL;
    int32_t n = -1;
    if (strcmp(p, "Name") == 0) s = name_of(a, w);
    else if (strcmp(p, "Description") == 0) s = more_of(e);
    else if (strcmp(p, "HelpText") == 0) s = e && e->help ? e->help : "";
    else if (strcmp(p, "AccessibleId") == 0) s = e && e->tag ? e->tag : "";
    else if (strcmp(p, "Locale") == 0) s = "";
    else if (strcmp(p, "ToolkitName") == 0) s = "blood-ui";
    else if (strcmp(p, "Version") == 0) s = "1";
    else if (strcmp(p, "AtspiVersion") == 0) s = "2.1";
    else if (strcmp(p, "Text") == 0) s = e && e->value ? e->value : "";
    else if (strcmp(p, "ChildCount") == 0) n = (int32_t)count_kids(a, w);
    else if (strcmp(p, "Id") == 0) n = 0;
    else if (strcmp(p, "NActions") == 0) { uint32_t some[4]; n = (int32_t)acts_of(e, some); }
    else if (strcmp(p, "CharacterCount") == 0 || strcmp(p, "CaretOffset") == 0) n = chars(e ? e->value : NULL);
    else if (strcmp(p, "Parent") == 0) {
        open_var(to, &v, "(so)");
        if (w.app) put_ref(&v, a->desk_name, a->desk_path[0] ? a->desk_path : NOBODY);
        else if (w.id == WINDOW_ID) put_ref(&v, dbus_bus_get_unique_name(a->bus), ROOT);
        else put_node(a, &v, up_of(a, w.at));
        shut(to, &v);
        return true;
    } else if (e) {
        double d = strcmp(p, "CurrentValue") == 0 ? sane(e->node.range_now) : strcmp(p, "MinimumValue") == 0 ? sane(e->node.range_min)
            : strcmp(p, "MaximumValue") == 0 ? sane(e->node.range_max) : strcmp(p, "MinimumIncrement") == 0 ? 0.0 : -HUGE_VAL;
        if (d == -HUGE_VAL) return false;
        open_var(to, &v, "d"); put_d(&v, d); shut(to, &v);
        return true;
    } else return false;
    open_var(to, &v, s ? "s" : "i");
    if (s) put_s(&v, s); else put_i(&v, n);
    shut(to, &v);
    return true;
}

// The place in front at a point of the window, in its pixels.
static uint64_t hit(UiLinuxA11y *a, uint64_t in, double x, double y, const UiLinuxA11yPlace *p, uint32_t deep) {
    uint64_t *k, found = 0uLL;
    uint32_t n = kids_of(a, in, &k);
    for (uint32_t i = n; i-- > 0u && !found && deep < DEEP;) {
        found = hit(a, k[i], x, y, p, deep + 1u);
        Box b = box_of(a, place_of(a, k[i]), p, false);
        if (!found && x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h) found = k[i];
    }
    free(k);
    return found;
}

// Fills the reply; false: no such method for this one. `ask` is an action to be asked of the app
// once the tree is let go.
static bool answer(UiLinuxA11y *a, DBusMessage *m, Who w, const char *i, const char *f, It *to, const UiLinuxA11yPlace *p, uint32_t *ask) {
    const Entry *e = entry(a, w);
    It in, l;
    int32_t n[3] = { 0, 0, 0 };
    uint32_t u = 0u, got = 0u;
    if (dbus_message_iter_init(m, &in)) do {
        int t = dbus_message_iter_get_arg_type(&in);
        if (t == DBUS_TYPE_INT32 && got < 3u) dbus_message_iter_get_basic(&in, &n[got++]);
        else if (t == DBUS_TYPE_UINT32) dbus_message_iter_get_basic(&in, &u);
    } while (dbus_message_iter_next(&in));
#define IS(x) (strcmp(f, x) == 0)
    if (strcmp(i, I_ACC) == 0) {
        if (IS("GetChildren") || IS("GetChildAtIndex")) {
            uint64_t only = WINDOW_ID, *k = NULL;
            uint32_t c = w.app ? 1u : kids_of(a, w.id, &k);
            const uint64_t *ids = w.app ? &only : k;
            if (IS("GetChildAtIndex")) put_node(a, to, n[0] >= 0 && (uint32_t)n[0] < c ? ids[n[0]] : 0uLL);
            else { open_list(to, &l, "(so)"); for (uint32_t x = 0u; x < c; x++) put_node(a, &l, ids[x]); shut(to, &l); }
            free(k);
        } else if (IS("GetIndexInParent")) {
            int32_t at = w.app || w.id == WINDOW_ID ? 0 : -1;
            if (at < 0) {
                uint64_t *k;
                uint32_t c = kids_of(a, up_of(a, w.at), &k);
                for (uint32_t x = 0u; x < c; x++) if (k[x] == w.id) at = (int32_t)x;
                free(k);
            }
            put_i(to, at);
        } else if (IS("GetRelationSet")) { open_list(to, &l, "(ua(so))"); shut(to, &l); }
        else if (IS("GetRole")) put_u(to, w.app ? 75u : e ? role_of(e->node.role).n : 23u);
        else if (IS("GetRoleName") || IS("GetLocalizedRoleName")) put_s(to, w.app ? "application" : e ? role_of(e->node.role).name : "frame");
        else if (IS("GetState")) {
            uint64_t s = states_of(a, w);
            open_list(to, &l, "u"); put_u(&l, (uint32_t)s); put_u(&l, (uint32_t)(s >> 32)); shut(to, &l);
        } else if (IS("GetAttributes")) {
            char num[16];
            open_list(to, &l, "{ss}");
            put_pair(&l, "toolkit", "blood-ui");
            if (e) {
                if (e->tag) put_pair(&l, "id", e->tag);
                if (e->node.level) { snprintf(num, sizeof num, "%u", e->node.level); put_pair(&l, "level", num); }
                if (e->node.pos_in_set) {
                    snprintf(num, sizeof num, "%u", e->node.pos_in_set); put_pair(&l, "posinset", num);
                    snprintf(num, sizeof num, "%u", e->node.set_size); put_pair(&l, "setsize", num);
                }
            }
            shut(to, &l);
        } else if (IS("GetApplication")) put_ref(to, dbus_bus_get_unique_name(a->bus), ROOT);
        else if (IS("GetInterfaces")) {
            static const char *const all[] = { I_ACC, I_APP, I_CMP, I_ACT, I_TXT, I_VAL };
            open_list(to, &l, "s");
            for (uint32_t x = 0u; x < sizeof all / sizeof *all; x++) if (has_iface(e, w, all[x])) put_s(&l, all[x]);
            shut(to, &l);
        } else return false;
        return true;
    }
    if (strcmp(i, I_APP) == 0) { if (!IS("GetLocale") && !IS("GetApplicationBusAddress")) return false; put_s(to, ""); return true; }
    if (strcmp(i, I_CMP) == 0) {
        // 0: of the screen; 1: of the window; 2: of the parent.
        bool point = IS("Contains") || IS("GetAccessibleAtPoint");
        bool screen = u == 0u;
        // Points and extents use the same visible parent, skipping layout
        // nodes. hit() always works in window pixels.
        Box parent = {0};
        if (u == 2u && e) {
            uint64_t up = up_of(a, w.at);
            parent = box_of(a, up == WINDOW_ID ? NONE : place_of(a, up), p, false);
        }
        Box b = box_of(a, w.at, p, screen && !point);
        if (point) {
            double x = (double)n[0] + (screen ? -(double)p->x : parent.x);
            double y = (double)n[1] + (screen ? -(double)p->y : parent.y);
            bool inside = x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h;
            if (IS("Contains")) put_b(to, inside);
            else { uint64_t h = inside ? hit(a, w.id, x, y, p, 0u) : 0uLL; put_node(a, to, h ? h : inside ? w.id : 0uLL); }
            return true;
        }
        b.x -= parent.x; b.y -= parent.y;
        if (IS("GetExtents")) {
            (void)dbus_message_iter_open_container(to, DBUS_TYPE_STRUCT, NULL, &l);
            put_i(&l, px(b.x)); put_i(&l, px(b.y)); put_i(&l, px(b.w)); put_i(&l, px(b.h));
            shut(to, &l);
        } else if (IS("GetPosition")) { put_i(to, px(b.x)); put_i(to, px(b.y)); }
        else if (IS("GetSize")) { put_i(to, px(b.w)); put_i(to, px(b.h)); }
        else if (IS("GetLayer")) put_u(to, w.id == WINDOW_ID ? 7u : 3u);
        else if (IS("GetMDIZOrder")) { int16_t z = 0; put(to, DBUS_TYPE_INT16, &z); }
        else if (IS("GetAlpha")) put_d(to, 1.0);
        else if (IS("GrabFocus") || IS("ScrollTo")) {
            bool can = e && !(e->node.flags & UI_A11Y_FLAG_DISABLED);
            if (can) *ask = IS("GrabFocus") ? UI_A11Y_ACT_FOCUS : UI_A11Y_ACT_REVEAL;
            put_b(to, can);
        } else return false;
        return true;
    }
    if (strcmp(i, I_ACT) == 0) {
        uint32_t acts[4], c = acts_of(e, acts);
        bool in_range = n[0] >= 0 && (uint32_t)n[0] < c;
        if (IS("GetName")) put_s(to, in_range ? act_name(acts[n[0]]) : "");
        else if (IS("GetLocalizedName") || IS("GetDescription") || IS("GetKeyBinding")) put_s(to, "");
        else if (IS("GetActions")) {
            open_list(to, &l, "(sss)");
            for (uint32_t x = 0u; x < c; x++) {
                It t;
                (void)dbus_message_iter_open_container(&l, DBUS_TYPE_STRUCT, NULL, &t);
                put_s(&t, act_name(acts[x])); put_s(&t, ""); put_s(&t, "");
                shut(&l, &t);
            }
            shut(to, &l);
        } else if (IS("DoAction")) { if (in_range) *ask = acts[n[0]]; put_b(to, in_range); }
        else return false;
        return true;
    }
    if (strcmp(i, I_TXT) == 0) {
        const char *s = e && e->value ? e->value : "";
        int32_t all = chars(s);
        if (IS("GetText")) put_part(to, s, n[0], n[1]);
        else if (IS("GetStringAtOffset")) {
            int32_t from = 0, end = all;
            if (u == 0u) {
                from = n[0] < 0 ? 0 : n[0] > all ? all : n[0];
                end = from < all ? from + 1 : all;
            } else if (u == 3u || u == 4u) {
                // AT-SPI line and paragraph granularity. Without layout
                // information use explicit breaks. The terminator belongs
                // to the previous line, including both scalars of CRLF.
                const char *at = s;
                int32_t next = 0;
                while (*at) {
                    bool stop = *at == '\n' || *at == '\r' || !strncmp(at, "\xE2\x80\xA9", 3u)
                        || (u == 3u && !strncmp(at, "\xE2\x80\xA8", 3u));
                    int32_t step = *at == '\r' && at[1] == '\n' ? 2 : 1;
                    at = skip(at, step);
                    next += step;
                    if (!stop) continue;
                    if (n[0] < next) { end = next; break; }
                    from = next;
                }
            }
            put_part(to, s, from, end); put_i(to, from); put_i(to, end);
        } else if (IS("GetCharacterAtOffset")) {
            const uint8_t *c = (const uint8_t *)skip(s, n[0]);
            uint32_t v = n[0] < 0 || !*c ? 0u : *c < 0x80u ? *c : *c < 0xE0u ? *c & 0x1Fu : *c < 0xF0u ? *c & 0x0Fu : *c & 0x07u;
            if (n[0] >= 0 && *c) for (c++; (*c & 0xC0u) == 0x80u; c++) v = (v << 6) | (*c & 0x3Fu);
            put_i(to, (int32_t)v);
        } else if (IS("GetNSelections")) put_i(to, 0);
        else if (IS("GetSelection")) { put_i(to, 0); put_i(to, 0); }
        else if (IS("SetCaretOffset") || IS("AddSelection") || IS("RemoveSelection") || IS("SetSelection")) put_b(to, false);
        else if (IS("GetAttributes") || IS("GetAttributeRun") || IS("GetDefaultAttributes") || IS("GetDefaultAttributeSet")) {
            open_list(to, &l, "{ss}"); shut(to, &l);
            if (!IS("GetDefaultAttributes") && !IS("GetDefaultAttributeSet")) { put_i(to, 0); put_i(to, all); }
        } else return false;
        return true;
    }
#undef IS
    return false;
}

static DBusHandlerResult on_message(DBusConnection *c, DBusMessage *m, void *ctx) {
    UiLinuxA11y *a = ctx;
    if (dbus_message_is_signal(m, DBUS_INTERFACE_LOCAL, "Disconnected")) { a->bus = NULL; return DBUS_HANDLER_RESULT_HANDLED; }
    if (dbus_message_get_type(m) != DBUS_MESSAGE_TYPE_METHOD_CALL) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    const char *path = dbus_message_get_path(m), *i = dbus_message_get_interface(m), *f = dbus_message_get_member(m);
    if (!path || !f || strncmp(path, "/org/a11y/atspi/", 16u) != 0) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    if (!i) i = "";
    DBusMessage *r = dbus_message_new_method_return(m);
    if (!r) return DBUS_HANDLER_RESULT_NEED_MEMORY;
    It to;
    dbus_message_iter_init_append(r, &to);
    const char *wrong = NULL;
    uint32_t ask = 0u;
    uint64_t of = 0uLL;
    if (strcmp(path, "/org/a11y/atspi/cache") == 0) {
        // Nothing is promised to be kept there: readers ask for each.
        It l;
        if (strcmp(f, "GetItems") == 0) { open_list(&to, &l, "((so)(so)(so)iiassusau)"); shut(&to, &l); } else wrong = DBUS_ERROR_UNKNOWN_METHOD;
    } else {
        UiLinuxA11yPlace p = { .scale = 1.0f };
        if (a->host.place) a->host.place(a->host.ctx, &p);
        pthread_mutex_lock(&a->mu);
        Who w = who(a, path);
        of = w.id;
        if (!w.there) wrong = DBUS_ERROR_UNKNOWN_OBJECT;
        else if (strcmp(i, I_PROPS) == 0) {
            const char *on = "", *p1 = "";
            It in, l, pair;
            if (dbus_message_iter_init(m, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_STRING) {
                dbus_message_iter_get_basic(&in, &on);
                if (dbus_message_iter_next(&in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_STRING) dbus_message_iter_get_basic(&in, &p1);
            }
            const char *const *all = props_of(on);
            if (!has_iface(entry(a, w), w, on)) wrong = DBUS_ERROR_UNKNOWN_INTERFACE;
            else if (strcmp(f, "GetAll") == 0) {
                open_list(&to, &l, "{sv}");
                for (; *all; all++) {
                    (void)dbus_message_iter_open_container(&l, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
                    put_s(&pair, *all);
                    (void)put_prop(a, w, *all, &pair);
                    shut(&l, &pair);
                }
                shut(&to, &l);
            } else if (strcmp(f, "Get") == 0) {
                while (*all && strcmp(*all, p1) != 0) all++;
                if (!*all || !put_prop(a, w, p1, &to)) wrong = DBUS_ERROR_UNKNOWN_PROPERTY;
            } else if (strcmp(f, "Set") == 0) { if (strcmp(p1, "Id") != 0) wrong = DBUS_ERROR_PROPERTY_READ_ONLY; }
            else wrong = DBUS_ERROR_UNKNOWN_METHOD;
        } else if (!has_iface(entry(a, w), w, i) || !answer(a, m, w, i, f, &to, &p, &ask)) wrong = DBUS_ERROR_UNKNOWN_METHOD;
        pthread_mutex_unlock(&a->mu);
    }
    if (wrong) { dbus_message_unref(r); r = dbus_message_new_error(m, wrong, "not here"); }
    if (r && !dbus_message_get_no_reply(m)) (void)dbus_connection_send(c, r, NULL);
    if (r) dbus_message_unref(r);
    if (ask && a->host.act) a->host.act(a->host.ctx, ask, of);
    return DBUS_HANDLER_RESULT_HANDLED;
}

// ---- the thread

static void say(UiLinuxA11y *a, const News *n) {
    char path[96];
    path_of(path, n->id);
    bool win = n->kind == NEWS_WINDOW;
    const char *member = win ? n->detail : n->kind == NEWS_STATE ? "StateChanged" : n->kind == NEWS_NAME ? "PropertyChange" : n->kind == NEWS_SAY ? "Announcement" : "ChildrenChanged";
    DBusMessage *m = dbus_message_new_signal(path, win ? "org.a11y.atspi.Event.Window" : "org.a11y.atspi.Event.Object", member);
    if (!m) return;
    It to, v, l;
    dbus_message_iter_init_append(m, &to);
    put_s(&to, win ? "" : n->detail);
    put_i(&to, n->a);
    put_i(&to, 0);
    if (n->kind == NEWS_CHILDREN) { open_var(&to, &v, "(so)"); put_node(a, &v, WINDOW_ID); }
    else if (n->kind == NEWS_STATE) { open_var(&to, &v, "i"); put_i(&v, 0); }
    else { open_var(&to, &v, "s"); put_s(&v, win ? a->title : n->text); }
    shut(&to, &v);
    open_list(&to, &l, "{sv}");
    shut(&to, &l);
    (void)dbus_connection_send(a->bus, m, NULL);
    dbus_message_unref(m);
}

static void leave_bus(UiLinuxA11y *a, DBusConnection *c) {
    pthread_mutex_lock(&a->mu);
    a->heard = false;
    pthread_mutex_unlock(&a->mu);
    if (c) { dbus_connection_close(c); dbus_connection_unref(c); }
}

static void on_embedded(DBusPendingCall *call, void *ctx) {
    UiLinuxA11y *a = ctx;
    DBusMessage *r = dbus_pending_call_steal_reply(call);
    It in, s;
    const char *name = "", *path = "";
    if (r && dbus_message_iter_init(r, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_STRUCT) {
        dbus_message_iter_recurse(&in, &s);
        if (dbus_message_iter_get_arg_type(&s) == DBUS_TYPE_STRING) dbus_message_iter_get_basic(&s, &name);
        if (dbus_message_iter_next(&s) && dbus_message_iter_get_arg_type(&s) == DBUS_TYPE_OBJECT_PATH) dbus_message_iter_get_basic(&s, &path);
        snprintf(a->desk_name, sizeof a->desk_name, "%s", name);
        snprintf(a->desk_path, sizeof a->desk_path, "%s", path);
    }
    if (r) dbus_message_unref(r);
}

// A question to the session's bus that starts nothing and waits a second at most; NULL.
static DBusMessage *asked(DBusConnection *c, DBusMessage *m) {
    if (!m) return NULL;
    dbus_message_set_auto_start(m, FALSE);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(c, m, 1000, NULL);
    dbus_message_unref(m);
    return r;
}
static bool reads(DBusConnection *c) {
    static const char *const each[] = { "IsEnabled", "ScreenReaderEnabled" };
    dbus_bool_t on = FALSE;
    for (uint32_t i = 0u; i < 2u && !on; i++) {
        const char *of = "org.a11y.Status";
        DBusMessage *m = dbus_message_new_method_call("org.a11y.Bus", "/org/a11y/bus", I_PROPS, "Get");
        if (m) (void)dbus_message_append_args(m, DBUS_TYPE_STRING, &of, DBUS_TYPE_STRING, &each[i], DBUS_TYPE_INVALID);
        DBusMessage *r = asked(c, m);
        It in, v;
        if (r && dbus_message_iter_init(r, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_VARIANT) {
            dbus_message_iter_recurse(&in, &v);
            if (dbus_message_iter_get_arg_type(&v) == DBUS_TYPE_BOOLEAN) dbus_message_iter_get_basic(&v, &on);
        }
        if (r) dbus_message_unref(r);
    }
    return on;
}

static DBusConnection *join_bus(UiLinuxA11y *a) {
    DBusMessage *r = asked(a->session, dbus_message_new_method_call("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress"));
    const char *at = NULL;
    DBusConnection *c = NULL;
    if (r && dbus_message_get_args(r, NULL, DBUS_TYPE_STRING, &at, DBUS_TYPE_INVALID) && at && at[0]) c = dbus_connection_open_private(at, NULL);
    if (r) dbus_message_unref(r);
    if (!c) return NULL;
    dbus_connection_set_exit_on_disconnect(c, FALSE);
    if (!dbus_bus_register(c, NULL) || !dbus_connection_add_filter(c, on_message, a, NULL)) { dbus_connection_close(c); dbus_connection_unref(c); return NULL; }
    a->bus = c;
    pthread_mutex_lock(&a->mu);
    a->heard = true;
    pthread_mutex_unlock(&a->mu);
    DBusMessage *m = dbus_message_new_method_call("org.a11y.atspi.Registry", ROOT, "org.a11y.atspi.Socket", "Embed");
    if (m) {
        It to;
        DBusPendingCall *call = NULL;
        dbus_message_iter_init_append(m, &to);
        put_ref(&to, dbus_bus_get_unique_name(c), ROOT);
        if (dbus_connection_send_with_reply(c, m, &call, 5000) && call) { (void)dbus_pending_call_set_notify(call, on_embedded, a, NULL); dbus_pending_call_unref(call); }
        dbus_message_unref(m);
    }
    return c;
}

static DBusHandlerResult on_session(DBusConnection *c, DBusMessage *m, void *ctx) {
    (void)c;
    bool *look = ctx;
    if (dbus_message_is_signal(m, I_PROPS, "PropertiesChanged") || dbus_message_is_signal(m, DBUS_INTERFACE_DBUS, "NameOwnerChanged")) *look = true;
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static void *run(void *ctx) {
    UiLinuxA11y *a = ctx;
    bool look = true;
    DBusConnection *bus = NULL;
    News *now = malloc(sizeof a->news);
    a->session = now ? dbus_bus_get_private(DBUS_BUS_SESSION, NULL) : NULL;
    if (a->session) {
        dbus_connection_set_exit_on_disconnect(a->session, FALSE);
        dbus_bus_add_match(a->session, "type='signal',path='/org/a11y/bus',interface='" I_PROPS "',member='PropertiesChanged'", NULL);
        dbus_bus_add_match(a->session, "type='signal',sender='" DBUS_SERVICE_DBUS "',member='NameOwnerChanged',arg0='org.a11y.Bus'", NULL);
        if (!dbus_connection_add_filter(a->session, on_session, &look, NULL)) look = false;
    }
    for (bool stop = false; !stop && a->session;) {
        if (look) { look = false; if (!bus && reads(a->session)) bus = join_bus(a); }
        struct pollfd fds[3] = { { .fd = a->bell[0], .events = POLLIN }, { .fd = -1 }, { .fd = -1 } };
        DBusConnection *each[2] = { a->session, bus };
        bool more = false;
        for (uint32_t i = 0u; i < 2u; i++) {
            if (!each[i] || !dbus_connection_get_unix_fd(each[i], &fds[i + 1u].fd)) continue;
            fds[i + 1u].events = (short)(POLLIN | (dbus_connection_has_messages_to_send(each[i]) ? POLLOUT : 0));
            more = more || dbus_connection_get_dispatch_status(each[i]) == DBUS_DISPATCH_DATA_REMAINS;
        }
        (void)poll(fds, 3u, more ? 0 : -1);
        uint8_t bell[64];
        while (read(a->bell[0], bell, sizeof bell) > 0) {}
        pthread_mutex_lock(&a->mu);
        stop = a->stop;
        uint32_t n = a->news_len;
        memcpy(now, a->news, (size_t)n * sizeof *now);
        a->news_len = 0u;
        pthread_mutex_unlock(&a->mu);
        for (uint32_t i = 0u; i < n; i++) { if (a->bus) say(a, &now[i]); drop_words(&now[i].text); }
        for (uint32_t i = 0u; i < 2u && !stop; i++) {
            if (!each[i]) continue;
            bool open = dbus_connection_read_write(each[i], 0) != FALSE;
            for (uint32_t k = 0u; k < 256u && dbus_connection_dispatch(each[i]) == DBUS_DISPATCH_DATA_REMAINS; k++) {}
            if (!open && i == 0u) stop = true;
            if (!open && i == 1u) { a->bus = NULL; leave_bus(a, bus); bus = NULL; }
        }
    }
    a->bus = NULL;
    leave_bus(a, bus);
    if (a->session) { dbus_connection_close(a->session); dbus_connection_unref(a->session); a->session = NULL; }
    free(now);
    return NULL;
}

UiLinuxA11y *ui_linux_a11y_create(const char *title, UiLinuxA11yHost host) {
    if (!dbus_threads_init_default()) { errno = ENOMEM; return NULL; }
    UiLinuxA11y *a = calloc(1u, sizeof *a);
    if (!a) return NULL;
    size_t n = title ? strnlen(title, sizeof a->title - 1u) : 0u;
    n = n ? ui_utf8_clamp((const uint8_t *)title, n, n) : 0u;
    if (n) memcpy(a->title, title, n); else snprintf(a->title, sizeof a->title, "blood-ui");
    a->host = host;
    a->first = NONE;
    if (pipe(a->bell) != 0) { free(a); return NULL; }
    for (uint32_t i = 0u; i < 2u; i++) { (void)fcntl(a->bell[i], F_SETFL, O_NONBLOCK); (void)fcntl(a->bell[i], F_SETFD, FD_CLOEXEC); }
    (void)pthread_mutex_init(&a->mu, NULL);
    if (pthread_create(&a->thread, NULL, run, a) != 0) {
        close(a->bell[0]); close(a->bell[1]); pthread_mutex_destroy(&a->mu); free(a);
        return NULL;
    }
    return a;
}

// The thread is gone when this returns, and with it every use of the host.
void ui_linux_a11y_destroy(UiLinuxA11y *a) {
    if (!a) return;
    pthread_mutex_lock(&a->mu);
    a->stop = true;
    pthread_mutex_unlock(&a->mu);
    ring(a);
    (void)pthread_join(a->thread, NULL);
    for (uint32_t i = 0u; i < a->len; i++) drop_entry(&a->all[i]);
    for (uint32_t i = 0u; i < a->news_len; i++) drop_words(&a->news[i].text);
    close(a->bell[0]);
    close(a->bell[1]);
    pthread_mutex_destroy(&a->mu);
    free(a->all);
    free(a->slots);
    free(a);
}

#else
UiLinuxA11y *ui_linux_a11y_create(const char *title, UiLinuxA11yHost host) {
    (void)title; (void)host;
    errno = ENOSYS;
    return NULL;
}

bool ui_linux_a11y_update(
    UiLinuxA11y *a,
    const UiA11yNode *nodes, uint64_t node_count,
    const uint64_t *removed, uint64_t removed_count,
    const uint8_t *text_bytes, uint64_t text_len,
    uint64_t focus_id, bool focus_changed
) {
    (void)a; (void)nodes; (void)node_count; (void)removed; (void)removed_count;
    (void)text_bytes; (void)text_len; (void)focus_id; (void)focus_changed;
    errno = ENOSYS;
    return false;
}

bool ui_linux_a11y_announce(UiLinuxA11y *a, const uint8_t *text, uint64_t text_len, bool polite) {
    (void)a; (void)text; (void)text_len; (void)polite;
    errno = ENOSYS;
    return false;
}

void ui_linux_a11y_active(UiLinuxA11y *a, bool active) {
    (void)a; (void)active;
}

void ui_linux_a11y_destroy(UiLinuxA11y *a) {
    (void)a;
}
#endif
