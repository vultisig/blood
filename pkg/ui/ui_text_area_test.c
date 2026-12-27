// Runs ui_text_area.h: by itself against a slow reading of the same questions, and with a file over the
// messages that the toolkit wrote (rich_a11y_tests.blood), printing what a screen reader would be told.
#include "ui_text_area.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "ui_text_area_test: line %d\n", __LINE__); return 1; } } while (0)

static uint8_t msg[1u << 21];
static size_t msg_len;
static void put_u32(uint32_t v) { for (int i = 0; i < 4; i++) msg[msg_len++] = (uint8_t)(v >> (8 * i)); }
static void put_f32(float f) { uint32_t u; memcpy(&u, &f, 4); put_u32(u); }
static void head(uint32_t at, uint32_t gone, uint32_t added, uint32_t from, uint32_t to, uint32_t rows) {
    msg_len = 0u; put_u32(7u); put_u32(0u); put_u32(at); put_u32(gone); put_u32(added); put_u32(from); put_u32(to); put_u32(rows);
}
static void add(const char *s) { size_t n = strlen(s); memcpy(msg + msg_len, s, n); msg_len += n; }

static uint32_t rnd(uint64_t *x, uint32_t n) { *x ^= *x << 13; *x ^= *x >> 7; *x ^= *x << 17; return (uint32_t)((*x >> 11) % n); }

// Every line begins where the one before it ends, each unit is in the line it is said to be in, and
// numbers and places find each other.
static int lines_hold(const UiTextArea *a) {
    UiTextSpan s = { 0u, 0u };
    uint32_t at = 0u, n = 0u;
    for (;; n++) {
        if (ui_text_line(a, n, UINT32_MAX, &s) != n) break;
        CHECK(s.from == at && s.from + s.units <= a->units);
        at += s.units;
        for (uint32_t u = s.from; u < at; u++) {
            UiTextSpan t;
            CHECK(ui_text_line(a, UINT32_MAX, u, &t) == n && t.from == s.from && t.units == s.units);
        }
        CHECK(n < 10000u);
    }
    CHECK(at == a->units && n > 0u);
    UiTextSpan last;
    CHECK(ui_text_line(a, UINT32_MAX, a->units, &last) == n - 1u);
    return 0;
}

static int by_itself(void) {
    UiTextArea a = { 0 };
    bool changed;
    head(0u, UI_TEXT_AREA_ALL, 12u, 1u, 3u, 0u); add("ab\ncd\r\ne\xC3\xA4\nz");
    CHECK(ui_text_area_take(&a, msg, msg_len, &changed) && changed && a.units == 11u && a.sel_from == 1u && a.sel_to == 3u);
    CHECK(lines_hold(&a) == 0);
    UiTextSpan s;
    CHECK(ui_text_line(&a, UINT32_MAX, 6u, &s) == 1u && s.from == 3u && s.units == 4u);
    // "cd" and "eä" are in view, the second set in two rows.
    head(12u, 0u, 0u, 4u, 4u, 3u);
    put_u32(3u); put_u32(4u); put_f32(100.0f); put_f32(20.0f); for (int i = 0; i < 5; i++) put_f32(10.0f + 5.0f * (float)i);
    put_u32(7u); put_u32(1u); put_f32(120.0f); put_f32(20.0f); put_f32(10.0f); put_f32(18.0f);
    put_u32(8u); put_u32(2u); put_f32(140.0f); put_f32(20.0f); put_f32(10.0f); put_f32(19.0f); put_f32(19.0f);
    CHECK(ui_text_area_take(&a, msg, msg_len, &changed) && !changed && lines_hold(&a) == 0);
    CHECK(ui_text_line(&a, UINT32_MAX, 8u, &s) == 3u && s.from == 8u && s.units == 2u);
    CHECK(ui_text_line(&a, UINT32_MAX, 10u, &s) == 4u && s.from == 10u && s.units == 1u);
    float r[4];
    CHECK(ui_text_rect(&a, (UiTextSpan){ 4u, 1u }, r) && r[0] == 15.0f && r[1] == 100.0f && r[2] == 5.0f && r[3] == 20.0f);
    CHECK(ui_text_rect(&a, (UiTextSpan){ 4u, 5u }, r) && r[0] == 10.0f && r[1] == 100.0f && r[2] == 20.0f && r[3] == 60.0f);
    CHECK(ui_text_rect(&a, (UiTextSpan){ 8u, 0u }, r) && r[0] == 10.0f && r[1] == 140.0f && r[2] == 0.0f);
    CHECK(!ui_text_rect(&a, (UiTextSpan){ 0u, 2u }, r));
    CHECK(ui_text_at_point(&a, 12.0f, 145.0f, &s) && s.from == 8u && s.units == 1u && !ui_text_at_point(&a, 12.0f, 99.0f, &s));
    CHECK(ui_text_seen(&a).from == 3u && ui_text_seen(&a).units == 7u);
    // Refused whole: past the end, cut short, more rows than there are bytes.
    head(13u, 0u, 0u, 0u, 0u, 0u); CHECK(!ui_text_area_take(&a, msg, msg_len, &changed));
    head(10u, 5u, 0u, 0u, 0u, 0u); CHECK(!ui_text_area_take(&a, msg, msg_len, &changed));
    head(0u, 0u, 9u, 0u, 0u, 0u); CHECK(!ui_text_area_take(&a, msg, msg_len, &changed));
    head(0u, 0u, 0u, 0u, 0u, UINT32_MAX); put_u32(0u); put_u32(UINT32_MAX); put_u32(0u); put_u32(0u); CHECK(!ui_text_area_take(&a, msg, msg_len, &changed));
    head(0u, 0u, 0u, 0u, 0u, 0u); CHECK(!ui_text_area_take(&a, msg, msg_len - 1u, &changed) && a.len == 12u && a.row_count == 3u);
    // Edits at random against a plain copy.
    static const char *bits[] = { "a", "\n", "\r\n", "\xC3\xA4", "\xF0\x9F\x94\x8B", "word ", "\xE2\x80\xA8", "" };
    static char plain[1u << 16];
    size_t len = 0u;
    uint64_t x = 88172645463325252uLL;
    ui_text_area_clear(&a);
    for (int round = 0; round < 3000; round++) {
        const char *in = bits[rnd(&x, 8u)];
        size_t n = strlen(in), at = rnd(&x, (uint32_t)len + 1u), gone = rnd(&x, 3u) ? 0u : rnd(&x, (uint32_t)(len - at) + 1u);
        while (at > 0u && at < len && ((uint8_t)plain[at] & 0xC0u) == 0x80u) { at--; gone = 0u; }
        while (at + gone < len && ((uint8_t)plain[at + gone] & 0xC0u) == 0x80u) gone++;
        if (gone > 40u) gone = 0u;
        head((uint32_t)at, (uint32_t)gone, (uint32_t)n, 0u, 0u, 0u); add(in);
        uint8_t *exact = malloc(msg_len); // So that a read past its end is seen.
        CHECK(exact);
        memcpy(exact, msg, msg_len);
        bool ok = ui_text_area_take(&a, exact, msg_len, &changed);
        free(exact);
        CHECK(ok && changed == (n > 0u || gone > 0u));
        memmove(plain + at + n, plain + at + gone, len - at - gone);
        memcpy(plain + at, in, n);
        len = len + n - gone;
        CHECK(a.len == len && memcmp(a.bytes, plain, len) == 0 && a.units == ui_text_units((const uint8_t *)plain, len));
        if (round % 50 == 0 && lines_hold(&a)) return 1;
    }
    CHECK(len > 500u);
    ui_text_area_clear(&a);
    return 0;
}

// The file: u32 length and message, over and over. Prints the text at the end, or says which was refused.
static int over(const char *path) {
    FILE *f = fopen(path, "rb");
    CHECK(f);
    UiTextArea a = { 0 };
    uint8_t n4[4];
    uint32_t count = 0u;
    while (fread(n4, 1u, 4u, f) == 4u) {
        uint32_t n = ui_text_u32(n4);
        uint8_t *m = malloc(n ? n : 1u);
        bool changed;
        CHECK(m && fread(m, 1u, n, f) == n);
        if (!ui_text_area_take(&a, m, n, &changed)) { printf("refused %u", count); return 0; }
        free(m);
        CHECK(a.units > 400u || lines_hold(&a) == 0);
        count++;
    }
    fclose(f);
    float r[4] = { -1.0f, -1.0f, -1.0f, -1.0f };
    UiTextSpan line, sel = { a.sel_from, a.sel_to - a.sel_from };
    (void)ui_text_rect(&a, sel, r);
    (void)ui_text_line(&a, UINT32_MAX, a.sel_to, &line);
    printf("%u %u %u %u %.2f %.2f %.2f %.2f %u %u\n", count, a.units, a.sel_from, a.sel_to, (double)r[0], (double)r[1], (double)r[2], (double)r[3], line.from, line.units);
    fwrite(a.bytes, 1u, a.len, stdout);
    ui_text_area_clear(&a);
    return 0;
}

int main(int argc, char **argv) { return argc > 1 ? over(argv[1]) : by_itself(); }
