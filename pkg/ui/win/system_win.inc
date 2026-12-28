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

// ---- Files dropped on a window ----

// OLE calls it on the window's own thread, while messages are read. It names the shell by its handle: a source may keep it after the window is gone.
typedef struct SysDropTarget {
    IDropTarget    face;
    _Atomic LONG   refs;
    uint64_t       host;
    HWND           hwnd;
    bool           files; // the drag that is over the window holds files
} SysDropTarget;

static void sys_push_drop(SysDropTarget *t, const POINTL *at, uint32_t mods) {
    BORROW_SHELL(s, t->host);
    if (!s) return;
    POINT pt = { at ? at->x : 0, at ? at->y : 0 };
    if (at) (void)ScreenToClient(t->hwnd, &pt);
    float es = effective_scale(s);
    (void)push_event_shell(s, (HostEvent){
        .kind = UI_EV_DROP,
        .mods = mods,
        .a = at ? clamp_fp16((double)pt.x / (double)es) : 0,
        .b = at ? clamp_fp16((double)pt.y / (double)es) : 0,
        .t_ns = mono_ns(),
    });
    signal_wake(s);
}

static void sys_new_drag(SysDropTarget *t) {
    BORROW_SHELL(s, t->host);
    if (s) s->drop_known = s->drop_takes = false;
}

// Blood answers a turn later whether the view at the pointer takes the files; until its first answer it is a yes, since a quick drop asks no second time.
// The files are copied, never moved: a source would delete what it thinks was moved.
static DWORD sys_drop_effect(SysDropTarget *t, DWORD allowed) {
    if (!t->files || (allowed & DROPEFFECT_COPY) == 0u) return DROPEFFECT_NONE;
    BORROW_SHELL(s, t->host);
    return s && (s->drop_takes || !s->drop_known) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
}

static FORMATETC sys_files_format(void) {
    return (FORMATETC){ .cfFormat = CF_HDROP, .dwAspect = DVASPECT_CONTENT, .lindex = -1, .tymed = TYMED_HGLOBAL };
}

// Their paths in UTF-8 with `/`, which Windows takes as well and Blood's path functions split at; one that begins with `\\?\` stays as it is, since there
// Windows takes no other. A name that is no Unicode text is left out.
static uint32_t sys_keep_files(uint64_t host, IDataObject *data) {
    FORMATETC f = sys_files_format();
    STGMEDIUM m = { 0 };
    if (FAILED(IDataObject_GetData(data, &f, &m))) return 0u;
    uint32_t token = 0u;
    HDROP drop = m.tymed == TYMED_HGLOBAL ? (HDROP)m.hGlobal : NULL;
    UINT count = drop ? DragQueryFileW(drop, 0xFFFFFFFFu, NULL, 0u) : 0u, kept = 0u;
    UiSysStr *paths = count > 0u && count <= 65536u ? calloc(count, sizeof(*paths)) : NULL;
    for (UINT i = 0u; paths && i < count; i++) {
        UINT n = DragQueryFileW(drop, i, NULL, 0u);
        wchar_t *w = n > 0u && n < 32768u ? calloc((size_t)n + 1u, sizeof(*w)) : NULL;
        if (!w) continue;
        int len = DragQueryFileW(drop, i, w, n + 1u) == n ? WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, (int)n, NULL, 0, NULL, NULL) : 0;
        uint8_t *u = len > 0 ? malloc((size_t)len) : NULL;
        if (u && WideCharToMultiByte(CP_UTF8, 0u, w, (int)n, (char *)u, len, NULL, NULL) == len) {
            if (wcsncmp(w, L"\\\\?\\", 4u) != 0) for (int c = 0; c < len; c++) if (u[c] == (uint8_t)'\\') u[c] = (uint8_t)'/';
            paths[kept++] = (UiSysStr){ .ptr = u, .len = (uint32_t)len };
        } else {
            free(u);
        }
        free(w);
    }
    if (kept > 0u) token = ui_system_put_drop(host, paths, kept);
    for (UINT i = 0u; i < kept; i++) free((void *)paths[i].ptr);
    free(paths);
    ReleaseStgMedium(&m);
    return token;
}

static HRESULT STDMETHODCALLTYPE sys_drop_query(IDropTarget *self, REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDropTarget)) return E_NOINTERFACE;
    atomic_fetch_add(&((SysDropTarget *)self)->refs, 1);
    *out = self;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE sys_drop_addref(IDropTarget *self) { return (ULONG)atomic_fetch_add(&((SysDropTarget *)self)->refs, 1) + 1u; }
static ULONG STDMETHODCALLTYPE sys_drop_release(IDropTarget *self) {
    LONG left = atomic_fetch_sub(&((SysDropTarget *)self)->refs, 1) - 1;
    if (left == 0) free(self);
    return (ULONG)left;
}
static HRESULT STDMETHODCALLTYPE sys_drop_over(IDropTarget *self, DWORD keys, POINTL at, DWORD *effect) {
    (void)keys;
    SysDropTarget *t = (SysDropTarget *)self;
    if (!effect) return E_INVALIDARG;
    if (t->files) sys_push_drop(t, &at, UI_DROP_OVER);
    *effect = sys_drop_effect(t, *effect);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE sys_drop_enter(IDropTarget *self, IDataObject *data, DWORD keys, POINTL at, DWORD *effect) {
    SysDropTarget *t = (SysDropTarget *)self;
    FORMATETC f = sys_files_format();
    t->files = data && IDataObject_QueryGetData(data, &f) == S_OK;
    sys_new_drag(t);
    return sys_drop_over(self, keys, at, effect);
}
static HRESULT STDMETHODCALLTYPE sys_drop_leave(IDropTarget *self) {
    SysDropTarget *t = (SysDropTarget *)self;
    sys_new_drag(t);
    if (t->files) sys_push_drop(t, NULL, UI_DROP_LEAVE);
    t->files = false;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE sys_drop_drop(IDropTarget *self, IDataObject *data, DWORD keys, POINTL at, DWORD *effect) {
    (void)keys;
    SysDropTarget *t = (SysDropTarget *)self;
    if (!effect) return E_INVALIDARG;
    DWORD to = data ? sys_drop_effect(t, *effect) : DROPEFFECT_NONE;
    uint32_t token = to == DROPEFFECT_COPY ? sys_keep_files(t->host, data) : 0u;
    sys_new_drag(t);
    if (t->files) sys_push_drop(t, &at, token != 0u ? (UI_DROP_FILES | token << 8) : UI_DROP_LEAVE);
    t->files = false;
    *effect = token != 0u ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    return S_OK;
}
static IDropTargetVtbl g_sys_drop_vtbl = {
    .QueryInterface = sys_drop_query, .AddRef = sys_drop_addref, .Release = sys_drop_release,
    .DragEnter = sys_drop_enter, .DragOver = sys_drop_over, .DragLeave = sys_drop_leave, .Drop = sys_drop_drop,
};

static bool sys_accept_files(WinShell *s, bool takes) {
    if (!takes) {
        if (!s->drop_target) return true;
        if (s->hwnd) (void)RevokeDragDrop(s->hwnd);
        (void)IDropTarget_Release(&s->drop_target->face);
        s->drop_target = NULL;
        OleUninitialize();
        return true;
    }
    if (s->drop_target) return true;
    if (s->headless || !s->hwnd || GetCurrentThreadId() != s->owner_tid || FAILED(OleInitialize(NULL))) return false;
    SysDropTarget *t = calloc(1u, sizeof(*t));
    if (t) {
        t->face.lpVtbl = &g_sys_drop_vtbl;
        atomic_store(&t->refs, 1);
        t->host = s->self_handle;
        t->hwnd = s->hwnd;
        if (SUCCEEDED(RegisterDragDrop(s->hwnd, &t->face))) {
            s->drop_known = s->drop_takes = false;
            s->drop_target = t;
            return true;
        }
        free(t);
    }
    OleUninitialize();
    return false;
}

// ---- At Lock: the words that the text caches hold, of every window ----

static bool sys_visit_forget(void *ptr, void *ctx) {
    (void)ctx;
    WinShell *s = (WinShell *)ptr;
    win_invalidate_caption(s);
    if (s->gpu) ui_text_forget(ui_gpu_text(s->gpu));
    return false;
}

// Everything else is not on Windows yet.
static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len) {
    if (key == UI_SYS_FORGET_TEXTS) {
        (void)ui_host_table_for_each(&g_shells, sys_visit_forget, NULL);
        return 1u;
    }
    if (key == UI_SYS_SURFACES) {
        BORROW_SHELL(s, host);
        if (!s) return 0u;
        UiSysReader r = { .at = data, .end = data + len };
        s->surface_count = 0u;
        while (s->surface_count < UI_SYS_MAX_SURFACES && ui_sys_surface(&r, &s->surfaces[s->surface_count])) s->surface_count++;
        return 1u;
    }
    if (key == UI_SYS_ACCEPT_FILES || key == UI_SYS_DROP_VERDICT) {
        BORROW_SHELL(s, host);
        if (!s || len != 1u) return 0u;
        // Files alone: picture data that is no file is not taken yet.
        if (key == UI_SYS_ACCEPT_FILES) return sys_accept_files(s, (data[0] & UI_SYS_TAKES_FILES) != 0u) ? 1u : 0u;
        s->drop_takes = data[0] == 1u;
        s->drop_known = true;
        return 1u;
    }
    return 0u;
}
static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap) { (void)host; (void)out; (void)cap; return 0u; }
static bool ui_system_platform_date_size(uint32_t size_out[2]) { (void)size_out; return false; }
