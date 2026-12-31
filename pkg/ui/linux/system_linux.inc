// The Linux half of ../ui_system.h, included by shell_linux.c: what the desktop tells the app that is
// neither a frame nor input. There is no menu bar and no status item of the system's own here: those
// requests answer 0, and the app draws them. The look (dark, less motion) is the settings portal's to
// say; the program that listens there tells it by blood_linux_set_look.

#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

UI_LINUX_INTERNAL bool ui_linux_drop_wanted(const LinuxShell *s);
UI_LINUX_INTERNAL void x11_accept_drops(LinuxShell *s);
UI_LINUX_INTERNAL void x11_drop_verdict(LinuxShell *s);
UI_LINUX_INTERNAL void wayland_drop_verdict(LinuxShell *s);
UI_LINUX_INTERNAL void x11_raise(LinuxShell *s);
UI_LINUX_INTERNAL void wayland_raise(LinuxShell *s, const char *token);

// The clock that runs in sleep too: a copy whose time is up while the computer slept is overdue.
static uint64_t linux_boot_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_BOOTTIME, &ts) != 0) return mono_ns();
    return (uint64_t)ts.tv_sec * 1000000000uLL + (uint64_t)ts.tv_nsec;
}

static _Atomic uint64_t g_linux_last_input_ns;
static _Atomic uint32_t g_linux_look; // UI_LOOK_* and, once it was told, LINUX_LOOK_KNOWN
#define LINUX_LOOK_KNOWN 0x80000000u
// The processor draws the windows, as Mesa's lavapipe does where there is no graphics card. What moves without end would then keep every
// core busy, so the person is taken to want less motion, as GNOME does.
static _Atomic bool g_linux_drawn_by_cpu;
static uint32_t linux_look_bits(uint32_t look) {
    return (look & ~LINUX_LOOK_KNOWN) | (atomic_load(&g_linux_drawn_by_cpu) ? UI_LOOK_REDUCE_MOTION : 0u);
}
static void linux_drawn_by_cpu(void) {
    if (!atomic_exchange(&g_linux_drawn_by_cpu, true)) (void)ui_system_emit_appearance(linux_look_bits(atomic_load(&g_linux_look)));
}

static void linux_note_input(uint32_t kind) {
    switch (kind) {
        case EV_KEY: case EV_MOVE: case EV_DOWN: case EV_UP: case EV_SCROLL: case UI_EV_COMMIT:
            atomic_store_explicit(&g_linux_last_input_ns, linux_boot_ns(), memory_order_relaxed);
            break;
        default: break;
    }
}

static bool ui_system_platform_idle(uint32_t *ms_out) {
    uint64_t now = linux_boot_ns(), none = 0uLL;
    // Nothing came yet: it counts from the first question.
    (void)atomic_compare_exchange_strong(&g_linux_last_input_ns, &none, now);
    uint64_t at = atomic_load_explicit(&g_linux_last_input_ns, memory_order_relaxed);
    uint64_t ms = now > at ? (now - at) / 1000000uLL : 0uLL;
    *ms_out = ms > 4000000000uLL ? 4000000000u : (uint32_t)ms;
    return true;
}

static bool ui_system_platform_look(uint32_t *bits_out) {
    uint32_t look = atomic_load(&g_linux_look);
    *bits_out = linux_look_bits(look);
    return (look & LINUX_LOOK_KNOWN) != 0u || atomic_load(&g_linux_drawn_by_cpu);
}

static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap) {
    (void)host; (void)out; (void)cap;
    return 0u;
}
static bool ui_system_platform_date_size(uint32_t size_out[2]) { (void)size_out; return false; }

static bool linux_visit_wake(void *shell, void *ctx) {
    (void)ctx;
    ui_linux_push(shell, (HostEvent){ .kind = UI_EV_SYSTEM, .t_ns = mono_ns() });
    return false; // On to the next window.
}
static void ui_system_platform_wake(void) { (void)ui_host_table_for_each(&g_shells, linux_visit_wake, NULL); }

// The font file with the app's symbols (ui_text_set_symbols), for every window opened after this. Before
// the first window, on the thread that opens it.
static char g_linux_symbols[PATH_MAX];
uint64_t blood_linux_set_symbols(const uint8_t *path, uint64_t len) {
    if (!path || len == 0uLL || len >= sizeof(g_linux_symbols) || path[0] != '/' || memchr(path, 0, (size_t)len)) return 0uLL;
    memcpy(g_linux_symbols, path, (size_t)len);
    g_linux_symbols[len] = 0;
    return access(g_linux_symbols, R_OK) == 0 ? 1uLL : 0uLL;
}

// Track only children we launched. Reserve before spawning so concurrent
// calls cannot use the same slot, without holding the mutex across spawn.
static pthread_mutex_t g_opener_mu = PTHREAD_MUTEX_INITIALIZER;
// An opener may run for as long as the browser that it started. So the list grows, and no link waits for another's end.
static pid_t *g_openers; // 0 free, -1 reserved, positive PID to reap
static int g_openers_cap;
static _Atomic uint64_t g_opener_due;

static int linux_openers(bool reserve) {
    if (!reserve) {
        uint64_t due = atomic_load(&g_opener_due);
        if (!due || mono_ns() < due) return -1;
    }
    pthread_mutex_lock(&g_opener_mu);
    int slot = -1;
    bool active = false;
    for (int k = 0; k < g_openers_cap; k++) {
        pid_t pid = g_openers[k];
        if (pid > 0) {
            pid_t r = waitpid(pid, NULL, WNOHANG);
            if (r == pid || (r < 0 && errno == ECHILD)) g_openers[k] = 0;
            else active = true; // EINTR leaves the child ours.
        }
        if (g_openers[k] == 0 && slot < 0) slot = k;
    }
    if (reserve && slot < 0) {
        pid_t *more = realloc(g_openers, ((size_t)g_openers_cap + 16u) * sizeof *more);
        if (more) {
            memset(more + g_openers_cap, 0, 16u * sizeof *more);
            g_openers = more;
            slot = g_openers_cap;
            g_openers_cap += 16;
        }
    }
    if (reserve && slot >= 0) g_openers[slot] = -1;
    atomic_store(&g_opener_due, active ? mono_ns() + 250000000uLL : 0uLL);
    pthread_mutex_unlock(&g_opener_mu);
    return slot;
}

// Starts `name`, found by PATH, with the one word `what`. No shell. 1 when it was started.
static uint64_t linux_start(char *name, const uint8_t *what, uint64_t len, bool ok) {
    if (!ok) return 0uLL;
    char *arg = malloc((size_t)len + 1u);
    if (!arg) return 0uLL;
    memcpy(arg, what, (size_t)len);
    arg[len] = 0;
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    pid_t pid = 0;
    int slot = ok ? linux_openers(true) : -1;
    if (slot >= 0 && posix_spawn_file_actions_init(&fa) == 0) {
        if (posix_spawnattr_init(&at) == 0) {
            sigset_t none, usual;
            sigemptyset(&none);
            sigemptyset(&usual);
            sigaddset(&usual, SIGPIPE);
            char *argv[] = { name, arg, NULL };
            // Its own session, so that it does not end with this program, and nothing of ours open but /dev/null.
            ok = posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDWR, 0) == 0
                && posix_spawn_file_actions_adddup2(&fa, 0, 1) == 0 && posix_spawn_file_actions_adddup2(&fa, 0, 2) == 0
                && posix_spawn_file_actions_addclosefrom_np(&fa, 3) == 0
                && posix_spawnattr_setsigmask(&at, &none) == 0 && posix_spawnattr_setsigdefault(&at, &usual) == 0
                && posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF) == 0
                && posix_spawnp(&pid, name, &fa, &at, argv, environ) == 0;
            (void)posix_spawnattr_destroy(&at);
        } else ok = false;
        (void)posix_spawn_file_actions_destroy(&fa);
    } else ok = false;
    ui_linux_wipe(arg, (size_t)len);
    free(arg);
    if (slot >= 0) {
        pthread_mutex_lock(&g_opener_mu);
        g_openers[slot] = ok ? pid : 0;
        if (ok) atomic_store(&g_opener_due, 1uLL);
        pthread_mutex_unlock(&g_opener_mu);
    }
    return ok ? 1uLL : 0uLL;
}

static bool linux_begins(const uint8_t *what, uint64_t len, const char *with) {
    size_t n = strlen(with);
    return len >= n && strncasecmp((const char *)what, with, n) == 0;
}

// Gives a link or a path to the desktop's own opener. Never an option: what does not begin as a link of
// these kinds or a whole path is refused. 1 when the opener was started. Any thread.
uint64_t blood_linux_open_with_desktop(const uint8_t *what, uint64_t len) {
    if (!what || len == 0uLL || len >= 65536uLL || memchr(what, 0, (size_t)len)) return 0uLL;
    char name[] = "xdg-open";
    return linux_start(name, what, len, what[0] == '/' || linux_begins(what, len, "https://") || linux_begins(what, len, "http://") || linux_begins(what, len, "mailto:"));
}

// Gives one of Firefox's own pages (about:...), which no other program knows, to Firefox. As above.
uint64_t blood_linux_open_in_firefox(const uint8_t *what, uint64_t len) {
    if (!what || len == 0uLL || len >= 256uLL || memchr(what, 0, (size_t)len)) return 0uLL;
    char name[] = "firefox";
    return linux_start(name, what, len, linux_begins(what, len, "about:"));
}

// Shell.remember_frame("main") names the window to activate. Keep the
// generation when it closes so a surviving secondary window or a reused
// slot cannot take its place. Reopening the main frame updates the handle.
static _Atomic uint64_t g_linux_main_frame;

static void linux_visit_reopen(UiHostMatchFn visit, void *ctx) {
    uint64_t host = atomic_load(&g_linux_main_frame);
    if (!host) {
        // Keep the existing behavior for applications without a named main frame.
        (void)ui_host_table_for_each(&g_shells, visit, ctx);
        return;
    }
    BORROW_SHELL(s, host);
    if (s && !s->dead) (void)visit(s, ctx);
}

// Another start of this program found this one: its link (or none) is told as the system's, and the windows
// come to the front. `token`: what the desktop gave that start for it (XDG_ACTIVATION_TOKEN); a Wayland
// desktop raises nothing without one. Any thread.
static bool linux_raise(void *shell, void *ctx) {
    LinuxShell *s = shell;
    if (!s || s->dead) return false;
    if (s->kind == UI_SURFACE_XCB) x11_raise(s);
    if (s->kind == UI_SURFACE_WAYLAND) wayland_raise(s, ctx);
    return false;
}
uint64_t blood_linux_started_again(const uint8_t *link, uint64_t len, const uint8_t *token, uint64_t token_len) {
    if (len >= 65536uLL || token_len >= 4096uLL || (len && (!link || memchr(link, 0, (size_t)len)))) return 0uLL;
    char asked[4096] = { 0 };
    if (token_len && token && !memchr(token, 0, (size_t)token_len)) memcpy(asked, token, (size_t)token_len);
    if (len) (void)ui_system_emit_open(false, link, len);
    (void)ui_system_emit_reopen(true);
    linux_visit_reopen(linux_raise, asked);
    return 1uLL;
}

// bits: UI_LOOK_*. Any thread. 1 when it is news.
uint64_t blood_linux_set_look(uint64_t bits) {
    if (bits > 15uLL) return 0uLL;
    uint32_t now = (uint32_t)bits | LINUX_LOOK_KNOWN;
    if (atomic_exchange(&g_linux_look, now) == now) return 0uLL;
    (void)ui_system_emit_appearance(linux_look_bits(now));
    return 1uLL;
}

// Whether nobody sees the main window (remember_frame("main")): the desktop said that it is minimised, or on
// Wayland not in sight at all. 0 where the desktop says neither, and without such a window. Any thread.
uint64_t blood_linux_out_of_sight(void) {
    uint64_t host = atomic_load(&g_linux_main_frame);
    if (!host) return 0uLL;
    BORROW_SHELL(s, host);
    return s && !s->dead && atomic_load(&s->out_of_sight) ? 1uLL : 0uLL;
}

static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len) {
    if (key == UI_SYS_FORGET_TEXTS) return linux_forget_texts(host);
    if (key == UI_SYS_FRAME_NAME) {
        // The shared decoder has checked the length-prefixed frame name.
        if (len == 8u && !memcmp(data + 4, "main", 4u)) {
            BORROW_SHELL(s, host);
            if (s && !s->dead && !s->is_panel && !s->no_key &&
                (s->kind == UI_SURFACE_XCB || s->kind == UI_SURFACE_WAYLAND))
                atomic_store(&g_linux_main_frame, host);
        }
        return 0u; // No saved dimensions on Linux.
    }
    if (key != UI_SYS_ACCEPT_FILES && key != UI_SYS_DROP_VERDICT) return 0u;
    BORROW_SHELL(s, host);
    if (!s || s->dead) return 0u;
    if (key == UI_SYS_ACCEPT_FILES) {
        // Pictures that are no files are not taken here yet.
        s->drop_accepts = len == 1u && (data[0] & UI_SYS_TAKES_FILES) != 0u;
        if (s->kind == UI_SURFACE_XCB) x11_accept_drops(s);
        return s->kind == UI_SURFACE_HEADLESS ? 0u : 1u;
    }
    bool was = ui_linux_drop_wanted(s);
    s->drop_takes = len == 1u && data[0] == 1u;
    s->drop_known = true;
    // The program it comes from hears of it at once: the pointer may not move again before the drop.
    if (was != ui_linux_drop_wanted(s)) {
        if (s->kind == UI_SURFACE_XCB) x11_drop_verdict(s);
        if (s->kind == UI_SURFACE_WAYLAND) wayland_drop_verdict(s);
    }
    return 1u;
}

static int linux_hex(uint8_t c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// The paths in a text/uri-list (RFC 2483), decoded in place. Files of this computer alone: a name that
// is no path here is left out, never guessed at.
UI_LINUX_INTERNAL uint32_t ui_linux_uri_paths(uint8_t *text, size_t len, UiSysStr *out, uint32_t cap) {
    char own[256] = { 0 };
    (void)gethostname(own, sizeof(own) - 1u);
    uint32_t count = 0u;
    for (size_t at = 0u; at < len && count < cap;) {
        size_t end = at;
        while (end < len && text[end] != '\r' && text[end] != '\n') end++;
        uint8_t *line = text + at;
        size_t n = end - at;
        at = end + 1u;
        if (n < 6u || strncasecmp((const char *)line, "file:/", 6u) != 0) continue;
        // RFC 8089 also allows file:/path. Keep its leading slash so that
        // the authority below is empty and the path remains absolute.
        size_t prefix = n >= 7u && line[6] == '/' ? 7u : 5u;
        line += prefix;
        n -= prefix;
        uint8_t *slash = memchr(line, '/', n);
        if (!slash) continue;
        size_t name = (size_t)(slash - line);
        bool here = name == 0u || (name == 9u && strncasecmp((const char *)line, "localhost", 9u) == 0)
            || (name == strlen(own) && strncasecmp((const char *)line, own, name) == 0);
        if (!here) continue;
        n -= name;
        size_t w = 0u;
        bool ok = true;
        for (size_t r = 0u; ok && r < n; r++) {
            uint8_t c = slash[r];
            if (c == '%') {
                int hi = r + 2u < n ? linux_hex(slash[r + 1u]) : -1, lo = r + 2u < n ? linux_hex(slash[r + 2u]) : -1;
                ok = hi >= 0 && lo >= 0;
                c = ok ? (uint8_t)(hi * 16 + lo) : 0u;
                r += 2u;
            }
            ok = ok && c != 0u;
            slash[w++] = c;
        }
        if (ok) out[count++] = (UiSysStr){ .ptr = slash, .len = (uint32_t)w };
    }
    return count;
}

// `phase` UI_DROP_*; x and y in points of the window.
UI_LINUX_INTERNAL void ui_linux_push_drop(LinuxShell *s, uint32_t mods, double x, double y) {
    ui_linux_push(s, (HostEvent){ .kind = UI_EV_DROP, .mods = mods, .a = clamp_fp16(x), .b = clamp_fp16(y), .t_ns = mono_ns() });
}

// What was dropped, as text/uri-list. True when the app is told of a file; else the caller says that the drag left.
UI_LINUX_INTERNAL bool ui_linux_dropped(LinuxShell *s, uint8_t *text, size_t len, double x, double y) {
    UiSysStr paths[256];
    uint32_t count = ui_linux_uri_paths(text, len, paths, 256u);
    uint64_t host = 0uLL;
    pthread_mutex_lock(&g_linux_slot_mu);
    for (uint32_t i = 0u; i < UI_MAX_WINDOWS; i++) if (g_linux_shell_at[i] == s) host = g_linux_slot_handle[i];
    pthread_mutex_unlock(&g_linux_slot_mu);
    uint32_t token = count > 0u ? ui_system_put_drop(host, paths, count) : 0u;
    if (token != 0u) ui_linux_push_drop(s, UI_DROP_FILES | token << 8, x, y);
    return token != 0u;
}

// Whether a drag that is over the window would be taken: what the app said of the view under it, and
// until it has answered, that the window takes files at all.
UI_LINUX_INTERNAL bool ui_linux_drop_wanted(const LinuxShell *s) {
    return s->drop_accepts && (!s->drop_known || s->drop_takes);
}
