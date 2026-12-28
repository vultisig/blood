// The text of an editor of many lines as a screen reader may ask for it: all of it, by lines, and
// where on the screen a part of it is. The toolkit sends the piece that changed and the rows in view
// (UI_SYS_TEXT_AREA), or the 8 bytes of the node alone: the text goes. Plain C and no Apple header, so that Linux tests run it
// (pkg/ui/rich_a11y_tests.blood); mac/a11y_mac.m makes the objects.
//
// Places count in UTF-16 units. A line is a row where rows are known, and elsewhere what stands
// between two line breaks: the lines have no gaps and do not overlap.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define UI_TEXT_AREA_ALL  UINT32_MAX // in place of a number of bytes: the whole text goes
#define UI_TEXT_AREA_HEAD 32u

typedef struct UiTextRow { uint32_t from, units, first; float y, h; } UiTextRow;

typedef struct UiTextArea {
    struct UiTextArea *next;
    uint64_t   id;
    uint8_t   *bytes;
    size_t     len, cap;
    uint32_t   units;
    uint32_t   sel_from, sel_to;
    UiTextRow *rows;
    uint32_t   row_count;
    float     *xs;  // the left edge of each unit of each row, and the right one of its last
} UiTextArea;

typedef struct UiTextSpan { uint32_t from, units; } UiTextSpan;

static inline void ui_text_wipe(void *p, size_t n) {
    volatile uint8_t *b = (volatile uint8_t *)p;
    for (size_t i = 0u; b && i < n; i++) b[i] = 0u;
}

// Overwrites what the area holds. It stays usable, and empty.
static inline void ui_text_area_clear(UiTextArea *a) {
    ui_text_wipe(a->bytes, a->cap);
    free(a->bytes); free(a->rows); free(a->xs);
    a->bytes = NULL; a->rows = NULL; a->xs = NULL;
    a->len = a->cap = 0u;
    a->units = a->sel_from = a->sel_to = a->row_count = 0u;
}

static inline uint32_t ui_text_u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint64_t ui_text_id(const uint8_t *p) { return (uint64_t)ui_text_u32(p) | (uint64_t)ui_text_u32(p + 4) << 32; }
static inline float ui_text_f32(const uint8_t *p) { uint32_t u = ui_text_u32(p); float f; memcpy(&f, &u, sizeof f); return isfinite(f) ? f : 0.0f; }

static inline uint32_t ui_text_units(const uint8_t *b, size_t n) {
    uint32_t u = 0u;
    for (size_t i = 0u; i < n; i++) if ((b[i] & 0xC0u) != 0x80u) u += b[i] >= 0xF0u ? 2u : 1u;
    return u;
}

// The byte at which unit `unit` begins; within a character, that character's.
static inline size_t ui_text_byte(const UiTextArea *a, uint32_t unit) {
    size_t p = 0u;
    uint32_t u = 0u;
    while (p < a->len) {
        uint8_t c = a->bytes[p];
        uint32_t w = c >= 0xF0u ? 2u : 1u;
        if (u + w > unit) return p;
        u += w;
        p += c < 0x80u ? 1u : c < 0xE0u ? 2u : c < 0xF0u ? 3u : 4u;
    }
    return a->len;
}

// Takes one message. False: it is not whole or does not fit the text, and nothing has changed.
static inline bool ui_text_area_take(UiTextArea *a, const uint8_t *msg, size_t len, bool *changed) {
    *changed = false;
    if (!msg || len < UI_TEXT_AREA_HEAD) return false;
    uint32_t at = ui_text_u32(msg + 8), gone = ui_text_u32(msg + 12), added = ui_text_u32(msg + 16), count = ui_text_u32(msg + 28);
    if (gone == UI_TEXT_AREA_ALL) { if (at != 0u) return false; gone = (uint32_t)a->len; }
    if (at > a->len || gone > a->len - at || added > len - UI_TEXT_AREA_HEAD) return false;
    size_t p = UI_TEXT_AREA_HEAD, end = len - added, cells = 0u;
    for (uint32_t i = 0u; i < count; i++) {
        if (end - p < 16u) return false;
        uint32_t units = ui_text_u32(msg + p + 4);
        p += 16u;
        if (units >= (end - p) / 4u) return false;
        p += ((size_t)units + 1u) * 4u;
        cells += (size_t)units + 1u;
    }
    if (p != end) return false;
    size_t next = a->len - gone + added;
    uint8_t *bytes = a->bytes;
    size_t cap = a->cap;
    if (next > cap) {
        cap = next + next / 8u + 256u;
        bytes = malloc(cap);
        if (!bytes) return false;
    }
    UiTextRow *rows = count ? malloc((size_t)count * sizeof *rows) : NULL;
    float *xs = cells ? malloc(cells * sizeof *xs) : NULL;
    if ((count && !rows) || (cells && !xs)) { if (bytes != a->bytes) free(bytes); free(rows); free(xs); return false; }
    if (gone > 0u || added > 0u) {
        *changed = true;
        size_t tail = a->len - at - gone;
        if (bytes != a->bytes) {
            if (at) memcpy(bytes, a->bytes, at);
            if (tail) memcpy(bytes + at + added, a->bytes + at + gone, tail);
            ui_text_wipe(a->bytes, a->cap);
            free(a->bytes);
        } else if (tail) memmove(bytes + at + added, bytes + at + gone, tail);
        if (added) memcpy(bytes + at, msg + end, added);
        if (bytes == a->bytes && next < a->len) ui_text_wipe(bytes + next, a->len - next);
        a->bytes = bytes; a->cap = cap; a->len = next;
        a->units = ui_text_units(bytes, next);
    }
    p = UI_TEXT_AREA_HEAD;
    uint32_t cell = 0u;
    for (uint32_t i = 0u; i < count; i++) {
        rows[i] = (UiTextRow){ .from = ui_text_u32(msg + p), .units = ui_text_u32(msg + p + 4), .first = cell, .y = ui_text_f32(msg + p + 8), .h = ui_text_f32(msg + p + 12) };
        p += 16u;
        for (uint32_t k = 0u; k <= rows[i].units; k++, p += 4u) xs[cell++] = ui_text_f32(msg + p);
    }
    free(a->rows); free(a->xs);
    a->rows = rows; a->xs = xs; a->row_count = count;
    a->sel_from = ui_text_u32(msg + 20); a->sel_to = ui_text_u32(msg + 24);
    if (a->sel_to > a->units) a->sel_to = a->units;
    if (a->sel_from > a->sel_to) a->sel_from = a->sel_to;
    return true;
}

// The length of the line break at byte `p`, or 0.
static inline size_t ui_text_break(const UiTextArea *a, size_t p) {
    const uint8_t *b = a->bytes;
    size_t left = a->len - p;
    if (b[p] == '\n') return 1u;
    if (b[p] == '\r') return left > 1u && b[p + 1u] == '\n' ? 2u : 1u;
    if (b[p] == 0xC2u && left > 1u && b[p + 1u] == 0x85u) return 2u;
    if (b[p] == 0xE2u && left > 2u && b[p + 1u] == 0x80u && (b[p + 2u] == 0xA8u || b[p + 2u] == 0xA9u)) return 3u;
    return 0u;
}

// Walks the lines until line number `want` or the one that has unit `unit` in it, whichever is asked
// (the other UINT32_MAX). Past the end it gives the last line. Returns its number.
static inline uint32_t ui_text_line(const UiTextArea *a, uint32_t want, uint32_t unit, UiTextSpan *out) {
    uint32_t n = 0u, u = 0u, from = 0u, row = 0u;
    size_t p = 0u;
    uint32_t rows_from = a->row_count ? a->rows[0].from : UINT32_MAX;
    for (;;) {
        bool in_rows = row < a->row_count && u == a->rows[row].from;
        uint32_t stop = in_rows ? u + a->rows[row].units : UINT32_MAX;
        bool ended = false;
        from = u;
        while (p < a->len) {
            if (in_rows ? u >= stop : u == rows_from && u > from) { ended = true; break; }
            size_t b = ui_text_break(a, p);
            size_t step = b ? b : a->bytes[p] < 0x80u ? 1u : a->bytes[p] < 0xE0u ? 2u : a->bytes[p] < 0xF0u ? 3u : 4u;
            u += ui_text_units(a->bytes + p, step);
            p += step;
            if (b && (!in_rows || u >= stop)) { ended = true; break; }
        }
        if (in_rows) row++;
        *out = (UiTextSpan){ from, u - from };
        // The caret behind the last line break stands in a line of its own.
        if (n == want || (unit != UINT32_MAX && unit < u) || !ended) return n;
        n++;
    }
}

static inline float ui_text_x(const UiTextArea *a, const UiTextRow *r, uint32_t unit) { return a->xs[r->first + (unit - r->from)]; }

// Around what of the span is in view, in the window's points. False: nothing is.
static inline bool ui_text_rect(const UiTextArea *a, UiTextSpan s, float out[4]) {
    bool any = false;
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    uint32_t end = s.units > UINT32_MAX - s.from ? UINT32_MAX : s.from + s.units;
    for (uint32_t i = 0u; i < a->row_count; i++) {
        const UiTextRow *r = &a->rows[i];
        uint32_t lo = s.from > r->from ? s.from : r->from, hi = end < r->from + r->units ? end : r->from + r->units;
        // An empty span is where the caret would be, and stands in one row.
        if (s.units == 0u ? s.from < r->from || s.from > r->from + r->units || (s.from == r->from + r->units && i + 1u < a->row_count) : hi <= lo) continue;
        float l = ui_text_x(a, r, lo), g = l;
        for (uint32_t u = lo; u <= hi && u <= r->from + r->units; u++) {
            float x = ui_text_x(a, r, u);
            if (x < l) l = x;
            if (x > g) g = x;
        }
        if (!any || l < x0) x0 = l;
        if (!any || r->y < y0) y0 = r->y;
        if (!any || g > x1) x1 = g;
        if (!any || r->y + r->h > y1) y1 = r->y + r->h;
        any = true;
        if (s.units == 0u) break;
    }
    if (any) { out[0] = x0; out[1] = y0; out[2] = x1 - x0; out[3] = y1 - y0; }
    return any;
}

// The character at a point of the window. False: none is there.
static inline bool ui_text_at_point(const UiTextArea *a, float x, float y, UiTextSpan *out) {
    for (uint32_t i = 0u; i < a->row_count; i++) {
        const UiTextRow *r = &a->rows[i];
        if (y < r->y || y >= r->y + r->h || r->units == 0u) continue;
        uint32_t best = r->from;
        for (uint32_t u = r->from; u < r->from + r->units; u++) {
            float l = ui_text_x(a, r, u), g = ui_text_x(a, r, u + 1u);
            if (l != g && x >= fminf(l, g) && x < fmaxf(l, g)) { best = u; break; }
            if (l <= x) best = u;
        }
        size_t p = ui_text_byte(a, best);
        *out = (UiTextSpan){ ui_text_units(a->bytes, p), p < a->len && a->bytes[p] >= 0xF0u ? 2u : 1u };
        return true;
    }
    return false;
}

// The bytes of a span, by whole characters.
static inline const uint8_t *ui_text_slice(const UiTextArea *a, UiTextSpan s, size_t *len) {
    size_t from = ui_text_byte(a, s.from), to = s.units > UINT32_MAX - s.from ? a->len : ui_text_byte(a, s.from + s.units);
    *len = to - from;
    return a->bytes ? a->bytes + from : NULL;
}

// The span of the rows in view, or an empty one.
static inline UiTextSpan ui_text_seen(const UiTextArea *a) {
    if (a->row_count == 0u) return (UiTextSpan){ 0u, 0u };
    const UiTextRow *z = &a->rows[a->row_count - 1u];
    return (UiTextSpan){ a->rows[0].from, z->from + z->units - a->rows[0].from };
}
