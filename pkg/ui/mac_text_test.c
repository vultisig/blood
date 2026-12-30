// Judges what the Mac host decides about a run before CoreText draws it: the stroke weight of an ink
// (mac/glyph_weight.h), what is rastered ahead (mac/glyph_ahead.h) and the pitch of its lines (ui_clips.h). Driven by mac_text_tests.blood.
#include <stdio.h>
#include "mac/glyph_ahead.h"
#include "mac/glyph_weight.h"
#include "ui_clips.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "mac_text_test: line %d\n", __LINE__); return 1; } } while (0)

static uint32_t weight(uint8_t r, uint8_t g, uint8_t b, uint8_t a, uint32_t pol) {
    const uint8_t rgba[4] = { r, g, b, a };
    return ui_ink_weight(rgba, pol);
}

static int weight_checks(void) {
    // Black and white, and the grays that stand for them with an alpha over a light and a dark ground.
    CHECK(weight(0, 0, 0, 255, 1) == 0 && weight(255, 255, 255, 255, 2) == 7);
    CHECK(weight(0x79, 0x6E, 0x6E, 255, 1) == 0 && weight(0x9A, 0x9A, 0x9B, 255, 2) == 7);
    CHECK(weight(0x79, 0x6E, 0x6E, 255, 2) == 7 && weight(0x9A, 0x9A, 0x9B, 255, 1) == 0);
    CHECK(weight(20, 20, 20, 255, 0) == 0 && weight(230, 230, 230, 255, 0) == 7);
    // A colour goes by its own light, whatever it is on, and never past the ends.
    CHECK(weight(155, 66, 42, 255, 1) == 2 && weight(233, 126, 97, 255, 2) == 4);
    CHECK(weight(0, 0, 120, 255, 2) == 0 && weight(255, 255, 120, 255, 1) == 7);
    // A fade is no reason to raster again.
    for (uint32_t a = 0; a < 256; a++) CHECK(weight(233, 126, 97, (uint8_t)a, 2) == 4 && weight(121, 110, 110, (uint8_t)a, 1) == 0);
    for (uint32_t c = 0; c < 256u * 256u * 256u; c += 251u) {
        for (uint32_t pol = 0; pol < 3; pol++) CHECK(weight((uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16), 255, pol) < UI_GLYPH_WEIGHTS);
    }
    CHECK(ui_weight_gray(0) == 0.0 && ui_weight_gray(UI_GLYPH_WEIGHTS - 1u) == 1.0);
    return 0;
}

static TextRun run(float h, uint32_t lane1, uint8_t align) {
    TextRun t;
    memset(&t, 0, sizeof t);
    t.rect = (blood_f32x4){ 10, 20, 300, h };
    t.align = align;
    memcpy((uint8_t *)&t.clip + sizeof(uint32_t), &lane1, sizeof lane1);
    return t;
}

static int pitch_checks(void) {
    const uint8_t styled = UI_RUN_BANDED | UI_RUN_CLIP_INDEX;
    // 14 pt, no trimming, tracking and a band beside it.
    TextRun t = run(42.0f, 0x80000000u | (224u << 19) | (0x7FFu << 8) | 255u, styled);
    CHECK(ui_run_pitch(&t) == 14.0f && ui_run_band(&t) == 255u);
    // The lane is a clip's side where the run is not a styled one.
    t.align = UI_RUN_CLIP_INDEX;
    CHECK(ui_run_pitch(&t) == 0.0f);
    t = run(42.0f, 7u, styled);
    CHECK(ui_run_pitch(&t) == 0.0f);
    // Lines further apart than the face's own fit in the box as it is, and so does a run without a pitch.
    CHECK(ui_run_frame_height(&t, 14.0f, 13.1f) == 42.0f && ui_run_frame_height(&t, 0.0f, 13.1f) == 42.0f);
    // Closer ones need the room of as many of the face's own lines, or the last would be left out.
    for (uint32_t n = 1; n < 200; n++) {
        t = run((float)n * 12.0f, 0u, styled);
        float h = ui_run_frame_height(&t, 12.0f, 15.5f);
        CHECK(h >= (float)n * 15.5f && h < (float)(n + 1u) * 15.5f);
    }
    return 0;
}

static int ahead_checks(void) {
    // What goes in comes out, at every quarter, and nothing else does.
    UiAheadSet *s = (UiAheadSet *)calloc(1, sizeof(UiAheadSet));
    CHECK(s);
    uint8_t px[40 * 40];
    const uint32_t chars = (uint32_t)sizeof(UI_AHEAD_CHARS) - 1u;
    for (uint32_t i = 0; i < chars; i++) {
        CHECK(strchr(UI_AHEAD_CHARS, UI_AHEAD_CHARS[i]) == UI_AHEAD_CHARS + i); // each once
        for (uint8_t bin = 0; bin < 4; bin++) {
            for (size_t k = 0; k < sizeof px; k++) px[k] = (uint8_t)(i * 31u + bin * 7u + k);
            UiAheadGlyph g = { .glyph = (uint16_t)(1000u + i * 3u), .bin = bin, .w = (uint16_t)(5u + i % 30u), .h = (uint16_t)(6u + i % 33u), .px0 = (int16_t)-bin, .py1 = 17 };
            CHECK(ui_ahead_put(s, g, px, 40) && !ui_ahead_put(s, g, px, 40));
        }
    }
    CHECK(s->count == chars * 4u && !ui_ahead_get(s, 999u, 0u) && !ui_ahead_get(s, 1001u, 3u));
    for (uint32_t i = 0; i < chars; i++) for (uint8_t bin = 0; bin < 4; bin++) {
        const UiAheadGlyph *g = ui_ahead_get(s, (uint16_t)(1000u + i * 3u), bin);
        CHECK(g && g->w == 5u + i % 30u && g->h == 6u + i % 33u && g->px0 == -(int)bin && g->py1 == 17);
        for (uint32_t y = 0; y < g->h; y++) for (uint32_t x = 0; x < g->w; x++)
            CHECK(s->bytes[g->off + y * g->w + x] == (uint8_t)(i * 31u + bin * 7u + y * 40u + x));
    }
    ui_ahead_free(s);

    // Asked for once each: what was drawn first, then the faces in the weights known from others.
    UiAheadPlan p = { 0 };
    uint32_t f = 0, w = 0;
    ui_ahead_note(&p, 0u, 3u);
    CHECK(!p.fresh);
    ui_ahead_note(&p, 5u, 0u); ui_ahead_note(&p, 6u, 0u); ui_ahead_note(&p, 6u, 4u); ui_ahead_note(&p, 6u, 4u);
    CHECK(p.fresh);
    CHECK(ui_ahead_next(&p, &f, &w) && f == 5u && w == 0u);
    CHECK(ui_ahead_next(&p, &f, &w) && f == 6u && w == 0u);
    CHECK(ui_ahead_next(&p, &f, &w) && f == 6u && w == 4u);
    CHECK(ui_ahead_next(&p, &f, &w) && f == 5u && w == 4u);
    CHECK(!ui_ahead_next(&p, &f, &w) && !p.fresh);
    ui_ahead_note(&p, 5u, 0u);
    CHECK(!p.fresh && !ui_ahead_next(&p, &f, &w));
    // A colour that fades through every weight in many sizes does not fill the memory.
    for (uint32_t i = 0; i < 400u; i++) ui_ahead_note(&p, 100u + i % 40u, i % UI_GLYPH_WEIGHTS);
    uint32_t n = 4;
    while (ui_ahead_next(&p, &f, &w)) n++;
    CHECK(n == UI_AHEAD_SETS && p.fonts == UI_AHEAD_FONTS);
    return 0;
}

int main(void) { return ahead_checks() || weight_checks() || pitch_checks(); }
