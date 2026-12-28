// Glyphs rastered before a frame needs them.
//
// The first frame of a page rasters every letter it has not shown before: each quarter of a pixel and
// each stroke weight is a glyph of its own. So once the window is quiet, another thread rasters the
// letters and digits of the faces and weights in use, and a frame that misses one in the atlas finds its
// pixels here. This header has what is kept and what is asked for; the thread is in metal_mac.m. What is
// rastered is one fixed list of characters, never what a run says.
#ifndef UI_GLYPH_AHEAD_H
#define UI_GLYPH_AHEAD_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "glyph_weight.h"

#define UI_AHEAD_SETS  24u // Together at most about 2 MB at 13 pt and 2x.
#define UI_AHEAD_FONTS 16u
#define UI_AHEAD_FONT_WEIGHTS 4u
#define UI_AHEAD_MAX_PX 64.0f
#define UI_AHEAD_SLOTS 512u // Of a set. Twice what it holds, give or take: every letter four times.

static const char UI_AHEAD_CHARS[] =
    "etaoinsrhldcumfpgwybvkxjqzSCAPTMBDEFGHILNORUVWKYJXQZ0123456789.,-:/@'()&+?!";

typedef struct { uint32_t off; uint16_t glyph, w, h; int16_t px0, py1; uint8_t bin; bool used; } UiAheadGlyph;
typedef struct {
    uint32_t font_id, weight, count;
    uint8_t *bytes;
    size_t len, cap;
    UiAheadGlyph slots[UI_AHEAD_SLOTS];
} UiAheadSet;

static inline uint32_t ui_ahead_slot(uint16_t glyph, uint8_t bin) {
    return ((((uint32_t)glyph << 2u) | (bin & 3u)) * 2654435761u) >> 23u;
}

static inline const UiAheadGlyph *ui_ahead_get(const UiAheadSet *s, uint16_t glyph, uint8_t bin) {
    for (uint32_t i = 0, at = ui_ahead_slot(glyph, bin); i < UI_AHEAD_SLOTS; i++, at = (at + 1u) % UI_AHEAD_SLOTS) {
        const UiAheadGlyph *g = &s->slots[at];
        if (!g->used) return NULL;
        if (g->glyph == glyph && g->bin == (bin & 3u)) return g;
    }
    return NULL;
}

// Copies `g.w` by `g.h` pixels of `stride` in. False: no room, or no memory; the set stays as it was.
static inline bool ui_ahead_put(UiAheadSet *s, UiAheadGlyph g, const uint8_t *px, size_t stride) {
    size_t need = (size_t)g.w * g.h;
    if (s->count >= UI_AHEAD_SLOTS * 3u / 4u || ui_ahead_get(s, g.glyph, g.bin)) return false;
    if (need > s->cap - s->len) {
        size_t cap = s->cap ? s->cap : 32768u;
        while (cap - s->len < need) cap *= 2u;
        uint8_t *grown = (uint8_t *)realloc(s->bytes, cap);
        if (!grown) return false;
        s->bytes = grown;
        s->cap = cap;
    }
    for (uint32_t y = 0; y < g.h; y++) memcpy(s->bytes + s->len + (size_t)y * g.w, px + (size_t)y * stride, g.w);
    g.off = (uint32_t)s->len;
    g.bin &= 3u;
    g.used = true;
    s->len += need;
    uint32_t at = ui_ahead_slot(g.glyph, g.bin);
    while (s->slots[at].used) at = (at + 1u) % UI_AHEAD_SLOTS;
    s->slots[at] = g;
    s->count++;
    return true;
}

static inline void ui_ahead_free(UiAheadSet *s) {
    if (!s) return;
    free(s->bytes);
    free(s);
}

// Which face has been drawn in which weights, and which of them are asked for already.
typedef struct {
    uint32_t font_id[UI_AHEAD_FONTS];
    uint8_t seen[UI_AHEAD_FONTS], asked[UI_AHEAD_FONTS];
    uint32_t fonts, sets, last_font, last_weight;
    uint8_t weights; // seen with any face
    bool fresh;
} UiAheadPlan;

_Static_assert(UI_GLYPH_WEIGHTS <= 8u, "a weight is a bit of UiAheadPlan's masks");

static inline void ui_ahead_note(UiAheadPlan *p, uint32_t font_id, uint32_t weight) {
    if (font_id == p->last_font && weight == p->last_weight) return;
    p->last_font = font_id;
    p->last_weight = weight;
    if (font_id == 0u) return;
    uint32_t i = 0;
    while (i < p->fonts && p->font_id[i] != font_id) i++;
    if (i == UI_AHEAD_FONTS) return;
    if (i == p->fonts) { p->fonts++; p->font_id[i] = font_id; p->seen[i] = p->asked[i] = 0u; }
    uint8_t bit = (uint8_t)(1u << weight);
    if (p->seen[i] & bit) return;
    p->seen[i] |= bit;
    p->weights |= bit;
    p->fresh = true;
}

// The next face and weight to raster: first what has been drawn, then the faces known in the weights
// known from others, as the red word of the next page is likely in this page's face.
static inline bool ui_ahead_next(UiAheadPlan *p, uint32_t *font_id, uint32_t *weight) {
    for (uint32_t pass = 0; pass < 2u && p->sets < UI_AHEAD_SETS; pass++) {
        for (uint32_t i = 0; i < p->fonts; i++) {
            uint32_t want = (uint32_t)(pass == 0u ? p->seen[i] : p->weights) & ~(uint32_t)p->asked[i], has = 0u;
            for (uint32_t w = 0; w < UI_GLYPH_WEIGHTS; w++) has += (p->asked[i] >> w) & 1u;
            if (want == 0u || has >= UI_AHEAD_FONT_WEIGHTS) continue;
            uint32_t w = 0;
            while (!((want >> w) & 1u)) w++;
            p->asked[i] |= (uint8_t)(1u << w);
            p->sets++;
            *font_id = p->font_id[i];
            *weight = w;
            return true;
        }
    }
    p->fresh = false;
    return false;
}

#endif
