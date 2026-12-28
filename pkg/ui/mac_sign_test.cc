// Runs the coverage functions of mac/shaders.metal.inc as they stand there (SHADER_PART) and blends
// with them in linear light, as the target does. Driven by mac_text_tests.blood.
#include <cmath>
#include <cstdio>
typedef unsigned int uint;
typedef float float3 __attribute__((ext_vector_type(3)));
typedef float float4 __attribute__((ext_vector_type(4)));
static inline float3 make3(float x, float y, float z) { float3 v = { x, y, z }; return v; }
#define float3(...) make3(__VA_ARGS__)
static inline float max(float a, float b) { return a > b ? a : b; }
// Of other names: Apple's <cmath> has float ones of these in scope already.
static inline float sign_pow(float a, float b) { return powf(a, b); }
static inline float sign_abs(float a) { return fabsf(a); }
#define pow sign_pow
#define abs sign_abs
static inline float saturate(float a) { return a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a; }
static inline float mix(float a, float b, float t) { return a + (b - a) * t; }
static inline float smoothstep(float a, float b, float x) { float t = saturate((x - a) / (b - a)); return t * t * (3.0f - 2.0f * t); }
static inline float dot(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
#include SHADER_PART

// The most a pixel of an edge is off from what AppKit makes of it, 0..255.
static float worst(int ink, int ground, float alpha) {
    float l = txb_srgb_decode((float)ink / 255.0f), g = txb_srgb_decode((float)ground / 255.0f), most = 0.0f;
    float4 tint = { l * alpha, l * alpha, l * alpha, alpha };
    for (int i = 0; i <= 100; i++) {
        float cov = (float)i / 100.0f, b = txb_sign_coverage(cov, tint);
        float got = txb_srgb_encode(l * alpha * b + g * (1.0f - alpha * b)) * 255.0f;
        float full = txb_srgb_encode(l * alpha + g * (1.0f - alpha)) * 255.0f;
        float want = (float)ground + (full - (float)ground) * cov;
        most = max(most, fabsf(got - want));
    }
    return most;
}

int main() {
    // Ink, ground, how far off a pixel may be. Blended without the function they are 29 to 56 off.
    struct { int ink, ground; float off; } at[] = {
        { 0x25, 0xF6, 4.0f }, { 0x1A, 0xFF, 6.0f }, { 0x44, 0xEE, 4.0f }, { 0xE6, 0x0E, 4.0f }, { 0xFF, 0x1A, 6.0f }, { 0xD9, 0x22, 9.0f },
    };
    int bad = 0;
    for (auto &c : at) {
        float w = worst(c.ink, c.ground, 1.0f);
        if (!(w <= c.off)) { fprintf(stderr, "mac_sign_test: %02X on %02X is %.1f off\n", c.ink, c.ground, w); bad = 1; }
    }
    return bad;
}
