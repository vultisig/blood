// Dead-stack and register probe (arm64 and x86_64, POSIX threads).
//
// run_on_probe_stack(fn) runs `fn` on a private stack that was filled with
// 0xA5 first. `fn` calls the function under test and then, WITHOUT calling
// anything else, the macro PROBE_SCAN looks for a needle in every byte of
// that stack below the caller's own frame address. Nothing has run on the
// stack between the return and the scan, so what the scan sees is what the
// callee left.
//
// Limits: (1) it sees memory, not registers (see regprobe below); (2) the
// frame of `fn` itself is not scanned (the needle must not be kept there:
// keep inputs and outputs in statics); (3) a needle shorter than the secret
// can match by chance, so use >= 8 bytes of a high-entropy secret; (4) a
// secret that was transformed (masked, split across non-adjacent words,
// byte-swapped) is not found: this finds verbatim copies only.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROBE_STACK (1u << 20)
static uint8_t *probe_stack;

typedef struct { size_t hits; size_t first_off; size_t touched; size_t nonzero_touched; } probe_result;

// Inline scan: no call, so the dead region is not disturbed. `top` is an
// address inside the live frame of the caller (use __builtin_frame_address(0)
// minus the frame's own locals is not knowable, so the caller passes the
// address of its lowest local it can name; anything above is its own frame).
#define PROBE_SCAN(res, top_ptr, needle, nlen) do {                          \
    const uint8_t *lo_ = probe_stack, *hi_ = (const uint8_t *)(top_ptr);     \
    (res).hits = 0; (res).first_off = 0; (res).touched = 0; (res).nonzero_touched = 0; \
    const uint8_t *t_ = lo_;                                                 \
    while (t_ < hi_ && *t_ == 0xA5) t_++;                                    \
    (res).touched = (size_t)(hi_ - t_);                                      \
    for (const uint8_t *q_ = t_; q_ < hi_; q_++) if (*q_ != 0) (res).nonzero_touched++; \
    for (const uint8_t *p_ = lo_; p_ + (nlen) <= hi_; p_++) {                \
        size_t k_ = 0;                                                       \
        while (k_ < (nlen) && p_[k_] == (needle)[k_]) k_++;                  \
        if (k_ == (nlen)) { if (!(res).hits) (res).first_off = (size_t)(hi_ - p_); (res).hits++; } \
    }                                                                        \
} while (0)

static int run_on_probe_stack(void *(*fn)(void *), void *arg) {
    pthread_t t; pthread_attr_t a;
    if (!probe_stack && posix_memalign((void **)&probe_stack, 16384, PROBE_STACK)) return -1;
    memset(probe_stack, 0xA5, PROBE_STACK);
    pthread_attr_init(&a);
    if (pthread_attr_setstack(&a, probe_stack, PROBE_STACK)) return -2;
    if (pthread_create(&t, &a, fn, arg)) return -3;
    pthread_join(t, NULL);
    return 0;
}
