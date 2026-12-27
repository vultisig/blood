// The Windows half of ../ui_system.h, included once by shell_win.c after everything it uses there.

// ---- Dark or light, motion, contrast, transparency ----

static bool sys_personalize(const wchar_t *name, DWORD *out) {
    DWORD n = sizeof(*out);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", name, RRF_RT_REG_DWORD, NULL, out, &n) == ERROR_SUCCESS;
}

static uint32_t sys_look_now(void) {
    uint32_t bits = 0u;
    DWORD v = 1u;
    if (sys_personalize(L"AppsUseLightTheme", &v) && v == 0u) bits |= UI_LOOK_DARK;
    BOOL moves = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0u, &moves, 0u) && !moves) bits |= UI_LOOK_REDUCE_MOTION;
    HIGHCONTRASTW hc = { .cbSize = sizeof(hc) };
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0u) && (hc.dwFlags & HCF_HIGHCONTRASTON) != 0u) bits |= UI_LOOK_MORE_CONTRAST;
    v = 1u;
    if (sys_personalize(L"EnableTransparency", &v) && v == 0u) bits |= UI_LOOK_LESS_CLEAR;
    return bits;
}

static _Atomic uint32_t g_sys_look = UINT32_MAX;
static bool ui_system_platform_look(uint32_t *bits_out) {
    *bits_out = sys_look_now();
    atomic_store(&g_sys_look, *bits_out);
    return true;
}

// WM_SETTINGCHANGE goes to every top-level window, several times for one change: the app hears of a change once.
static void sys_look_may_have_changed(void) {
    uint32_t bits = sys_look_now();
    uint32_t was = atomic_exchange(&g_sys_look, bits);
    if (was != UINT32_MAX && was != bits) (void)ui_system_emit_appearance(bits);
}

// ---- When the person last did something in one of the app's windows ----

static _Atomic uint64_t g_sys_last_input;
static void sys_note_input(const MSG *msg) {
    UINT m = msg->message;
    bool key = m >= WM_KEYFIRST && m <= WM_KEYLAST;
    bool mouse = (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || (m >= WM_NCMOUSEMOVE && m <= WM_NCXBUTTONDBLCLK);
    bool other = m == WM_IME_COMPOSITION || m == WM_TOUCH || (m >= WM_NCPOINTERUPDATE && m <= WM_POINTERHWHEEL);
    if (m == WM_MOUSEMOVE || m == WM_NCMOUSEMOVE) {
        // Windows sends one whenever a window moves under a pointer that rests.
        static _Thread_local POINT last = { LONG_MIN, LONG_MIN };
        if (msg->pt.x == last.x && msg->pt.y == last.y) return;
        last = msg->pt;
    }
    if (key || mouse || other) atomic_store(&g_sys_last_input, (uint64_t)GetTickCount64());
}

static bool ui_system_platform_idle(uint32_t *ms_out) {
    uint64_t now = (uint64_t)GetTickCount64(), last = atomic_load(&g_sys_last_input);
    if (last == 0uLL) { atomic_store(&g_sys_last_input, now); last = now; }
    uint64_t ms = now > last ? now - last : 0uLL;
    *ms_out = ms >= 4000000000uLL ? 4000000000u : (uint32_t)ms;
    return true;
}

// ---- The event wait ----

static bool sys_visit_wake(void *ptr, void *ctx) {
    (void)ctx;
    WinShell *s = (WinShell *)ptr;
    if (ui_shell_core_is_closing(&s->core)) return false;
    (void)push_event_shell(s, (HostEvent){ .kind = UI_EV_SYSTEM, .t_ns = mono_ns() });
    signal_wake(s);
    return false;
}
static void ui_system_platform_wake(void) { (void)ui_host_table_for_each(&g_shells, sys_visit_wake, NULL); }

// ---- At Lock: the words that the text caches hold, of every window ----

static bool sys_visit_forget(void *ptr, void *ctx) {
    (void)ctx;
    WinShell *s = (WinShell *)ptr;
    if (s->gpu) ui_text_forget(ui_gpu_text(s->gpu));
    return false;
}

// Everything else is not on Windows yet.
static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len) {
    (void)host; (void)data; (void)len;
    if (key != UI_SYS_FORGET_TEXTS) return 0u;
    (void)ui_host_table_for_each(&g_shells, sys_visit_forget, NULL);
    return 1u;
}
static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap) { (void)host; (void)out; (void)cap; return 0u; }
static bool ui_system_platform_date_size(uint32_t size_out[2]) { (void)size_out; return false; }
