#pragma once
// Where the time goes from the process's start to its first frame. With BLOOD_UI_START=1 each step says on
// stderr when it was done, in milliseconds since the kernel made the process: "start 38.21 a window".
// Not in a release (UI_RELEASE). Each step is said once, for the first window. Without the variable a step costs one comparison.
#include <TargetConditionals.h>
#if TARGET_OS_OSX && !defined(UI_RELEASE)
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>

static _Atomic int g_start_on = -1; // not asked yet
static uint64_t g_start_us;

static inline uint64_t start_now_us(void) {
    struct timeval t;
    (void)gettimeofday(&t, NULL);
    return (uint64_t)t.tv_sec * 1000000uLL + (uint64_t)t.tv_usec;
}

static bool start_timed(void) {
    if (g_start_on >= 0) return g_start_on > 0;
    const char *v = getenv("BLOOD_UI_START");
    g_start_on = 0;
    if (!v || v[0] != '1' || v[1] != '\0') return false;
    struct kinfo_proc p;
    size_t len = sizeof(p);
    int who[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid() };
    if (sysctl(who, 4u, &p, &len, NULL, 0u) != 0 || len == 0u) return false;
    g_start_us = (uint64_t)p.kp_proc.p_starttime.tv_sec * 1000000uLL + (uint64_t)p.kp_proc.p_starttime.tv_usec;
    g_start_on = 1;
    return true;
}

static inline void start_say(const char *step) {
    fprintf(stderr, "start %.2f %s\n", (double)(start_now_us() - g_start_us) / 1000.0, step);
}

// For steps of the UI thread.
#define START_STEP(step) do { \
        static bool said; \
        if (__builtin_expect(g_start_on != 0, 0) && !said && start_timed()) { said = true; start_say(step); } \
    } while (0)
#else
#define START_STEP(step) ((void)0)
#endif
