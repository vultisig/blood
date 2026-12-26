// Shared helpers for secrets in the native hosts: a wipe the compiler keeps, and the guard
// process that takes a copied secret off the clipboard even when the program that copied it is
// gone. Used by mac/shell_mac.m; ui_secret_test.c runs it against a file in place of a clipboard.
//
// Why a process: a Blood trap ends a program with _exit, which runs no clean-up, and a crash or a
// force quit runs none either. The guard holds one end of a pipe whose other end only the program
// holds. When the time is up, or the pipe closes because the program ended in whatever way, the
// guard clears the clipboard if it still carries the mark of that copy, and exits.
//
// The guard is this program's own executable, started again with UI_CLIP_GUARD_ENV set. A
// constructor sees that before main and never returns, so an app needs no code for it. The guard
// is told the mark and the time, never the secret.
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define UI_CLIP_GUARD_ENV "BLOOD_UI_CLIP_GUARD"
#define UI_CLIP_GUARD_FD  3
// 128 random bits in hex, and a NUL.
#define UI_CLIP_MARK_CAP  33u
#define UI_CLIP_MAX_MS    3600000uLL

// Overwrites `n` bytes; the barrier keeps the store even when nothing reads it.
static inline void ui_secret_wipe(void *p, size_t n) {
    if (!p || n == 0u) return;
    memset(p, 0, n);
    __asm__ __volatile__("" : : "r"(p) : "memory");
}

// The host's clipboard: whether it still carries `mark`, and a clear. Neither may read the text:
// macOS tells the user about programs that do.
bool ui_clip_has_mark(const char *mark);
void ui_clip_clear(void);

static inline uint64_t ui_clip_now_ms(void) {
    struct timespec ts;
#if defined(__linux__)
    clockid_t clock = CLOCK_BOOTTIME;
#else
    clockid_t clock = CLOCK_MONOTONIC; // Counts sleep on macOS.
#endif
    if (clock_gettime(clock, &ts) != 0) return 0uLL;
    return (uint64_t)ts.tv_sec * 1000uLL + (uint64_t)ts.tv_nsec / 1000000uLL;
}

static inline bool ui_clip_mark_ok(const char *mark) {
    if (!mark || strlen(mark) != UI_CLIP_MARK_CAP - 1u) return false;
    for (const char *c = mark; *c; c++) {
        if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f'))) return false;
    }
    return true;
}

static inline bool ui_clip_new_mark(char out[UI_CLIP_MARK_CAP]) {
    uint8_t raw[(UI_CLIP_MARK_CAP - 1u) / 2u];
    if (getentropy(raw, sizeof raw) != 0) return false;
    for (size_t i = 0; i < sizeof raw; i++) (void)snprintf(out + i * 2u, 3u, "%02x", raw[i]);
    return true;
}

static volatile sig_atomic_t g_clip_guard_told = 0;
static inline void ui_clip_guard_on_term(int sig) { (void)sig; g_clip_guard_told = 1; }

// The guard's whole life. Runs before main, on the only thread there is.
static inline void ui_clip_guard_run(const char *spec) {
    char mark[UI_CLIP_MARK_CAP] = { 0 };
    char *end = NULL;
    unsigned long long ms = strtoull(spec, &end, 10);
    if (end && *end == ':' && ui_clip_mark_ok(end + 1)) memcpy(mark, end + 1, UI_CLIP_MARK_CAP);
    if (mark[0] == '\0' || ms > UI_CLIP_MAX_MS) _exit(2);
    // Keep nothing of the program open but the pipe, and outlive its terminal and process group.
    for (int fd = 0; fd < 4096; fd++) if (fd != UI_CLIP_GUARD_FD) (void)close(fd);
    (void)setsid();
    (void)signal(SIGHUP, SIG_IGN);
    (void)signal(SIGINT, SIG_IGN);
    struct sigaction told = { 0 };
    told.sa_handler = ui_clip_guard_on_term; // Asked to end, as at a logout: clear now.
    (void)sigaction(SIGTERM, &told, NULL);
    uint64_t until = ui_clip_now_ms() + (uint64_t)ms;
    for (;;) {
        uint64_t now = ui_clip_now_ms();
        if (now >= until || g_clip_guard_told) break;
        // Short naps: poll's own clock may stand still while the computer sleeps.
        uint64_t left = until - now;
        struct pollfd p = { .fd = UI_CLIP_GUARD_FD, .events = POLLIN };
        int r = poll(&p, 1, (int)(left < 2000uLL ? left : 2000uLL));
        if (r < 0 && errno != EINTR) break;
        if (r > 0) break; // Nothing is ever written: readable means closed.
    }
    if (ui_clip_has_mark(mark)) ui_clip_clear();
    _exit(0);
}

__attribute__((constructor)) static void ui_clip_guard_entry(void) {
    const char *spec = getenv(UI_CLIP_GUARD_ENV);
    if (spec) ui_clip_guard_run(spec);
}

typedef struct UiClipGuard {
    int   fd;  // The end whose closing wakes the guard, or 0.
    pid_t pid;
    char  mark[UI_CLIP_MARK_CAP];
} UiClipGuard;

static UiClipGuard     g_clip_guard; // Of the copy on the clipboard.
static UiClipGuard     g_clip_next;  // Of the copy that is being made.
static pthread_mutex_t g_clip_guard_mu = PTHREAD_MUTEX_INITIALIZER;

// Lets the current guard go: it looks at the clipboard once more and exits.
static inline void ui_clip_guard_release_locked(void) {
    if (g_clip_guard.fd > 0) (void)close(g_clip_guard.fd);
    if (g_clip_guard.pid > 0) {
        int st;
        // It exits at once; if it is slow, its zombie is collected at the next copy.
        static pid_t late = 0;
        if (late > 0) (void)waitpid(late, &st, WNOHANG);
        late = waitpid(g_clip_guard.pid, &st, WNOHANG) == 0 ? g_clip_guard.pid : 0;
    }
    g_clip_guard = (UiClipGuard){ 0 };
}

// Starts a guard for a copy that is about to carry `mark`. Call it before the copy is made, so
// that no copy is ever without one, and ui_clip_guard_settle right after. Returns false when the
// process could not be started.
static inline bool ui_clip_guard_start(const char *exe, const char *mark, uint64_t ms, char *const *env) {
    if (!exe || !ui_clip_mark_ok(mark) || ms == 0uLL || ms > UI_CLIP_MAX_MS) return false;
    int fds[2];
    if (pipe(fds) != 0) return false;
    // Neither end may land on the number the child gets its end at.
    for (int i = 0; i < 2; i++) {
        int up = fcntl(fds[i], F_DUPFD_CLOEXEC, UI_CLIP_GUARD_FD + 1);
        (void)close(fds[i]);
        fds[i] = up;
    }
    bool ok = fds[0] >= 0 && fds[1] >= 0;
    char spec[sizeof UI_CLIP_GUARD_ENV + 24u + UI_CLIP_MARK_CAP];
    (void)snprintf(spec, sizeof spec, "%s=%llu:%s", UI_CLIP_GUARD_ENV, (unsigned long long)ms, mark);
    size_t n = 0u;
    while (env && env[n]) n++;
    char **next = ok ? (char **)calloc(n + 2u, sizeof *next) : NULL;
    posix_spawn_file_actions_t fa;
    pid_t pid = 0;
    if (next && posix_spawn_file_actions_init(&fa) == 0) {
        for (size_t i = 0; i < n; i++) next[i] = env[i];
        next[n] = spec;
        char *argv[] = { (char *)(uintptr_t)exe, NULL };
        ok = posix_spawn_file_actions_adddup2(&fa, fds[0], UI_CLIP_GUARD_FD) == 0
            && posix_spawn(&pid, exe, &fa, NULL, argv, next) == 0;
        (void)posix_spawn_file_actions_destroy(&fa);
    } else {
        ok = false;
    }
    free(next);
    if (fds[0] >= 0) (void)close(fds[0]);
    if (!ok) {
        if (fds[1] >= 0) (void)close(fds[1]);
        return false;
    }
    (void)pthread_mutex_lock(&g_clip_guard_mu);
    if (g_clip_next.fd > 0) (void)close(g_clip_next.fd);
    g_clip_next.fd = fds[1];
    g_clip_next.pid = pid;
    (void)pthread_mutex_unlock(&g_clip_guard_mu);
    return true;
}

// The copy that carries `mark` was made: its guard, if there is one, takes over. The guard before
// it may go only now. Let go earlier it would find its own mark still there, and clear the
// clipboard just as the new copy arrives.
static inline void ui_clip_guard_settle(const char *mark) {
    (void)pthread_mutex_lock(&g_clip_guard_mu);
    ui_clip_guard_release_locked();
    g_clip_guard = g_clip_next;
    g_clip_next = (UiClipGuard){ 0 };
    memcpy(g_clip_guard.mark, mark, UI_CLIP_MARK_CAP);
    (void)pthread_mutex_unlock(&g_clip_guard_mu);
}

// Takes the secret copied last off the clipboard now, unless something else was copied since.
static inline bool ui_clip_forget(void) {
    char mark[UI_CLIP_MARK_CAP];
    (void)pthread_mutex_lock(&g_clip_guard_mu);
    memcpy(mark, g_clip_guard.mark, UI_CLIP_MARK_CAP);
    bool cleared = mark[0] != '\0' && ui_clip_has_mark(mark);
    if (cleared) ui_clip_clear();
    ui_clip_guard_release_locked();
    (void)pthread_mutex_unlock(&g_clip_guard_mu);
    return cleared;
}
