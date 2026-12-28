// Which of eight stroke weights a run's glyphs are rastered with, as AppKit weighs them.
//
// AppKit draws text with font smoothing on: CoreGraphics then thickens every stroke, and the more so
// the lighter the ink. It is not a matter of blending: a glyph so drawn covers pixels that the plain
// raster leaves empty. The thickness follows the ink's own colour, without its alpha, and AppKit's
// quiet text is black or white with an alpha.
#ifndef UI_GLYPH_WEIGHT_H
#define UI_GLYPH_WEIGHT_H

#include <stdbool.h>
#include <stdint.h>

#define UI_GLYPH_WEIGHTS 8u
// The most a channel of an ink may differ from another for it to count as a gray.
#define UI_GLYPH_GRAY_SPREAD 40u

// `pol`: 1 the ink is on a lighter ground, 2 on a darker one, 0 not known (glyph_fs). A gray counts
// as the black or white it stands for, a colour by its own light. A fade changes only the alpha, so
// it never asks for a glyph a second time.
static inline uint32_t ui_ink_weight(const uint8_t rgba[4], uint32_t pol) {
    uint32_t r = rgba[0], g = rgba[1], b = rgba[2];
    uint32_t hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    uint32_t lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    uint32_t light = (r * 54u + g * 183u + b * 19u + 128u) >> 8u;
    if (hi - lo <= UI_GLYPH_GRAY_SPREAD) {
        bool on_light = pol == 1u || (pol != 2u && light < 128u);
        return on_light ? 0u : UI_GLYPH_WEIGHTS - 1u;
    }
    return (light * (UI_GLYPH_WEIGHTS - 1u) + 127u) / 255u;
}

// The gray to fill with, 0..1: CoreGraphics takes the thickness from it.
static inline double ui_weight_gray(uint32_t weight) {
    return (double)weight / (double)(UI_GLYPH_WEIGHTS - 1u);
}

#endif
