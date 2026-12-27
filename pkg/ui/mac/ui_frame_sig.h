// What a frame says, as one number, for a host that does not hand over the picture it already shows.
// Plain C, so that Linux tests it with real frames (frame_same_test.c).
#pragma once
#include "../ui_host_abi.h"
#include "ui_types.h"
#include "../ui_frame_same.h"

static inline uint64_t ui_sig_least(uint64_t a, uint64_t b) { return a < b ? a : b; }

static inline bool frame_has_secret(const TextRun *runs, uint32_t run_count) {
    for (uint32_t i = 0; runs && i < run_count; i++) if ((runs[i].align & 3u) == UI_RUN_SECRET) return true;
    return false;
}

// Stands for all a frame says but the text of a secret, which must not be worked into a number that
// stays: whether that is the same Blood tells (UI_METAL_FRAME_SECRETS_SAME). 0 when it does not say
// all: a texture bound from outside is drawn to there.
static inline uint64_t ui_frame_sig(
    const QuadInst *quads, uint32_t quad_count, const TriInst *tris, uint32_t tri_count,
    const IconRun *icons, uint32_t icon_count, const TextRun *runs, uint32_t run_count,
    const uint8_t *text_bytes, uint64_t text_len, const StrokeInst *strokes, uint32_t stroke_count,
    const ImageInst *images, uint32_t image_count, const ClipRect *clips, uint32_t clip_count, float sidebar_w_pt
) {
    for (uint32_t i = 0; images && i < image_count; i++) if ((images[i].image & UI_IMAGE_EXTERNAL) != 0u) return 0u;
    uint64_t h = ui_sig_mix(1u, &sidebar_w_pt, sizeof sidebar_w_pt);
    h = ui_sig_mix(h, quads, quads ? quad_count * sizeof(QuadInst) : 0u);
    h = ui_sig_mix(h, tris, tris ? tri_count * sizeof(TriInst) : 0u);
    // The bytes that are drawn, and not where they lie: among them are texts for a screen reader alone,
    // the seconds left for one, which change while the picture does not.
    for (uint32_t i = 0; runs && i < run_count; i++) {
        TextRun r = runs[i];
        r.byte_off = 0u;
        h = ui_sig_mix(h, &r, sizeof r);
        if (!text_bytes || (r.align & 3u) == UI_RUN_SECRET || runs[i].byte_off > text_len) continue;
        h = ui_sig_mix(h, text_bytes + runs[i].byte_off, (size_t)ui_sig_least(r.byte_len, text_len - runs[i].byte_off));
    }
    for (uint32_t i = 0; icons && i < icon_count; i++) {
        IconRun r = icons[i];
        r.byte_off = 0u;
        h = ui_sig_mix(h, &r, sizeof r);
        if (!text_bytes || icons[i].byte_off > text_len) continue;
        h = ui_sig_mix(h, text_bytes + icons[i].byte_off, (size_t)ui_sig_least(r.byte_len, text_len - icons[i].byte_off));
    }
    h = ui_sig_mix(h, strokes, strokes ? stroke_count * sizeof(StrokeInst) : 0u);
    h = ui_sig_mix(h, images, images ? image_count * sizeof(ImageInst) : 0u);
    h = ui_sig_mix(h, clips, clips ? clip_count * sizeof(ClipRect) : 0u);
    return h ? h : 1u;
}

// Before a frame is compared with the one on the display, whose number `shown_sig` is. That number says
// nothing of a secret's text, so a frame with another secret would look the same: then nothing is like
// it until it, or a later one, has been handed over.
static inline void ui_shown_secrets(uint64_t *shown_sig, bool has_secret, bool told_same) {
    if (has_secret && !told_same) *shown_sig = 0u;
}
