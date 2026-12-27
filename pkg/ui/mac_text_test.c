// Judges what the Mac host decides about a run before CoreText draws it: the stroke weight of an ink
// (mac/glyph_weight.h) and the pitch of its lines (ui_clips.h). Driven by mac_text_tests.blood.
#include <stdio.h>
#include "mac/glyph_weight.h"
#include "ui_clips.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "mac_text_test: line %d\n", __LINE__); return 1; } } while (0)

static uint32_t weight(uint8_t r, uint8_t g, uint8_t b, uint8_t a, uint32_t pol) {
    const uint8_t rgba[4] = { r, g, b, a };
    return ui_ink_weight(rgba, pol);
}

static int weight_checks(void) {
    // Black and white, and the grays that stand for them with an alpha over a light and a dark ground.
    CHECK(weight(0, 0, 0, 255, 1) == 0 && weight(255, 255, 255, 255, 2) == 3);
    CHECK(weight(0x79, 0x6E, 0x6E, 255, 1) == 0 && weight(0x9A, 0x9A, 0x9B, 255, 2) == 3);
    CHECK(weight(0x79, 0x6E, 0x6E, 255, 2) == 3 && weight(0x9A, 0x9A, 0x9B, 255, 1) == 0);
    CHECK(weight(20, 20, 20, 255, 0) == 0 && weight(230, 230, 230, 255, 0) == 3);
    // A colour goes by its own light, whatever it is on, and never past the ends.
    CHECK(weight(155, 66, 42, 255, 1) == 1 && weight(233, 126, 97, 255, 2) == 2);
    CHECK(weight(0, 0, 120, 255, 2) == 0 && weight(255, 255, 120, 255, 1) == 3);
    // A fade is no reason to raster again.
    for (uint32_t a = 0; a < 256; a++) CHECK(weight(233, 126, 97, (uint8_t)a, 2) == 2 && weight(121, 110, 110, (uint8_t)a, 1) == 0);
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

int main(void) { return weight_checks() || pitch_checks(); }
