// The macOS half of ../ui_system.h, included once by shell_mac.m after everything it uses there.
// Main thread only, but for what says otherwise.

// ---- The app's menus ----

// Target of the app's items in one built menu. Every such item holds it as representedObject,
// since NSMenuItem.target is weak.
@interface UiSysMenuTarget : NSObject <NSMenuItemValidation>
@property(nonatomic) uint32_t key;
@property(nonatomic) uint32_t rev;
@property(nonatomic, strong) NSMutableIndexSet *disabled;
@end

@implementation UiSysMenuTarget
- (void)choose:(NSMenuItem *)item {
    (void)ui_system_emit_menu(self.key, self.rev, (uint32_t)item.tag);
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    return ![self.disabled containsIndex:(NSUInteger)item.tag];
}
@end

static NSStatusItem *g_sys_status = nil;

static NSString *sys_nsstring(UiSysStr s) {
    NSString *out = [[NSString alloc] initWithBytes:s.ptr length:s.len encoding:NSUTF8StringEncoding];
    return out ? out : @"";
}

static NSEventModifierFlags sys_modifiers(uint8_t mods) {
    NSEventModifierFlags f = 0;
    if (mods & UI_MOD_CMD)   f |= NSEventModifierFlagCommand;
    if (mods & UI_MOD_SHIFT) f |= NSEventModifierFlagShift;
    if (mods & UI_MOD_OPT)   f |= NSEventModifierFlagOption;
    if (mods & UI_MOD_CTRL)  f |= NSEventModifierFlagControl;
    return f;
}

typedef struct UiSysRole {
    SEL                  action;
    const char          *key;
    NSEventModifierFlags mods;
} UiSysRole;

static UiSysRole sys_role(uint8_t role) {
    const NSEventModifierFlags cmd = NSEventModifierFlagCommand;
    switch (role) {
        case UI_SYS_ROLE_ABOUT:        return (UiSysRole){ @selector(orderFrontStandardAboutPanel:), "", 0 };
        case UI_SYS_ROLE_HIDE:         return (UiSysRole){ @selector(hide:), "h", cmd };
        case UI_SYS_ROLE_HIDE_OTHERS:  return (UiSysRole){ @selector(hideOtherApplications:), "h", cmd | NSEventModifierFlagOption };
        case UI_SYS_ROLE_SHOW_ALL:     return (UiSysRole){ @selector(unhideAllApplications:), "", 0 };
        case UI_SYS_ROLE_QUIT:         return (UiSysRole){ @selector(cmdQuit:), "q", cmd };
        case UI_SYS_ROLE_UNDO:         return (UiSysRole){ @selector(undo:), "z", cmd };
        case UI_SYS_ROLE_REDO:         return (UiSysRole){ @selector(redo:), "z", cmd | NSEventModifierFlagShift };
        case UI_SYS_ROLE_CUT:          return (UiSysRole){ @selector(cut:), "x", cmd };
        case UI_SYS_ROLE_COPY:         return (UiSysRole){ @selector(copy:), "c", cmd };
        case UI_SYS_ROLE_PASTE:        return (UiSysRole){ @selector(paste:), "v", cmd };
        case UI_SYS_ROLE_SELECT_ALL:   return (UiSysRole){ @selector(selectAll:), "a", cmd };
        case UI_SYS_ROLE_MINIMIZE:     return (UiSysRole){ @selector(performMiniaturize:), "m", cmd };
        case UI_SYS_ROLE_ZOOM:         return (UiSysRole){ @selector(performZoom:), "", 0 };
        case UI_SYS_ROLE_CLOSE:        return (UiSysRole){ @selector(performClose:), "w", cmd };
        case UI_SYS_ROLE_FULL_SCREEN:  return (UiSysRole){ @selector(toggleFullScreen:), "f", cmd | NSEventModifierFlagControl };
        // sys_build_menu gives it the submenu the system fills.
        case UI_SYS_ROLE_SERVICES:     return (UiSysRole){ NULL, "", 0 };
        case UI_SYS_ROLE_ALL_TO_FRONT: return (UiSysRole){ @selector(arrangeInFront:), "", 0 };
        default:                       return (UiSysRole){ NULL, "", 0 };
    }
}

// Builds the items `r` still holds (ui_system_check accepted them, so nesting is bounded and
// closed). For the menu bar, notes which menus the shell treats specially.
static NSMenu *sys_build_menu(UiSysReader *r, UiSysMenuTarget *target, NSString *title, bool bar) {
    NSMenu *stack[UI_SYS_MENU_DEPTH + 1u] = { nil };
    uint32_t depth = 0u;
    stack[0] = [[NSMenu alloc] initWithTitle:title];
    UiSysItem it;
    while (ui_sys_item(r, &it)) {
        NSMenu *menu = stack[depth];
        if (it.op == UI_SYS_OP_END) {
            if (depth > 0u) stack[depth--] = nil;
            continue;
        }
        if (it.op == UI_SYS_OP_SEPARATOR) {
            [menu addItem:[NSMenuItem separatorItem]];
            continue;
        }
        NSString *name = sys_nsstring(it.title);
        if (it.op == UI_SYS_OP_SUBMENU || it.op == UI_SYS_OP_HELP) {
            if (depth == UI_SYS_MENU_DEPTH) break;
            NSMenuItem *holder = [[NSMenuItem alloc] initWithTitle:name action:NULL keyEquivalent:@""];
            NSMenu *sub = [[NSMenu alloc] initWithTitle:name];
            holder.submenu = sub;
            [menu addItem:holder];
            if (bar && it.op == UI_SYS_OP_HELP) NSApp.helpMenu = sub;
            stack[++depth] = sub;
            continue;
        }
        if (it.op == UI_SYS_OP_ROLE) {
            UiSysRole role = sys_role(it.role);
            NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:name action:role.action
                                                   keyEquivalent:[NSString stringWithUTF8String:role.key]];
            item.keyEquivalentModifierMask = role.mods;
            if (it.role == UI_SYS_ROLE_QUIT) item.target = g_app_delegate;
            if (it.role == UI_SYS_ROLE_SERVICES) {
                item.submenu = [[NSMenu alloc] initWithTitle:name];
                if (bar) NSApp.servicesMenu = item.submenu;
            }
            [menu addItem:item];
            if (bar && it.role == UI_SYS_ROLE_COPY) g_edit_menu = menu;
            if (bar && it.role == UI_SYS_ROLE_MINIMIZE) [NSApp setWindowsMenu:menu];
            if (bar && it.role == UI_SYS_ROLE_CLOSE) {
                g_close_menu_item = item;
                g_close_menu_app_title = true;
            }
            continue;
        }
        NSString *key = @"";
        if (it.key != 0u) {
            // As for Close above: an uppercase letter with Shift matches real and synthetic keys.
            unichar c = (unichar)it.key;
            if ((it.mods & UI_MOD_SHIFT) != 0u && c >= 'a' && c <= 'z') c = (unichar)(c - 'a' + 'A');
            key = [NSString stringWithCharacters:&c length:1];
        }
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:name action:@selector(choose:) keyEquivalent:key];
        item.keyEquivalentModifierMask = sys_modifiers(it.mods);
        item.target = target;
        item.representedObject = target;
        item.tag = (NSInteger)it.id;
        item.state = (it.flags & UI_SYS_ITEM_CHECKED) != 0u ? NSControlStateValueOn : NSControlStateValueOff;
        if ((it.flags & UI_SYS_ITEM_ENABLED) == 0u) [target.disabled addIndex:(NSUInteger)it.id];
        if (it.symbol.len > 0u) {
            item.image = [NSImage imageWithSystemSymbolName:sys_nsstring(it.symbol) accessibilityDescription:nil];
        }
        [menu addItem:item];
    }
    return stack[0];
}

static UiSysMenuTarget *sys_menu_target(uint32_t key, uint32_t rev) {
    UiSysMenuTarget *t = [[UiSysMenuTarget alloc] init];
    t.key = key;
    t.rev = rev;
    t.disabled = [NSMutableIndexSet indexSet];
    return t;
}

// Runs the app's own item in `menu` that `e` chooses. menu_bar_perform_key skips the Edit menu so
// that Copy and Paste reach Blood's fields; the app's items there must work all the same.
static bool sys_perform_app_item(NSMenu *menu, NSEvent *e) {
    const NSEventModifierFlags mask = NSEventModifierFlagCommand | NSEventModifierFlagShift |
                                      NSEventModifierFlagOption | NSEventModifierFlagControl;
    NSString *typed = e.charactersIgnoringModifiers.lowercaseString;
    for (NSMenuItem *item in menu.itemArray) {
        if (item.submenu) {
            if (sys_perform_app_item(item.submenu, e)) return true;
            continue;
        }
        if (![item.representedObject isKindOfClass:[UiSysMenuTarget class]] || item.keyEquivalent.length == 0) continue;
        // "?" and its like need Shift to be typed at all, so only a letter tells Cmd from Cmd+Shift.
        unichar first = [item.keyEquivalent.lowercaseString characterAtIndex:0];
        bool letter = first >= 'a' && first <= 'z';
        NSEventModifierFlags ignore = letter ? 0 : NSEventModifierFlagShift;
        if ((item.keyEquivalentModifierMask & ~ignore) != (e.modifierFlags & mask & ~ignore)) continue;
        if (![item.keyEquivalent.lowercaseString isEqualToString:typed]) continue;
        UiSysMenuTarget *t = (UiSysMenuTarget *)item.representedObject;
        if ([t validateMenuItem:item]) [t choose:item];
        return true;
    }
    return false;
}

static uint64_t sys_set_menu_bar(const uint8_t *data, uint64_t len) {
    ensure_app_initialized([[NSProcessInfo processInfo] processName]);
    g_edit_menu = nil;
    g_close_menu_item = nil;
    g_close_menu_app_title = false;
    g_close_menu_tabbed = false;
    g_close_menu_desired = false;
    if (len == 0u) {
        build_native_menus(g_app_delegate, g_app_title);
    } else {
        UiSysReader r = ui_sys_reader(data, len);
        uint32_t rev = ui_sys_u32(&r);
        NSMenu *bar = sys_build_menu(&r, sys_menu_target(UI_SYS_MENU_BAR, rev), @"", true);
        [NSApp setMainMenu:bar];
    }
    sync_close_menu_for_key_window(nil);
    return 1u;
}

static uint64_t sys_set_status_item(const uint8_t *data, uint64_t len) {
    if (len == 0u) {
        if (g_sys_status) [[NSStatusBar systemStatusBar] removeStatusItem:g_sys_status];
        g_sys_status = nil;
        return 1u;
    }
    ensure_app_initialized([[NSProcessInfo processInfo] processName]);
    UiSysReader r = ui_sys_reader(data, len);
    uint32_t rev = ui_sys_u32(&r);
    NSString *symbol = sys_nsstring(ui_sys_str(&r));
    NSString *title = sys_nsstring(ui_sys_str(&r));
    NSString *tip = sys_nsstring(ui_sys_str(&r));
    if (!g_sys_status) g_sys_status = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    NSImage *image = symbol.length > 0
        ? [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:(title.length > 0 ? title : nil)] : nil;
    image.template = YES;
    g_sys_status.button.image = image;
    g_sys_status.button.title = image ? @"" : title;
    g_sys_status.button.toolTip = tip.length > 0 ? tip : nil;
    g_sys_status.menu = r.at == r.end ? nil : sys_build_menu(&r, sys_menu_target(UI_SYS_STATUS_ITEM, rev), @"", false);
    return 1u;
}

// A menu or a drag swallows the button's release. Without one Blood's view would keep the pointer.
static void sys_release_buttons(uint64_t host) {
    BORROW_SHELL(s, host);
    if (!s || !s->metal_view || !s->window) return;
    NSPoint pt = [s->metal_view convertPoint:s->window.mouseLocationOutsideOfEventStream fromView:nil];
    double inv_ui = s->ui_scale > 0.0f ? 1.0 / (double)s->ui_scale : 1.0;
    const uint8_t held[3] = { s->left_drag_owner, s->right_drag_owner, s->middle_drag_owner };
    const uint32_t buttons[3] = { UI_BUTTON_LEFT, UI_BUTTON_RIGHT, UI_BUTTON_MIDDLE };
    for (int i = 0; i < 3; i++) {
        if (held[i] != 1u) continue;
        inbox_push(s, (HostEvent){
            .kind = UI_INBOX_EV_UP,
            .mods = buttons[i] << UI_BUTTON_SHIFT,
            .a = (int32_t)lround(pt.x * inv_ui * 16.0),
            .b = (int32_t)lround(pt.y * inv_ui * 16.0),
            .t_ns = shell_now_ns(s),
        });
    }
    shell_clear_pointer_latch(s);
}

static uint64_t sys_popup(uint64_t host, const uint8_t *data, uint64_t len) {
    if (len == 0u) return 0u;
    NSView *view = nil;
    float scale = 1.0f;
    {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->metal_view) return 0u;
        view = s->metal_view;
        scale = s->ui_scale > 0.0f ? s->ui_scale : 1.0f;
    }
    UiSysReader r = ui_sys_reader(data, len);
    uint32_t rev = ui_sys_u32(&r);
    float x = ui_sys_f32(&r);
    float y = ui_sys_f32(&r);
    NSMenu *menu = sys_build_menu(&r, sys_menu_target(UI_SYS_POPUP_MENU, rev), @"", false);
    // AppKit tracks a menu in a loop of its own. Opened from the main queue it runs inside the
    // shell's event wait, where a frame can still be drawn, and not inside Blood's update.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (view.window) {
            bool was = tl_live_poll.in_appkit_send;
            tl_live_poll.in_appkit_send = true;
            [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(x * scale, y * scale) inView:view];
            tl_live_poll.in_appkit_send = was;
            sys_release_buttons(host);
        }
        // After the chosen item's action, whichever side of the call above AppKit sends it on.
        dispatch_async(dispatch_get_main_queue(), ^{ (void)ui_system_emit_popup_closed(rev); });
    });
    return 1u;
}

// ---- What the system asks apps to look like ----

@interface UiSysObserver : NSObject
@end

static void sys_keyboard_moved(NSWindow *win);

static UiSysObserver *g_sys_observer = nil;
static uint32_t       g_sys_look = 0u;

static uint32_t sys_look_now(void) {
    uint32_t bits = 0u;
    if (g_app_inited) {
        NSAppearanceName best = [NSApp.effectiveAppearance
            bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
        if ([best isEqualToString:NSAppearanceNameDarkAqua]) bits |= UI_LOOK_DARK;
    } else {
        // Before the first window, without making the process an app: the user's own setting.
        NSString *style = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleInterfaceStyle"];
        if ([style caseInsensitiveCompare:@"Dark"] == NSOrderedSame && style != nil) bits |= UI_LOOK_DARK;
    }
    NSWorkspace *ws = [NSWorkspace sharedWorkspace];
    if (ws.accessibilityDisplayShouldReduceMotion) bits |= UI_LOOK_REDUCE_MOTION;
    if (ws.accessibilityDisplayShouldIncreaseContrast) bits |= UI_LOOK_MORE_CONTRAST;
    if (ws.accessibilityDisplayShouldReduceTransparency) bits |= UI_LOOK_LESS_CLEAR;
    return bits;
}

@implementation UiSysObserver
- (void)lookMayHaveChanged {
    uint32_t bits = sys_look_now();
    if (bits == g_sys_look) return;
    g_sys_look = bits;
    (void)ui_system_emit_appearance(bits);
}
- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object change:(NSDictionary *)change context:(void *)ctx {
    (void)change; (void)ctx;
    if ([path isEqualToString:@"firstResponder"]) sys_keyboard_moved((NSWindow *)object);
    else [self lookMayHaveChanged];
}
- (void)displayOptionsChanged:(NSNotification *)n {
    (void)n;
    [self lookMayHaveChanged];
}
@end

// Called once by ensure_app_initialized, after launching.
static void sys_start(void) {
    if (g_sys_observer) return;
    g_sys_look = sys_look_now();
    g_sys_observer = [[UiSysObserver alloc] init];
    [NSApp addObserver:g_sys_observer forKeyPath:@"effectiveAppearance" options:0 context:NULL];
    [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:g_sys_observer
                                                           selector:@selector(displayOptionsChanged:)
                                                               name:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                                                             object:nil];
}

static bool ui_system_platform_look(uint32_t *bits_out) {
    @autoreleasepool {
        *bits_out = sys_look_now();
    }
    return true;
}

// When the user last did something in one of the app's windows, by the clock of NSEvent.timestamp.
static NSTimeInterval g_sys_last_input = 0.0;

static void sys_note_input(NSEvent *e) {
    if (!e) return;
    switch (e.type) {
        case NSEventTypeKeyDown: case NSEventTypeLeftMouseDown: case NSEventTypeRightMouseDown:
        case NSEventTypeOtherMouseDown: case NSEventTypeScrollWheel: case NSEventTypeMouseMoved:
        case NSEventTypeLeftMouseDragged:
            g_sys_last_input = [NSProcessInfo processInfo].systemUptime;
            break;
        default:
            break;
    }
}

static bool ui_system_platform_idle(uint32_t *ms_out) {
    NSTimeInterval now = [NSProcessInfo processInfo].systemUptime;
    if (g_sys_last_input == 0.0) g_sys_last_input = now;
    double ms = (now - g_sys_last_input) * 1000.0;
    *ms_out = ms <= 0.0 ? 0u : (ms >= 4.0e9 ? 4000000000u : (uint32_t)ms);
    return true;
}

// ---- Links and files opened with the app ----

@implementation UiAppDelegate (UiSystem)
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls {
    (void)app;
    for (NSURL *url in urls) {
        const char *text = url.isFileURL ? url.fileSystemRepresentation : url.absoluteString.UTF8String;
        if (text) (void)ui_system_emit_open(url.isFileURL, (const uint8_t *)text, strlen(text));
    }
}
@end

// Any thread. Gives every window one UI_EV_SYSTEM, so whichever is waited on returns.
static bool sys_visit_wake(void *ptr, void *ctx) {
    MacShell *s = (MacShell *)ptr;
    (void)ctx;
    if (s->headless || s->handle == 0uLL) return false;
    pthread_mutex_lock(&s->mu);
    bool queued = ui_shell_core_is_closing(&s->core);
    for (uint32_t i = s->inbox_head; i != s->inbox_tail && !queued; i = (i + 1u) % INBOX_CAP) {
        queued = s->inbox[i].kind == UI_EV_SYSTEM;
    }
    if (!queued) (void)inbox_push_locked(s, (HostEvent){ .kind = UI_EV_SYSTEM, .t_ns = shell_now_ns(s) });
    pthread_mutex_unlock(&s->mu);
    return false;
}

static void ui_system_platform_wake(void) {
    (void)ui_host_table_for_each(&g_shells, sys_visit_wake, NULL);
    post_wakeup_event();
}

// ---- Files dropped on a window, and dragged out of one ----

static void sys_push_drop(uint64_t host, NSView *view, NSPoint win_pt, uint32_t mods) {
    {
        BORROW_SHELL(s, host);
        if (!s) return;
        double inv_ui = s->ui_scale > 0.0f ? 1.0 / (double)s->ui_scale : 1.0;
        NSPoint pt = [view convertPoint:win_pt fromView:nil];
        inbox_push(s, (HostEvent){
            .kind = UI_EV_DROP,
            .mods = mods,
            .a = (int32_t)lround(pt.x * inv_ui * 16.0),
            .b = (int32_t)lround(pt.y * inv_ui * 16.0),
            .t_ns = shell_now_ns(s),
        });
    }
    post_wakeup_event();
}

@interface UiMetalView (UiSystem) <NSDraggingSource>
@end

@implementation UiMetalView (UiSystem)
// Blood answers a turn later whether the view at the pointer takes the files; AppKit asks again
// all the time while a drag is over the window, moving or not.
- (NSDragOperation)sysOver:(id<NSDraggingInfo>)info {
    sys_push_drop(self.shellHandle, self, info.draggingLocation, UI_DROP_OVER);
    BORROW_SHELL(s, self.shellHandle);
    return s && s->drop_takes ? NSDragOperationCopy : NSDragOperationNone;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info { return [self sysOver:info]; }
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info { return [self sysOver:info]; }
- (void)draggingExited:(id<NSDraggingInfo>)info {
    sys_push_drop(self.shellHandle, self, info ? info.draggingLocation : NSZeroPoint, UI_DROP_LEAVE);
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    NSArray *urls = [info.draggingPasteboard readObjectsForClasses:@[ [NSURL class] ]
                                                           options:@{ NSPasteboardURLReadingFileURLsOnlyKey : @YES }];
    uint32_t count = 0u, token = 0u;
    UiSysStr *paths = calloc(urls.count > 0 ? urls.count : 1u, sizeof(*paths));
    if (paths) {
        for (NSURL *url in urls) {
            // A file reference URL names an inode; its path is what the app can open.
            const char *path = (url.filePathURL ? url.filePathURL : url).fileSystemRepresentation;
            size_t n = path ? strlen(path) : 0u;
            if (n > 0u && n <= UI_SYS_MAX_BYTES) paths[count++] = (UiSysStr){ .ptr = (const uint8_t *)path, .len = (uint32_t)n };
        }
        token = ui_system_put_drop(self.shellHandle, paths, count);
        free(paths);
    }
    sys_push_drop(self.shellHandle, self, info.draggingLocation, token != 0u ? (UI_DROP_FILES | token << 8) : UI_DROP_LEAVE);
    return token != 0u;
}

- (NSDragOperation)draggingSession:(NSDraggingSession *)session
    sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)session; (void)context;
    return NSDragOperationCopy;
}
- (void)draggingSession:(NSDraggingSession *)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)op {
    (void)session; (void)point;
    uint32_t drag_id = 0u;
    {
        BORROW_SHELL(s, self.shellHandle);
        if (s) drag_id = s->drag_id;
    }
    sys_release_buttons(self.shellHandle);
    (void)ui_system_emit_drag_ended(drag_id, op != NSDragOperationNone);
}
@end

// One file the receiver of a drag may ask for. The provider keeps it alive as its userInfo.
@interface UiSysPromise : NSObject <NSFilePromiseProviderDelegate>
@property(nonatomic) uint32_t dragId;
@property(nonatomic, copy) NSString *name;
@end

typedef void (^UiSysWritten)(NSError *);
static NSMutableDictionary<NSNumber *, UiSysWritten> *g_sys_writes = nil; // guarded by its class
static uint32_t g_sys_write_token = 0u;

static NSError *sys_write_error(void) {
    return [NSError errorWithDomain:NSCocoaErrorDomain code:NSFileWriteUnknownError userInfo:nil];
}

static bool sys_file_done(uint32_t token, bool ok) {
    UiSysWritten done = nil;
    @synchronized([UiSysPromise class]) {
        done = g_sys_writes[@(token)];
        [g_sys_writes removeObjectForKey:@(token)];
    }
    if (!done) return false;
    done(ok ? nil : sys_write_error());
    return true;
}

@implementation UiSysPromise
- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)provider fileNameForType:(NSString *)type {
    (void)provider; (void)type;
    return self.name;
}
- (NSOperationQueue *)operationQueueForFilePromiseProvider:(NSFilePromiseProvider *)provider {
    (void)provider;
    static NSOperationQueue *queue = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ queue = [[NSOperationQueue alloc] init]; });
    return queue;
}
// Not on the main thread. The receiver waits for `written`, which finish_file calls.
- (void)filePromiseProvider:(NSFilePromiseProvider *)provider
          writePromiseToURL:(NSURL *)url
          completionHandler:(void (^)(NSError *))written {
    (void)provider;
    uint32_t token = 0u;
    @synchronized([UiSysPromise class]) {
        if (!g_sys_writes) g_sys_writes = [NSMutableDictionary dictionary];
        token = ++g_sys_write_token;
        g_sys_writes[@(token)] = [written copy];
    }
    const char *path = url.fileSystemRepresentation;
    if (!path || !ui_system_emit_file_wanted(self.dragId, token, (const uint8_t *)path, strlen(path))) {
        (void)sys_file_done(token, false);
    }
}
@end

static uint64_t sys_drag_file(uint64_t host, const uint8_t *data, uint64_t len) {
    UiSysReader r = ui_sys_reader(data, len);
    uint32_t drag_id = ui_sys_u32(&r);
    NSString *name = sys_nsstring(ui_sys_str(&r));
    NSString *type = sys_nsstring(ui_sys_str(&r));
    NSEvent *e = [NSApp currentEvent];
    if (!e || ([NSEvent pressedMouseButtons] & 1u) == 0u) return 0u;
    if (e.type != NSEventTypeLeftMouseDragged && e.type != NSEventTypeLeftMouseDown) return 0u;
    UTType *ut = [UTType typeWithIdentifier:type];
    if (!ut) return 0u;
    NSView *view = nil;
    {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->metal_view || e.window != s->window) return 0u;
        view = s->metal_view;
        s->drag_id = drag_id;
    }
    UiSysPromise *promise = [[UiSysPromise alloc] init];
    promise.dragId = drag_id;
    promise.name = name;
    NSFilePromiseProvider *provider = [[NSFilePromiseProvider alloc] initWithFileType:type delegate:promise];
    provider.userInfo = promise;
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:provider];
    NSPoint pt = [view convertPoint:e.locationInWindow fromView:nil];
    [item setDraggingFrame:NSMakeRect(pt.x - 16.0, pt.y - 16.0, 32.0, 32.0)
                  contents:[[NSWorkspace sharedWorkspace] iconForContentType:ut]];
    return [view beginDraggingSessionWithItems:@[ item ] event:e source:(UiMetalView *)view] ? 1u : 0u;
}

// ---- Native views in `View.surface` slots ----

// Holds the app's view and cuts it at the slot's clip.
@interface UiSurfaceBox : NSView
@property(nonatomic, strong) NSView *content;
@end

@implementation UiSurfaceBox
- (BOOL)isFlipped { return YES; }
@end

static void sys_drop_keyboard(MacShell *s, NSView *leaving) {
    NSResponder *fr = s->window.firstResponder;
    if ([fr isKindOfClass:[NSView class]] && [(NSView *)fr isDescendantOf:leaving]) {
        [s->window makeFirstResponder:s->metal_view];
    }
}

static void sys_place(MacShell *s, UiSurfaceBox *box, const UiSysSurface *sf) {
    NSView *root = s->window.contentView;
    double k = s->ui_scale > 0.0f ? (double)s->ui_scale : 1.0;
    NSRect full = NSMakeRect(sf->rect[0] * k, sf->rect[1] * k, sf->rect[2] * k, sf->rect[3] * k);
    NSRect seen = full;
    if ((sf->flags & UI_SYS_SURFACE_CLIPPED) != 0u) {
        seen = NSIntersectionRect(full, NSMakeRect(sf->clip[0] * k, sf->clip[1] * k, sf->clip[2] * k, sf->clip[3] * k));
    }
    bool show = (sf->flags & UI_SYS_SURFACE_VISIBLE) != 0u && seen.size.width > 0.0 && seen.size.height > 0.0;
    if (!show) {
        if (!box.isHidden) {
            sys_drop_keyboard(s, box);
            box.hidden = YES;
        }
        return;
    }
    // Blood counts from the top, the window's content view from the bottom.
    NSRect outer = NSMakeRect(seen.origin.x, root.bounds.size.height - NSMaxY(seen), seen.size.width, seen.size.height);
    outer = [root backingAlignedRect:outer options:NSAlignAllEdgesNearest];
    NSRect inner = NSMakeRect(full.origin.x - seen.origin.x, full.origin.y - seen.origin.y, full.size.width, full.size.height);
    if (!NSEqualRects(box.frame, outer)) box.frame = outer;
    if (!NSEqualRects(box.content.frame, inner)) box.content.frame = inner;
    box.layer.cornerRadius = NSEqualRects(seen, full) ? (CGFloat)(sf->radius * k) : 0.0;
    if (box.isHidden) box.hidden = NO;
}

// Runs just before the frame that moves the slots is presented, so both reach the screen in one
// Core Animation transaction. Answers 1 when every visible slot has a view of the app's in it.
static uint64_t sys_set_surfaces(uint64_t host, const uint8_t *data, uint64_t len) {
    BORROW_SHELL(s, host);
    if (!s || s->headless || !s->window || !s->metal_view) return 0u;
    uint64_t all = 1u;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    NSMutableSet<NSNumber *> *listed = [NSMutableSet set];
    UiSysReader r = ui_sys_reader(data, len);
    UiSysSurface sf;
    while (ui_sys_surface(&r, &sf)) {
        [listed addObject:@(sf.slot)];
        s->surface_places[@(sf.slot)] = [NSData dataWithBytes:&sf length:sizeof(sf)];
        UiSurfaceBox *box = (UiSurfaceBox *)s->surface_boxes[@(sf.slot)];
        if (box) sys_place(s, box, &sf);
        else if ((sf.flags & UI_SYS_SURFACE_VISIBLE) != 0u) all = 0u;
    }
    for (NSNumber *slot in s->surface_places.allKeys) {
        if (![listed containsObject:slot]) [s->surface_places removeObjectForKey:slot];
    }
    for (NSNumber *slot in s->surface_boxes) {
        if ([listed containsObject:slot]) continue;
        UiSurfaceBox *box = (UiSurfaceBox *)s->surface_boxes[slot];
        if (!box.isHidden) {
            sys_drop_keyboard(s, box);
            box.hidden = YES;
        }
    }
    [CATransaction commit];
    return all;
}

// Tells Blood that the keyboard went into a slot's view or out of it, however that came about: a
// click, Tab, VoiceOver, or blood_ui_system_set.
static void sys_keyboard_moved(NSWindow *win) {
    uint32_t was = 0u, now = 0u;
    uint64_t host = 0uLL;
    {
        MacShell *s __attribute__((cleanup(shell_borrow_cleanup))) = borrow_shell_for_nswindow(win, &host);
        if (!s) return;
        NSResponder *fr = win.firstResponder;
        if ([fr isKindOfClass:[NSView class]]) {
            for (NSNumber *slot in s->surface_boxes) {
                if ([(NSView *)fr isDescendantOf:s->surface_boxes[slot]]) now = slot.unsignedIntValue + 1u;
            }
        }
        was = s->surface_keys;
        s->surface_keys = now;
    }
    if (was == now) return;
    if (was != 0u) (void)ui_system_emit_surface(host, was - 1u, false);
    if (now != 0u) (void)ui_system_emit_surface(host, now - 1u, true);
}

static void sys_watch_surfaces(MacShell *s) {
    if (s->surface_watched || !g_sys_observer) return;
    [s->window addObserver:g_sys_observer forKeyPath:@"firstResponder" options:0 context:NULL];
    s->surface_watched = true;
}

static void sys_unwatch_surfaces(MacShell *s) {
    if (!s->surface_watched) return;
    [s->window removeObserver:g_sys_observer forKeyPath:@"firstResponder"];
    s->surface_watched = false;
}

// Puts `view` (an NSView, retained until replaced or the window closes) into `View.surface` slot
// `slot` of `host`; NULL takes it out. The host moves, clips, hides and shows it from then on,
// under menus Blood draws. Returns 1 on success.
uint64_t blood_mac_surface_attach(uint64_t host, uint32_t slot, void *view) {
    if (![NSThread isMainThread]) return 0u;
    @autoreleasepool {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->window || !s->metal_view) return 0u;
        if (!s->surface_boxes) return 0u;
        UiSurfaceBox *old = (UiSurfaceBox *)s->surface_boxes[@(slot)];
        NSView *content = (__bridge NSView *)view;
        if (content != nil && ![content isKindOfClass:[NSView class]]) return 0u;
        if (old) {
            if (old.content == content) return 1u;
            sys_drop_keyboard(s, old);
            [old.content removeFromSuperview];
            [old removeFromSuperview];
            [s->surface_boxes removeObjectForKey:@(slot)];
        }
        if (!content) return old ? 1u : 0u;
        UiSurfaceBox *box = [[UiSurfaceBox alloc] initWithFrame:NSZeroRect];
        box.wantsLayer = YES;
        box.layer.masksToBounds = YES;
        box.autoresizingMask = NSViewMinYMargin;
        box.hidden = YES;
        box.content = content;
        [box addSubview:content];
        [s->window.contentView addSubview:box positioned:NSWindowAbove relativeTo:s->metal_view];
        // The page's own element for the slot has the view as its child; not a second time here.
        [s->window.contentView setAccessibilityChildren:@[ s->metal_view ]];
        s->surface_boxes[@(slot)] = box;
        sys_watch_surfaces(s);
        UiSysSurface sf;
        NSData *place = s->surface_places[@(slot)];
        if (place.length == sizeof(sf)) {
            [place getBytes:&sf length:sizeof(sf)];
            sys_place(s, box, &sf);
        }
        return 1u;
    }
}

// For a11y_mac.m: the view in a slot, while it shows.
static void *sys_a11y_embed(void *ctx, uint32_t slot) {
    MacShell *s = (MacShell *)ctx;
    if (!s || ![NSThread isMainThread]) return NULL;
    UiSurfaceBox *box = (UiSurfaceBox *)s->surface_boxes[@(slot)];
    return box && !box.isHidden ? (__bridge void *)box : NULL;
}

static NSView *sys_first_taker(NSView *view) {
    if (!view || view.isHidden) return nil;
    // A scroll view takes the keyboard itself, but the text in it is what was meant.
    if ([view isKindOfClass:[NSScrollView class]]) {
        NSView *inner = sys_first_taker(((NSScrollView *)view).documentView);
        if (inner) return inner;
    }
    if (view.acceptsFirstResponder) return view;
    for (NSView *sub in view.subviews) {
        NSView *hit = sys_first_taker(sub);
        if (hit) return hit;
    }
    return nil;
}

static uint64_t sys_focus_surface(uint64_t host, const uint8_t *data, uint64_t len) {
    NSWindow *win = nil;
    NSView *to = nil;
    {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->window) return 0u;
        win = s->window;
        if (len == 0u) {
            to = s->metal_view;
        } else {
            UiSysReader r = ui_sys_reader(data, len);
            to = sys_first_taker(((UiSurfaceBox *)s->surface_boxes[@(ui_sys_u32(&r))]).content);
        }
    }
    if (!to) return 0u;
    NSResponder *fr = win.firstResponder;
    if ([fr isKindOfClass:[NSView class]] && [(NSView *)fr isDescendantOf:to]) return 1u;
    return [win makeFirstResponder:to] ? 1u : 0u;
}

// For a native view that got Tab or Shift+Tab: gives the keyboard back to Blood and has it handle
// the key, so that focus goes on from the slot's place in the page.
uint64_t blood_mac_surface_tab(uint64_t host, uint32_t backwards) {
    if (![NSThread isMainThread]) return 0u;
    if (sys_focus_surface(host, NULL, 0u) == 0u) return 0u;
    return blood_ui_post_event(host, UI_INBOX_EV_KEY, backwards ? UI_MOD_SHIFT : 0u, UI_KEY_TAB, 48);
}

// ---- Window frames kept between runs ----

// Puts the window where the user left it, and keeps the place from now on, under `name` in the
// program's own settings. Answers the content size in Blood's points.
static uint64_t sys_frame_name(uint64_t host, const uint8_t *data, uint64_t len) {
    UiSysReader r = ui_sys_reader(data, len);
    NSString *name = sys_nsstring(ui_sys_str(&r));
    NSWindow *win = nil;
    double k = 1.0;
    {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->window || s->is_panel) return 0u;
        win = s->window;
        if (s->ui_scale > 0.0f) k = (double)s->ui_scale;
    }
    (void)[win setFrameUsingName:name];
    if (![win setFrameAutosaveName:name]) return 0u;
    NSSize size = [win contentRectForFrameRect:win.frame].size;
    return (uint64_t)lround(size.width / k) << 32 | (uint64_t)lround(size.height / k);
}

// ---- Messages from Blood ----

static uint64_t sys_accept_files(uint64_t host, bool accept) {
    BORROW_SHELL(s, host);
    if (!s || s->headless || !s->metal_view) return 0u;
    s->drop_takes = false;
    if (accept) [s->metal_view registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    else [s->metal_view unregisterDraggedTypes];
    return 1u;
}

static uint64_t ui_system_platform_frame_times(uint64_t host, uint8_t *out, uint64_t cap) {
    BORROW_SHELL(s, host);
    return s && s->metal ? ui_metal_frame_times_take(s->metal, out, cap) : 0u;
}

static uint64_t ui_system_platform_set(uint64_t host, uint32_t key, const uint8_t *data, uint64_t len) {
    if (key == UI_SYS_FILE_DONE) {
        UiSysReader r = ui_sys_reader(data, len);
        uint32_t token = ui_sys_u32(&r);
        return sys_file_done(token, ui_sys_u8(&r) == 1u) ? 1u : 0u;
    }
    if (key == UI_SYS_FIELD_TEXT) {
        BORROW_SHELL(s, host);
        if (!s) return 0u;
        pthread_mutex_lock(&s->mu);
        ui_ime_doc_set(&s->ime_doc, data, (size_t)len);
        pthread_mutex_unlock(&s->mu);
        return 1u;
    }
    if (![NSThread isMainThread]) return 0u;
    @autoreleasepool {
        switch (key) {
            case UI_SYS_MENU_BAR:      return sys_set_menu_bar(data, len);
            case UI_SYS_STATUS_ITEM:   return sys_set_status_item(data, len);
            case UI_SYS_POPUP_MENU:    return sys_popup(host, data, len);
            case UI_SYS_ACCEPT_FILES:  return sys_accept_files(host, len == 1u && data[0] == 1u);
            case UI_SYS_DROP_VERDICT: {
                BORROW_SHELL(s, host);
                if (!s) return 0u;
                s->drop_takes = len == 1u && data[0] == 1u;
                return 1u;
            }
            case UI_SYS_FRAME_LOG: {
                BORROW_SHELL(s, host);
                if (!s || !s->metal || s->headless) return 0u;
                ui_metal_frame_times_start(s->metal, len == 1u && data[0] == 1u);
                return 1u;
            }
            case UI_SYS_SURFACES:      return sys_set_surfaces(host, data, len);
            case UI_SYS_FRAME_NAME:    return sys_frame_name(host, data, len);
            case UI_SYS_FOCUS_SURFACE: return sys_focus_surface(host, data, len);
            case UI_SYS_DRAG_FILE:     return len > 0u ? sys_drag_file(host, data, len) : 0u;
            default:                   return 0u;
        }
    }
}
