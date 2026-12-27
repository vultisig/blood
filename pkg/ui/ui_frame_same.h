// Whether a frame would show just what the last one shows. Handing it over all the same costs the
// GPU a pass and the window server a new picture of the whole window. The answer is about the data
// alone: the renderer adds what may have changed behind it (an image, a face, a late glyph).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// In place of the time a frame was shown (UI_SYS_FRAME_TIMES): it was not handed over, as it would
// have shown what was there. ui.FRAME_UNCHANGED.
#define UI_FRAME_UNCHANGED (UINT64_MAX - 1u)

static inline uint64_t ui_sig_mix(uint64_t h, const void *data, size_t len) {
    const uint8_t *p = data;
    uint64_t w = len;
    h = (h ^ w) * 0x9E3779B97F4A7C15uLL;
    for (; len >= 8u; p += 8u, len -= 8u) {
        memcpy(&w, p, 8u);
        h = (h ^ w) * 0x9E3779B97F4A7C15uLL;
        h ^= h >> 32;
    }
    w = 0u;
    if (len) memcpy(&w, p, len);
    h = (h ^ w) * 0xD6E8FEB86659FD93uLL;
    return h ^ (h >> 29);
}

// When such a frame is not handed over. After some 60 ms without a new picture the display takes its
// time: the first one comes when it should, but the second a refresh late (measured). A pause in the
// midst of motion is short, so for a while after it the same picture is handed over again and the
// display keeps its pace. What changes now and then, as text that is typed, does not count as motion.
#define UI_HOLD_RUN     8u   // pictures that change in a row make a motion
#define UI_HOLD_CLOSE_S 0.03 // no longer than this between two of them
#define UI_HOLD_AWAKE_S 0.8  // how long after it, and after the frames began

typedef struct {
    double  last_s;    // the last frame, held back or not
    double  changed_s; // the last one that changed
    double  until_s;   // none is held back before
    uint8_t run;
} UiFrameHold;

// A frame came at `now_s`, `same` as the one before. True when it should not be handed over.
static inline bool ui_frame_hold(UiFrameHold *h, bool same, double now_s) {
    // An app that asks for a frame now and then with nothing new begins no motion.
    if (!same && (h->last_s == 0.0 || now_s - h->last_s > 0.1)) h->until_s = now_s + UI_HOLD_AWAKE_S;
    h->last_s = now_s;
    if (same) return now_s >= h->until_s;
    h->run = now_s - h->changed_s > UI_HOLD_CLOSE_S ? 1u : h->run < UI_HOLD_RUN ? (uint8_t)(h->run + 1u) : h->run;
    h->changed_s = now_s;
    if (h->run >= UI_HOLD_RUN) h->until_s = now_s + UI_HOLD_AWAKE_S;
    return false;
}
