// Judges ui_system.h alone: with no arguments its own checks and a fuzz run; with KEY FILE, exits 0
// when the message in FILE is accepted for KEY. Driven by system_host_tests.blood.
#define _POSIX_C_SOURCE 200809L // mkstemp, setenv
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#define UI_SYSTEM_HAS_PLATFORM 1
#include "ui_system.h"

static uint32_t g_wakes, g_sets;
static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len) {
    (void)host; (void)key; (void)data; (void)len;
    g_sets++;
    return 1u;
}
static bool ui_system_platform_look(uint32_t *bits_out) { *bits_out = UI_LOOK_DARK; return true; }
static void ui_system_platform_wake(void) { g_wakes++; }
static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap) {
    if (host != 7u || cap < UI_SYS_FRAME_TIME_BYTES) return 0u;
    memset(out, 5, UI_SYS_FRAME_TIME_BYTES);
    return UI_SYS_FRAME_TIME_BYTES;
}
static bool ui_system_platform_idle(uint32_t *ms_out) { *ms_out = 258u; return true; }
static bool ui_system_platform_date_size(uint32_t size_out[2]) { size_out[0] = 97u; size_out[1] = 22u; return true; }

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "system_host_test: line %d\n", __LINE__); return 1; } } while (0)

static uint64_t next(uint8_t *out, uint64_t cap) { return blood_ui_system_get(0u, UI_SYS_NEXT_EVENT, out, cap); }

static int queue_checks(void) {
    uint8_t out[256];
    // Before anything reads, an event is kept but holds up no wait.
    CHECK(!ui_system_has_reader() && ui_system_emit_reopen(true) && !ui_system_pending());
    CHECK(next(NULL, 0u) == 2u && ui_system_has_reader() && ui_system_pending());
    CHECK(next(out, sizeof(out)) == 2u && !ui_system_pending());
    g_wakes = 0u;
    CHECK(ui_system_has_reader());
    CHECK(ui_system_emit_menu(UI_SYS_MENU_BAR, 0x01020304u, 7u) && g_wakes == 1u && ui_system_pending());
    // Too small a buffer learns the length and leaves the record.
    CHECK(next(NULL, 0u) == 10u && next(out, 9u) == 10u && next(out, 10u) == 10u);
    const uint8_t want[10] = { 1, 1, 4, 3, 2, 1, 7, 0, 0, 0 };
    CHECK(memcmp(out, want, 10u) == 0 && next(out, sizeof(out)) == 0u);

    // Only the latest look is kept, behind what came before it.
    CHECK(ui_system_emit_appearance(1u) && ui_system_emit_popup_closed(9u) && ui_system_emit_appearance(2u));
    CHECK(next(out, sizeof(out)) == 5u && out[0] == UI_SYS_EV_POPUP_CLOSED && out[1] == 9u);
    CHECK(next(out, sizeof(out)) == 5u && out[0] == UI_SYS_EV_APPEARANCE && out[1] == 2u);
    CHECK(next(out, sizeof(out)) == 0u);

    CHECK(!ui_system_emit_open(true, (const uint8_t *)"a\xff", 2u) && !ui_system_emit_open(true, (const uint8_t *)"a\0b", 3u));
    CHECK(!ui_system_emit_open(true, (const uint8_t *)"", 0u) && !ui_system_emit_open(true, NULL, 4u) && !ui_system_pending());
    CHECK(ui_system_emit_file_wanted(3u, 4u, (const uint8_t *)"/\xc3\xbc", 3u) && next(out, sizeof(out)) == 16u && out[9] == 3u);

    for (uint32_t i = 0u; i < UI_SYS_MAX_QUEUED; i++) CHECK(ui_system_emit_popup_closed(i));
    CHECK(!ui_system_emit_popup_closed(999u) && !ui_system_emit_appearance(1u));
    for (uint32_t i = 0u; i < UI_SYS_MAX_QUEUED; i++) CHECK(next(out, sizeof(out)) == 5u && (out[1] | out[2] << 8) == (int)i);
    CHECK(next(out, sizeof(out)) == 0u);

    CHECK(blood_ui_system_get(0u, UI_SYS_APPEARANCE, out, 4u) == 4u && out[0] == UI_LOOK_DARK);
    CHECK(blood_ui_system_get(0u, 99u, out, 4u) == 0u);
    CHECK(blood_ui_system_get(0u, UI_SYS_IDLE_MS, out, 4u) == 4u && out[0] == 2u && out[1] == 1u);
    CHECK(ui_system_emit_surface(0x0000000100000005uLL, 3u, true) && next(out, sizeof(out)) == 14u);
    const uint8_t surface[14] = { 7, 3, 0, 0, 0, 1, 5, 0, 0, 0, 1, 0, 0, 0 };
    CHECK(memcmp(out, surface, 14u) == 0);
    CHECK(ui_system_emit_date(0x0000000100000005uLL, 3u, 2031u, 7u, 8u) && next(out, sizeof(out)) == 25u);
    const uint8_t date[25] = { 10, 3, 0, 0, 0, 0xEF, 7, 0, 0, 7, 0, 0, 0, 8, 0, 0, 0, 5, 0, 0, 0, 1, 0, 0, 0 };
    CHECK(memcmp(out, date, 25u) == 0);
    CHECK(!ui_system_emit_date(1u, 3u, 2031u, 2u, 29u) && !ui_system_emit_date(1u, 3u, 0u, 1u, 1u) && !ui_system_pending());
    CHECK(ui_system_day_ok(2000u, 2u, 29u) && !ui_system_day_ok(1900u, 2u, 29u) && ui_system_day_ok(2028u, 2u, 29u) && !ui_system_day_ok(2031u, 4u, 31u));
    CHECK(blood_ui_system_get(0u, UI_SYS_DATE_SIZE, NULL, 0u) == 8u && blood_ui_system_get(0u, UI_SYS_DATE_SIZE, out, 8u) == 8u && out[0] == 97u && out[4] == 22u);
    CHECK(ui_system_emit_caret(0x0000000100000005uLL, 9u) && next(out, sizeof(out)) == 13u);
    const uint8_t taken[13] = { 11, 9, 0, 0, 0, 5, 0, 0, 0, 1, 0, 0, 0 };
    CHECK(memcmp(out, taken, 13u) == 0);
    CHECK(ui_system_emit_alert(9u, 1u) && next(out, sizeof(out)) == 9u && out[0] == 12u && out[1] == 9u && out[5] == 1u);
    CHECK(ui_system_emit_alert_text(9u, (const uint8_t *)"abc", 3u) && next(out, sizeof(out)) == 12u && out[0] == 13u && out[5] == 3u && out[11] == 'c');
    CHECK(ui_system_emit_alert_text(9u, (const uint8_t *)"", 0u) && next(out, sizeof(out)) == 9u && out[5] == 0u);
    CHECK(ui_system_emit_reopen(true) && next(out, sizeof(out)) == 2u && out[0] == 8u && out[1] == 1u);
    CHECK(ui_system_emit_quit() && next(out, sizeof(out)) == 1u && out[0] == 9u);
    return 0;
}

static int drop_checks(void) {
    uint8_t out[64];
    const UiSysStr two[2] = { { (const uint8_t *)"/a", 2u }, { (const uint8_t *)"/bc", 3u } };
    const UiSysStr bad[1] = { { (const uint8_t *)"\xc0\x80", 2u } };
    uint32_t t = ui_system_put_drop(5u, two, 2u);
    uint64_t key = UI_SYS_DROP_PATHS | (uint64_t)t << 32;
    CHECK(t != 0u && t < 1u << 24 && ui_system_put_drop(5u, bad, 1u) == 0u && ui_system_put_drop(0u, two, 2u) == 0u);
    // Another window, or another token, gets nothing.
    CHECK(blood_ui_system_get(6u, key, out, 64u) == 0u && blood_ui_system_get(5u, UI_SYS_DROP_PATHS, out, 64u) == 0u);
    CHECK(blood_ui_system_get(5u, key, out, 64u) == 13u && out[0] == 2u && out[10] == '/' && blood_ui_system_get(5u, key, out, 64u) == 0u);
    t = ui_system_put_drop(5u, two, 1u);
    uint32_t other = ui_system_put_drop(6u, two, 1u);
    ui_system_forget_host(5u);
    CHECK(blood_ui_system_get(5u, UI_SYS_DROP_PATHS | (uint64_t)t << 32, out, 64u) == 0u);
    CHECK(blood_ui_system_get(6u, UI_SYS_DROP_PATHS | (uint64_t)other << 32, out, 64u) == 6u);
    uint32_t first = ui_system_put_drop(7u, two, 1u);
    for (uint32_t i = 0u; i < UI_SYS_MAX_DROPS; i++) t = ui_system_put_drop(7u, two, 1u);
    CHECK(blood_ui_system_get(7u, UI_SYS_DROP_PATHS | (uint64_t)first << 32, out, 64u) == 0u);
    CHECK(blood_ui_system_get(7u, UI_SYS_DROP_PATHS | (uint64_t)t << 32, out, 64u) == 6u);
    ui_system_forget_host(7u);
    CHECK(g_sys_drops.count == 0u && g_sys_drops.head == NULL && g_sys_drops.tail == NULL);
    return 0;
}

static int picture_checks(void) {
    static uint8_t out[64], big[4096] = "\x89PNG\r\n\x1a\n";
    static const struct { uint32_t kind; const char *head; } heads[] = {
        { UI_PICTURE_PNG, "\x89PNG\r\n\x1a\n--------" }, { UI_PICTURE_JPEG, "\xff\xd8\xff\xe0------------" },
        { UI_PICTURE_GIF, "GIF89a----------" }, { UI_PICTURE_TIFF, "II*\0------------" }, { UI_PICTURE_TIFF, "MM\0*------------" },
        { UI_PICTURE_WEBP, "RIFF----WEBP----" }, { UI_PICTURE_HEIC, "----ftypheic----" },
        { 0u, "----ftypisom----" }, { 0u, "RIFF----WAVE----" }, { 0u, "%PDF-1.7--------" }, { 0u, "<svg xmlns=------" },
    };
    for (size_t i = 0u; i < sizeof(heads) / sizeof(heads[0]); i++) {
        CHECK(ui_system_picture_kind((const uint8_t *)heads[i].head, 16u) == heads[i].kind);
        CHECK(ui_system_picture_kind((const uint8_t *)heads[i].head, 15u) == 0u);
    }
    const UiSysStr png = { (const uint8_t *)heads[0].head, 16u }, jpeg = { (const uint8_t *)heads[1].head, 16u }, text = { (const uint8_t *)heads[9].head, 16u };

    // A drop leaves out what is no picture. The list names the rest, for this window alone.
    const UiSysStr drop[3] = { png, text, jpeg };
    uint32_t t = ui_system_put_picture_drop(5u, drop, 3u);
    uint64_t list = UI_SYS_DROP_PATHS | (uint64_t)t << 32;
    CHECK(t != 0u && ui_system_put_picture_drop(5u, &text, 1u) == 0u && ui_system_put_picture_drop(0u, drop, 3u) == 0u);
    CHECK(blood_ui_system_get(6u, list, out, 64u) == 0u && blood_ui_system_get(5u, list, out, 64u) == 18u);
    CHECK(out[4] == UI_PICTURE_PNG && out[5] == 16u && out[13] == UI_PICTURE_JPEG && g_sys_pictures.count == 2u);
    uint64_t first = UI_SYS_PICTURE_BYTES | (uint64_t)(out[0] | out[1] << 8) << 32;
    CHECK(blood_ui_system_get(0u, first, NULL, 0u) == 16u && blood_ui_system_get(0u, first, out + 32, 15u) == 16u);
    CHECK(blood_ui_system_get(0u, first, out + 32, 16u) == 16u && memcmp(out + 32, png.ptr, 16u) == 0);
    CHECK(blood_ui_system_get(0u, first, out + 32, 16u) == 0u && blood_ui_system_get(0u, UI_SYS_PICTURE_BYTES, out, 64u) == 0u);
    // The window closes with the second one unread.
    ui_system_forget_host(0u);
    CHECK(g_sys_pictures.count == 1u);
    ui_system_forget_host(5u);
    CHECK(g_sys_pictures.count == 0u && g_sys_picture_bytes == 0u && g_sys_pictures.tail == NULL);

    // One picture too many pushes out the oldest; so do too many bytes.
    uint32_t oldest = ui_system_put_picture(0u, png.ptr, 16u);
    for (uint32_t i = 1u; i < UI_SYS_MAX_PICTURES; i++) t = ui_system_put_picture(0u, png.ptr, 16u);
    CHECK(g_sys_pictures.count == UI_SYS_MAX_PICTURES && ui_system_put_picture(0u, png.ptr, 16u) != 0u && g_sys_pictures.count == UI_SYS_MAX_PICTURES);
    CHECK(ui_system_take_picture(oldest) == NULL);
    UiSysRec *mine = ui_system_take_picture(t);
    CHECK(mine != NULL && mine->len == 16u && ui_system_take_picture(t) == NULL);
    sys_rec_free(mine);
    ui_system_forget_pictures(0u, 0u);
    uint8_t *huge = calloc(1u, UI_SYS_MAX_PICTURE + 1u);
    if (!huge) return 1;
    memcpy(huge, png.ptr, 8u);
    CHECK(ui_system_put_picture(0u, huge, UI_SYS_MAX_PICTURE + 1u) == 0u);
    for (int i = 0; i < 5; i++) CHECK(ui_system_put_picture(0u, huge, UI_SYS_MAX_PICTURE) != 0u);
    CHECK(g_sys_pictures.count == 4u && g_sys_picture_bytes == UI_SYS_MAX_PICTURE_BYTES);
    ui_system_forget_pictures(0u, 0u);
    free(huge);

    // Offered to a drag: both pictures are gone after it, whatever the platform did.
    uint64_t a = blood_ui_system_set(0u, UI_SYS_PICTURE, big, sizeof(big)), b = blood_ui_system_set(0u, UI_SYS_PICTURE, png.ptr, 16u);
    uint32_t keep = ui_system_put_picture(0u, png.ptr, 16u);
    CHECK(a >> 32 == UI_PICTURE_PNG && b >> 32 == UI_PICTURE_PNG && blood_ui_system_set(0u, UI_SYS_PICTURE, text.ptr, 16u) == 0u);
    uint8_t drag[21] = { 7, 0, 0, 0, 5, 0, 0, 0, 'a', '.', 'p', 'n', 'g' };
    sys_put_u32(sys_put_u32(drag + 13, (uint32_t)a), (uint32_t)b);
    CHECK(blood_ui_system_set(1u, UI_SYS_DRAG_PICTURE, drag, 20u) == 0u && g_sys_pictures.count == 3u);
    CHECK(blood_ui_system_set(1u, UI_SYS_DRAG_PICTURE, drag, 21u) == 1u && g_sys_pictures.count == 1u);
    UiSysRec *kept = ui_system_take_picture(keep);
    CHECK(kept != NULL);
    sys_rec_free(kept);
    return 0;
}

static int wipe_checks(void) {
    // rec_free cannot be read after free, so what it calls is judged on memory that stays.
    uint8_t secret[32];
    memset(secret, 0xA5, sizeof(secret));
    sys_wipe(secret, sizeof(secret));
    for (size_t i = 0u; i < sizeof(secret); i++) CHECK(secret[i] == 0u);
    return 0;
}

static int refuse_checks(void) {
    static const struct { uint32_t key; uint32_t len; uint8_t data[40]; } bad[] = {
        { UI_SYS_MENU_BAR, 5, { 0, 0, 0, 0, UI_SYS_OP_SEPARATOR } },                             // not in a menu
        { UI_SYS_MENU_BAR, 9, { 0, 0, 0, 0, UI_SYS_OP_SUBMENU, 0, 0, 0, 0 } },                   // never closed
        { UI_SYS_MENU_BAR, 5, { 0, 0, 0, 0, UI_SYS_OP_END } },                                   // closed twice
        { UI_SYS_MENU_BAR, 5, { 0, 0, 0, 0, 9 } },                                               // unknown item
        { UI_SYS_POPUP_MENU, 13, { 0, 0, 0, 0, 0, 0, 0xC0, 0x7F, 0, 0, 0, 0, UI_SYS_OP_SEPARATOR } }, // x is not a number
        { UI_SYS_STATUS_ITEM, 16, { 0 } },                                                       // neither symbol nor title
        { UI_SYS_POPUP_MENU, 18, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, UI_SYS_OP_ROLE, 19, 0, 0, 0, 0 } }, // unknown role
        { UI_SYS_POPUP_MENU, 19, { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, UI_SYS_OP_ROLE, 1, 1, 0, 0, 0, 0xFF } }, // title is not UTF-8
        { UI_SYS_ACCEPT_FILES, 1, { 4 } },
        { UI_SYS_DROP_VERDICT, 1, { 2 } },
        { UI_SYS_DATE_FIELD, 0, { 0 } },
        { UI_SYS_DATE_FIELD, 20, { 3, 0, 0, 0, 0xEF, 7, 0, 0, 2, 0, 0, 0, 30, 0, 0, 0, 0, 0, 0, 0 } }, // 30 February
        { UI_SYS_DATE_FIELD, 16, { 3, 0, 0, 0, 0xEF, 7, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0 } },             // no label
        { UI_SYS_DRAG_PICTURE, 18, { 0, 0, 0, 0, 2, 0, 0, 0, '/', 'a', 1, 0, 0, 0, 0, 0, 0, 0 } },
        { UI_SYS_DRAG_PICTURE, 18, { 0, 0, 0, 0, 2, 0, 0, 0, 'b', 'a', 0, 0, 0, 0, 1, 0, 0, 0 } }, // no picture
        { UI_SYS_FILE_DONE, 0, { 0 } },
        { UI_SYS_DRAG_FILE, 15, { 0, 0, 0, 0, 2, 0, 0, 0, '/', 'a', 1, 0, 0, 0, 'b' } },          // a path, not a name
        { UI_SYS_DRAG_FILE, 15, { 0, 0, 0, 0, 2, 0, 0, 0, '.', '.', 1, 0, 0, 0, 'b' } },
        { UI_SYS_DRAG_FILE, 0, { 0 } },
        { UI_SYS_FRAME_NAME, 0, { 0 } },
        { UI_SYS_FRAME_NAME, 7, { 3, 0, 0, 0, 'a', ' ', 'b' } },
        { UI_SYS_SPINS, 40, { 0 } },                                                              // cut short
        { UI_SYS_NEXT_EVENT, 0, { 0 } },
    };
    g_sets = 0u;
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); i++) {
        if (blood_ui_system_set(1u, bad[i].key, bad[i].data, bad[i].len) != 0u) {
            fprintf(stderr, "system_host_test: accepted bad message %zu\n", i);
            return 1;
        }
    }
    CHECK(g_sets == 0u && blood_ui_system_set(1u, UI_SYS_MENU_BAR, NULL, 0u) == 1u && g_sets == 1u);
    CHECK(blood_ui_system_set(1u, UI_SYS_MENU_BAR, NULL, 4u) == 0u && blood_ui_system_set(1u, 0u, NULL, 0u) == 0u);
    CHECK(blood_ui_system_set(1u, UI_SYS_FRAME_NAME, (const uint8_t *)"\4\0\0\0ma-1", 8u) == 1u);
    uint8_t deep[4 + 5 * 9 + 9] = { 0 };
    for (int i = 0; i < 9; i++) { deep[4 + 5 * i] = UI_SYS_OP_SUBMENU; deep[4 + 45 + i] = UI_SYS_OP_END; }
    CHECK(!ui_system_check(UI_SYS_MENU_BAR, deep, sizeof(deep)));
    // One level less fits.
    uint8_t fits[4 + 5 * 8 + 8] = { 0 };
    for (int i = 0; i < 8; i++) { fits[4 + 5 * i] = UI_SYS_OP_SUBMENU; fits[4 + 40 + i] = UI_SYS_OP_END; }
    CHECK(ui_system_check(UI_SYS_MENU_BAR, fits, sizeof(fits)));
    return 0;
}

// Random and randomly damaged messages, each in a block of exactly its size, so that ASan sees a
// read past the end; walks what was accepted as a host would.
static int fuzz(void) {
    uint64_t x = 88172645463325252uLL;
    uint32_t taken = 0u;
    for (uint32_t round = 0u; round < 400000u; round++) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        uint32_t key = 1u + (uint32_t)(x % 14u);
        uint32_t len = (uint32_t)(x >> 8) % 48u;
        uint8_t *m = malloc(len ? len : 1u);
        if (!m) return 1;
        uint64_t y = x;
        for (uint32_t i = 0u; i < len; i++) {
            y ^= y << 13; y ^= y >> 7; y ^= y << 17;
            m[i] = (y & 3u) ? (uint8_t)((y >> 8) % 6u) : (uint8_t)(y >> 8);
        }
        if (ui_system_check(key, m, len) && len > 0u) {
            taken++;
            if (key <= UI_SYS_POPUP_MENU) {
                UiSysReader r = ui_sys_reader(m, len);
                UiSysItem it;
                (void)ui_sys_u32(&r);
                if (key == UI_SYS_POPUP_MENU) { (void)ui_sys_f32(&r); (void)ui_sys_f32(&r); }
                if (key == UI_SYS_STATUS_ITEM) { (void)ui_sys_str(&r); (void)ui_sys_str(&r); (void)ui_sys_str(&r); }
                while (ui_sys_item(&r, &it)) {}
                if (r.bad) return 1;
            }
        }
        free(m);
    }
    CHECK(taken > 1000u);
    return 0;
}

// The recorder's file: only the environment names it, the first report replaces it, later ones add.
// Two messages with one number do not compile.
static bool is_key(uint64_t key) {
    switch (key) {
        case UI_SYS_SPINS:
        case UI_SYS_COUNTDOWNS:
        case UI_SYS_CARET:
        case UI_SYS_ALERT:
        case UI_SYS_MENU_BAR:
        case UI_SYS_STATUS_ITEM:
        case UI_SYS_POPUP_MENU:
        case UI_SYS_ACCEPT_FILES:
        case UI_SYS_DROP_VERDICT:
        case UI_SYS_SURFACES:
        case UI_SYS_FOCUS_SURFACE:
        case UI_SYS_DRAG_FILE:
        case UI_SYS_FILE_DONE:
        case UI_SYS_FRAME_LOG:
        case UI_SYS_FRAME_REPORT:
        case UI_SYS_FRAME_NAME:
        case UI_SYS_DRAG_PICTURE:
        case UI_SYS_PICTURE:
        case UI_SYS_PICTURE_FORGET:
        case UI_SYS_DATE_FIELD:
        case UI_SYS_DATE_SIZE:
        case UI_SYS_FIELD_TEXT:
        case UI_SYS_CARET_MOVED:
        case UI_SYS_FORGET_TEXTS:
        case UI_SYS_TEXT_AREA:
        case UI_SYS_NEXT_EVENT:
        case UI_SYS_APPEARANCE:
        case UI_SYS_DROP_PATHS:
        case UI_SYS_FRAME_TIMES:
        case UI_SYS_FRAME_WANTED:
        case UI_SYS_IDLE_MS:
        case UI_SYS_PICTURE_BYTES:
            return true;
        default:
            return false;
    }
}

static int countdown_checks(void) {
    struct { float v[17]; uint32_t period, last; } cd[17], was;
    for (int i = 0; i < 17; i++) {
        cd[i].period = 30u; cd[i].last = 5u;
        memcpy(cd[i].v, (float[]){ 20, 20, 13, 1.5f, 10, 0.1f, 0.2f, 0.3f, 1, 0.5f, 0, 0, 1, 0.4f, 0.4f, 0.4f, 0.8f }, sizeof cd[i].v);
    }
    const uint8_t *raw = (const uint8_t *)cd;
    CHECK(sizeof cd[0] == 76u && ui_system_check(UI_SYS_COUNTDOWNS, NULL, 0u) && ui_system_check(UI_SYS_COUNTDOWNS, raw, 16u * 76u));
    CHECK(!ui_system_check(UI_SYS_COUNTDOWNS, raw, 17u * 76u) && !ui_system_check(UI_SYS_COUNTDOWNS, raw, 75u));
    UiSysReader r = ui_sys_reader(raw, 76u);
    UiSysCountdown got;
    CHECK(ui_sys_countdown(&r, &got) && got.size == 10.0f && got.late[0] == 0.5f && got.text[3] == 0.8f && got.period == 30u && got.last == 5u);
    was = cd[0];
    static const struct { int at; float to; } wrong[] = { { 0, NAN }, { 2, 0 }, { 3, -1 }, { 4, 0 }, { 4, 101 }, { 5, 2 }, { 12, -1 }, { 16, 1.5f } };
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        cd[0].v[wrong[i].at] = wrong[i].to;
        CHECK(!ui_system_check(UI_SYS_COUNTDOWNS, raw, 76u));
        cd[0] = was;
    }
    static const struct { uint32_t period, last; bool ok; } times[] = { { 2u, 0u, true }, { 120u, 119u, true }, { 1u, 0u, false }, { 121u, 5u, false }, { 30u, 30u, false }, { 0u, 0u, false } };
    for (size_t i = 0; i < sizeof times / sizeof times[0]; i++) {
        cd[0].period = times[i].period; cd[0].last = times[i].last;
        CHECK(ui_system_check(UI_SYS_COUNTDOWNS, raw, 76u) == times[i].ok);
    }
    float at[UI_SYS_COUNTDOWN_KEYS], level[UI_SYS_COUNTDOWN_KEYS];
    for (uint32_t p = 2u; p <= UI_SYS_COUNTDOWN_MAX_S; p++) {
        uint32_t n = ui_sys_countdown_keys(p, at, level);
        CHECK(n == 2u * p + 1u && n <= UI_SYS_COUNTDOWN_KEYS && at[0] == 0.0f && at[n - 1u] == 1.0f && level[0] == level[n - 1u]);
        for (uint32_t i = 1u; i < n; i++) CHECK(at[i] > at[i - 1u] && level[i] > 0.0f && level[i] <= 1.0f);
        // A quarter of a second into second k all p - k are seen, and it stays so to the second's end.
        for (uint32_t k = 0u; k < p; k++) CHECK(level[2u * k + 1u] == (float)(p - k) / (float)p && level[2u * k + 2u] == level[2u * k + 1u]);
    }
    return 0;
}

static int caret_checks(void) {
    struct { uint32_t rev, overlay; float v[8]; } ct = { 7u, 1u, { 10, 20, 1.5f, 14, 0.2f, 0.2f, 0.2f, 0.9f } }, was = ct;
    const uint8_t *raw = (const uint8_t *)&ct;
    CHECK(sizeof ct == UI_SYS_CARET_BYTES && ui_system_check(UI_SYS_CARET, NULL, 0u) && ui_system_check(UI_SYS_CARET, raw, 40u));
    CHECK(!ui_system_check(UI_SYS_CARET, raw, 39u));
    static const struct { int at; float to; } wrong[] = { { 0, NAN }, { 2, 0 }, { 3, -1 }, { 4, 2 }, { 7, -1 } };
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        ct.v[wrong[i].at] = wrong[i].to;
        CHECK(!ui_system_check(UI_SYS_CARET, raw, 40u));
        ct = was;
    }
    ct.overlay = 2u;
    CHECK(!ui_system_check(UI_SYS_CARET, raw, 40u));
    return 0;
}

static int frame_checks(void) {
    CHECK(is_key(UI_SYS_FRAME_LOG) && !is_key(0u));
    const uint8_t area[32] = { 0 };
    CHECK(ui_system_check(UI_SYS_TEXT_AREA, area, 32u) && ui_system_check(UI_SYS_TEXT_AREA, area, 8u) && !ui_system_check(UI_SYS_TEXT_AREA, area, 9u) && !ui_system_check(UI_SYS_TEXT_AREA, area, 0u));
    enum { WORDS = 17, BYTES = 4 * WORDS };
    static float spin[WORDS * 17]; // the kind and the period are whole numbers in it
    for (int i = 0; i < 17; i++) memcpy(spin + WORDS * i, (float[WORDS]){ 0, 20, 20, 8, 0, 4.7f, 0, 1, 0.1f, 0.2f, 0.3f, 1, 3, 0, 0, 0, 0 }, BYTES);
    const uint8_t *raw = (const uint8_t *)spin;
    CHECK(ui_system_check(UI_SYS_SPINS, NULL, 0u) && ui_system_check(UI_SYS_SPINS, raw, 16u * BYTES));
    CHECK(!ui_system_check(UI_SYS_SPINS, raw, 17u * BYTES) && !ui_system_check(UI_SYS_SPINS, raw, BYTES + 1u));
    static const struct { int at; float to; } wrong[] = { { 0, 1 }, { 3, 0 }, { 3, NAN }, { 5, 0 }, { 7, -1 }, { 8, 2 }, { 11, -1 }, { 12, 0 }, { 12, 101 }, { 13, 0.5f }, { 14, 0.5f } };
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        float was = spin[wrong[i].at];
        spin[wrong[i].at] = wrong[i].to;
        CHECK(!ui_system_check(UI_SYS_SPINS, raw, BYTES));
        spin[wrong[i].at] = was;
    }
    // One that fills or runs does not turn as well, and takes a time that can be told; only a window has a length.
    const uint64_t half_minute = 30000000000uLL;
    const struct { uint32_t kind; uint64_t ns; float rate, part, gone; bool ok; } moves[] = {
        { UI_SYS_FILLS, half_minute, 0, 0, 0, true }, { UI_SYS_FILLS, half_minute, 3, 0, 0, false }, { UI_SYS_FILLS, 1u, 0, 0, 0, false },
        { UI_SYS_FILLS, UINT64_MAX, 0, 0, 0, false }, { UI_SYS_FILLS, half_minute, 0, 0.5f, 0, false }, { UI_SYS_TURNS, half_minute, 3, 0, 0, false },
        { UI_SYS_RUNS, half_minute, 0, 0.01f, 0.6f, true }, { UI_SYS_RUNS_ARC, half_minute, 0, 1, 0, true }, { UI_SYS_RUNS, half_minute, 0, 0, 0, false },
        { UI_SYS_RUNS, half_minute, 0, 1.1f, 0, false }, { UI_SYS_RUNS, half_minute, 0, 0.1f, -0.1f, false }, { 4u, half_minute, 0, 0.1f, 0, false },
    };
    for (size_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
        memcpy(spin, &moves[i].kind, 4u);
        memcpy(spin + 12, &moves[i].rate, 12u);
        memcpy(spin + 15, &moves[i].ns, 8u);
        CHECK(ui_system_check(UI_SYS_SPINS, raw, BYTES) == moves[i].ok);
        if (!moves[i].ok) continue;
        UiSysReader r = ui_sys_reader(raw, BYTES);
        UiSysSpin sp;
        CHECK(ui_sys_spin(&r, &sp) && sp.kind == moves[i].kind && sp.period_ns == moves[i].ns && sp.gone == moves[i].gone && sp.ink[3] == 1.0f && sp.at[4] == 4.7f);
    }
    const uint8_t one = 1u, two = 2u;
    const char *head = "window,kind,after,clock_ns,submit_ns,shown_ns,gpu_ns,update_ns,draw_ns,layout_ns,encode_ns,submit_work_ns,allocs\n";
    uint8_t out[64], frames[2u * UI_SYS_FRAME_NUMBERS * 8u] = { 0 };
    char path[] = "/tmp/ui-frames-XXXXXX", read[512], want[512];
    // The second is a frame: its number 7, then 0x0101 for each, the largest number last.
    for (uint32_t i = 0u; i < UI_SYS_FRAME_NUMBERS * 8u; i++) {
        uint32_t k = i / 8u, b = i % 8u;
        uint8_t v = k == 0u ? (b == 0u ? 7u : 0u) : k == UI_SYS_FRAME_NUMBERS - 1u ? 255u : (b < 2u ? 1u : 0u);
        frames[UI_SYS_FRAME_NUMBERS * 8u + i] = v;
    }
    int fd = mkstemp(path);
    CHECK(fd >= 0 && write(fd, "stale and longer", 16) == 16 && close(fd) == 0);
    CHECK(ui_system_check(UI_SYS_FRAME_LOG, &one, 1u) && ui_system_check(UI_SYS_FRAME_LOG, NULL, 0u));
    CHECK(!ui_system_check(UI_SYS_FRAME_LOG, &two, 1u) && !ui_system_check(UI_SYS_FRAME_REPORT, NULL, 0u));
    CHECK(!ui_system_check(UI_SYS_FRAME_REPORT, frames, sizeof(frames) - 1u));
    unsetenv("BLOOD_UI_FRAMES");
    CHECK(blood_ui_system_get(0u, UI_SYS_FRAME_WANTED, NULL, 0u) == 0u);
    CHECK(blood_ui_system_set(0u, UI_SYS_FRAME_REPORT, frames, sizeof(frames)) == 0u);
    setenv("BLOOD_UI_FRAMES", path, 1);
    CHECK(blood_ui_system_get(0u, UI_SYS_FRAME_WANTED, NULL, 0u) == 1u);
    CHECK(blood_ui_system_set(0u, UI_SYS_FRAME_REPORT, frames, sizeof(frames)) == 1u);
    CHECK(blood_ui_system_set(0u, UI_SYS_FRAME_REPORT, frames + sizeof(frames) / 2u, sizeof(frames) / 2u) == 1u);
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(read, 1u, sizeof(read) - 1u, f) : 0u;
    read[n] = 0;
    const char *row = "7,257,257,257,257,257,257,257,257,257,257,257,18446744073709551615\n";
    (void)snprintf(want, sizeof(want), "%s%s%s", head, row, row);
    CHECK(f && strcmp(read, want) == 0);
    fclose(f);
    unlink(path);
    unsetenv("BLOOD_UI_FRAMES");
    CHECK(blood_ui_system_get(7u, UI_SYS_FRAME_TIMES, out, sizeof(out)) == UI_SYS_FRAME_TIME_BYTES && out[23] == 5u);
    CHECK(blood_ui_system_get(7u, UI_SYS_FRAME_TIMES, NULL, 64u) == 0u);
    return 0;
}

static int key_checks(void) {
    uint8_t one[1] = { 1 };
    for (uint64_t key = 0u; key < 256u; key++) if (ui_system_check(key, one, 1u)) CHECK(is_key(key));
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3) {
        static uint8_t data[1u << 16];
        FILE *f = fopen(argv[2], "rb");
        if (!f) return 2;
        size_t n = fread(data, 1u, sizeof(data), f);
        fclose(f);
        return ui_system_check(strtoull(argv[1], NULL, 10), data, n) ? 0 : 3;
    }
    return frame_checks() || countdown_checks() || caret_checks() || queue_checks() || drop_checks() || picture_checks() || wipe_checks() || key_checks() || refuse_checks() || fuzz();
}
