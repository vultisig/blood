// Standalone Wayland text-input-v3 smoke check. No compositor, keyboard or live field.
// clang -std=c23 -ffunction-sections -fdata-sections smoke_ime.c -Wl,--gc-sections -lwayland-client -lm -lpthread -o smoke_ime
// Include the shell once and intercept the generated protocol's wire calls.
#define wl_proxy_marshal_flags test_ime_marshal
#define wl_proxy_get_version test_ime_version
#include "shell_linux.c"
#include <assert.h>
#include <stdarg.h>
#if UI_LINUX_HAS_SHELL && UI_LINUX_HAS_TEXT_INPUT
static LinuxShell window;
static uint32_t enabled, disabled, rectangles, commits;
static bool mode_pending;
static int32_t left;

uint32_t test_ime_version(struct wl_proxy *p) {
    assert(p == (struct wl_proxy *)window.ti);
    return 1u;
}
struct wl_proxy *test_ime_marshal(struct wl_proxy *p, uint32_t op, const struct wl_interface *iface,
                                  uint32_t version, uint32_t flags, ...) {
    assert(p == (struct wl_proxy *)window.ti && !iface && version == 1 && !flags);
    switch (op) {
        // Sway retains the committed enable across surface changes. A
        // reset and its replacement must be two separate transactions.
        case ZWP_TEXT_INPUT_V3_ENABLE:
            assert(!mode_pending && enabled == disabled);
            mode_pending = true; enabled++; break;
        case ZWP_TEXT_INPUT_V3_DISABLE:
            assert(!mode_pending && enabled == disabled + 1);
            mode_pending = true; disabled++; break;
        case ZWP_TEXT_INPUT_V3_COMMIT: mode_pending = false; commits++; break;
        case ZWP_TEXT_INPUT_V3_SET_CURSOR_RECTANGLE: {
            va_list args;
            va_start(args, flags);
            left = va_arg(args, int32_t);
            va_end(args);
            rectangles++;
            break;
        }
        default: assert(false);
    }
    return NULL;
}
int main(void) {
    LinuxShell *s = &window;
    int ti_token = 0, surface_token = 0, other = 0;
    s->ti = (void *)&ti_token;
    s->wl_surf = (void *)&surface_token;
    s->ui_scale = 2.0f;
    pthread_mutex_init(&s->mu, NULL);
    UiImeCursor cursor = { .x = 5.0f, .y = 9.0f, .active = 1 };
    assert(wayland_sync_ime_cursor(s, cursor));
    ti_enter(s, s->ti, (void *)&other);
    assert(!commits && !enabled);
    ti_enter(s, s->ti, s->wl_surf);
    assert(enabled == 1 && rectangles == 1 && commits == 1 && left == 10);
    ti_preedit(s, s->ti, "かな", 0, 6);
    cursor.x += 1;
    assert(wayland_sync_ime_cursor(s, cursor));
    assert(enabled == 1 && rectangles == 2 && commits == 2 && left == 12);
    ti_done(s, s->ti, 2);
    assert(s->ime_preedit_len == 6);
    ti_commit(s, s->ti, "仮名");
    ti_done(s, s->ti, 2);
    uint8_t word[8];
    assert(ui_ime_commit_queue_pop(&s->ime_commits, word, sizeof word) == 6);
    assert(!memcmp(word, "仮名", 6));
    ti_commit(s, s->ti, "late");
    ti_leave(s, s->ti, s->wl_surf);
    ti_commit(s, s->ti, "ignored");
    ti_done(s, s->ti, 2);
    assert(!ui_ime_commit_queue_peek_len(&s->ime_commits));
    ti_enter(s, s->ti, s->wl_surf);
    assert(disabled == 1 && enabled == 2 && commits == 4 && left == 12);
    ti_commit(s, s->ti, "late");
    assert(wayland_sync_ime_cursor(s, (UiImeCursor){0}));
    assert(disabled == 2 && commits == 5);
    ti_done(s, s->ti, 4);
    assert(!ui_ime_commit_queue_peek_len(&s->ime_commits));
    ti_leave(s, s->ti, s->wl_surf);
    ti_enter(s, s->ti, s->wl_surf);
    assert(disabled == 2 && enabled == 2 && commits == 5);
    ti_leave(s, s->ti, s->wl_surf);
    cursor.x = 15.0f;
    assert(wayland_sync_ime_cursor(s, cursor));
    assert(wayland_sync_ime_cursor(s, (UiImeCursor){0}));
    ti_enter(s, s->ti, s->wl_surf);
    assert(disabled == 2 && enabled == 2 && commits == 5);
    assert(wayland_sync_ime_cursor(s, cursor));
    assert(enabled == 3 && left == 30 && commits == 6);
    ti_leave(s, s->ti, (void *)&other);
    ti_preedit(s, s->ti, "한", 0, 3);
    ti_done(s, s->ti, 6);
    assert(s->ime_preedit_len == 3);
    ti_leave(s, s->ti, s->wl_surf);
    assert(!s->ime_preedit_len);
    // A field may become inactive while the compositor ignores requests.
    assert(wayland_sync_ime_cursor(s, (UiImeCursor){0}));
    assert(disabled == 2 && commits == 6);
    ti_enter(s, s->ti, s->wl_surf);
    assert(disabled == 3 && enabled == 3 && commits == 7);
    pthread_mutex_destroy(&s->mu);
    puts("Wayland text input focus and composition passed");
}
#else
int main(void) { return 77; }
#endif
