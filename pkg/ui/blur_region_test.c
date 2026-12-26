// Judges ui_blur_region: a blur that writes only those texels, and poison everywhere else, gives
// the same picture inside the rects as a blur of the whole texture. Driven by blur_region_tests.blood.
#include <stdio.h>
#include <stdlib.h>
#include "ui_clips.h"

#define W 200
#define H 160
static const float WEIGHT[5] = { 0.2270270270f, 0.1945945946f, 0.1216216216f, 0.0540540541f, 0.0162162162f };

// The shader's tap: linear between two texels, clamped at the edge.
static float tap(const float *t, float x, float y) {
    x = fminf(fmaxf(x, 0.0f), W - 1.0f);
    y = fminf(fmaxf(y, 0.0f), H - 1.0f);
    int xi = (int)x, yi = (int)y, xn = xi + 1 < W ? xi + 1 : xi, yn = yi + 1 < H ? yi + 1 : yi;
    float fx = x - (float)xi, fy = y - (float)yi;
    float a = t[yi * W + xi], b = t[yi * W + xn], c = t[yn * W + xi], d = t[yn * W + xn];
    // A tap that needs no neighbour must not read one: 0 * NaN is NaN.
    float top = fx > 0.0f ? a * (1.0f - fx) + b * fx : a;
    float low = fy > 0.0f ? (fx > 0.0f ? c * (1.0f - fx) + d * fx : c) : 0.0f;
    return fy > 0.0f ? top * (1.0f - fy) + low * fy : top;
}

static void blur(const float *src, float *out, const float (*rects)[4], uint32_t n) {
    static float a[W * H], b[W * H];
    for (uint32_t p = 0; p < UI_BLUR_PASSES; p++) {
        const float *from = p == 0u ? src : ((p & 1u) ? a : b);
        float *to = (p & 1u) ? b : a;
        UiTexelRect r = rects ? ui_blur_region(rects, n, p, W, H) : (UiTexelRect){ 0, 0, W, H };
        // A tile that nothing was drawn to holds whatever it held.
        for (int i = 0; i < W * H; i++) to[i] = NAN;
        for (uint32_t y = r.y; y < r.y + r.h; y++) {
            for (uint32_t x = r.x; x < r.x + r.w; x++) {
                float sum = tap(from, (float)x, (float)y) * WEIGHT[0];
                for (int i = 1; i < 5; i++) {
                    float dx = (p & 1u) ? 0.0f : UI_BLUR_STEPS[p] * (float)i, dy = (p & 1u) ? UI_BLUR_STEPS[p] * (float)i : 0.0f;
                    sum += (tap(from, (float)x + dx, (float)y + dy) + tap(from, (float)x - dx, (float)y - dy)) * WEIGHT[i];
                }
                to[y * W + x] = sum;
            }
        }
    }
    memcpy(out, b, sizeof(b));
}

int main(void) {
    static float src[W * H], whole[W * H], part[W * H];
    srand(7);
    for (int i = 0; i < W * H; i++) src[i] = (float)(rand() % 256) / 255.0f;
    blur(src, whole, NULL, 0u);
    // In points, twice the texels: a capsule, one over a corner of the window, and two together.
    static const float cases[4][2][4] = {
        { { 100.0f, 90.0f, 90.0f, 30.0f }, { 0 } },
        { { -20.0f, 290.0f, 80.0f, 60.0f }, { 0 } },
        { { 10.0f, 10.0f, 40.0f, 20.0f }, { 300.0f, 200.0f, 60.5f, 31.0f } },
        { { 0.0f, 0.0f, 400.0f, 320.0f }, { 0 } },
    };
    for (int c = 0; c < 4; c++) {
        blur(src, part, cases[c], 2u);
        for (int k = 0; k < 2; k++) {
            const float *r = cases[c][k];
            if (r[2] <= 0.0f) continue;
            // The rim samples 1.5 texels beyond the rect.
            int x0 = (int)floorf(r[0] / 2.0f - 1.5f), x1 = (int)ceilf((r[0] + r[2]) / 2.0f + 1.5f);
            int y0 = (int)floorf(r[1] / 2.0f - 1.5f), y1 = (int)ceilf((r[1] + r[3]) / 2.0f + 1.5f);
            for (int y = y0 < 0 ? 0 : y0; y < (y1 > H ? H : y1); y++) {
                for (int x = x0 < 0 ? 0 : x0; x < (x1 > W ? W : x1); x++) {
                    if (part[y * W + x] != whole[y * W + x]) { fprintf(stderr, "case %d: differs at %d,%d\n", c, x, y); return 1; }
                }
            }
        }
    }
    // The capsule costs a fraction of the whole, and nothing at all costs nothing.
    unsigned long texels = 0ul;
    for (uint32_t p = 0; p < UI_BLUR_PASSES; p++) {
        UiTexelRect r = ui_blur_region(cases[0], 2u, p, 430u, 330u);
        texels += (unsigned long)r.w * r.h;
    }
    if (texels * 10ul > 430ul * 330ul * UI_BLUR_PASSES) { fprintf(stderr, "a capsule blurs %lu texels\n", texels); return 2; }
    const float none[3][4] = { { 10.0f, 10.0f, 0.0f, 9.0f }, { 5000.0f, 10.0f, 9.0f, 9.0f }, { NAN, 0.0f, 9.0f, 9.0f } };
    if (ui_blur_region(none, 3u, 0u, W, H).w != 0u) return 3;
    printf("capsule %lu of %lu texels\n", texels, 430ul * 330ul * UI_BLUR_PASSES);
    return 0;
}
