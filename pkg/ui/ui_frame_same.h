// Whether a frame would show just what the last one shows. Handing it over all the same costs the
// GPU a pass and the window server a new picture of the whole window. The answer is about the data
// alone: the renderer adds what may have changed behind it (an image, a face, a late glyph).
#pragma once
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
