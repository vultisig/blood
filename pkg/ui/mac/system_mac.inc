// The macOS half of ../ui_system.h, included once by shell_mac.m after everything it uses there.
// Main thread only, but for what says otherwise.

// ---- The app's menus ----

// Target of the app's items in one built menu. Every such item holds it as representedObject,
// since NSMenuItem.target is weak.
@interface UiSysMenuTarget : NSObject <NSMenuItemValidation>
@property(nonatomic) uint32_t key;
@property(nonatomic) uint32_t rev;
@property(nonatomic, strong) NSMutableIndexSet *disabled;
@property(nonatomic, weak) NSMenuItem *at_point; // a pop-up menu opens with it at its point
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
        // The system finds it by its identifier.
        case UI_SYS_ROLE_IMPORT:       return (UiSysRole){ NULL, "", 0 };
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
            if (it.role == UI_SYS_ROLE_IMPORT) item.identifier = NSMenuItemImportFromDeviceIdentifier;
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
        if ((it.flags & UI_SYS_ITEM_AT_POINT) != 0u && depth == 0u && !target.at_point) target.at_point = item;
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
    START_STEP("the app's own menus are asked for");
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
    UiSysMenuTarget *target = sys_menu_target(UI_SYS_POPUP_MENU, rev);
    NSMenu *menu = sys_build_menu(&r, target, @"", false);
    // AppKit tracks a menu in a loop of its own. Opened from the main queue it runs inside the
    // shell's event wait, where a frame can still be drawn, and not inside Blood's update.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (view.window) {
            bool was = tl_live_poll.in_appkit_send;
            tl_live_poll.in_appkit_send = true;
            [menu popUpMenuPositioningItem:target.at_point atLocation:NSMakePoint(x * scale, y * scale) inView:view];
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

static bool sys_visit_countdowns(void *ptr, void *ctx) {
    (void)ctx;
    sys_make_countdowns((MacShell *)ptr);
    return false;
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
- (void)clockMoved:(NSNotification *)n {
    (void)n;
    (void)ui_host_table_for_each(&g_shells, sys_visit_countdowns, NULL);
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
    [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:g_sys_observer selector:@selector(clockMoved:) name:NSWorkspaceDidWakeNotification object:nil];
    [[NSNotificationCenter defaultCenter] addObserver:g_sys_observer selector:@selector(clockMoved:) name:NSSystemClockDidChangeNotification object:nil];
}

static bool ui_system_platform_look(uint32_t *bits_out) {
    // Asked before a window opens: the earliest that Blood runs at all.
    ui_metal_begin_early();
    START_STEP("the app's first question");
    @autoreleasepool {
        *bits_out = sys_look_now();
    }
    START_STEP("the system's look, asked by the app");
    return true;
}

// When the user last did something in one of the app's windows, by the clock of NSEvent.timestamp.
static NSTimeInterval g_sys_last_input = 0.0;
// The press or the motion with the left button that came last, until it is let go: a drag out of the window
// begins with it. Not [NSApp currentEvent], which is as often the shell's own wake-up.
static NSEvent *g_sys_press = nil;

static void sys_note_input(NSEvent *e) {
    if (!e) return;
    if (e.type == NSEventTypeLeftMouseDown || e.type == NSEventTypeLeftMouseDragged) g_sys_press = e;
    if (e.type == NSEventTypeLeftMouseUp || e.type == NSEventTypeMouseMoved) g_sys_press = nil;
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

// Whether the point lies on something that lets no input through to the page, as Blood last drew it.
static bool sys_under_sheet(MacShell *s, NSPoint win_pt) {
    NSView *page = s->metal_view;
    if (!page) return false;
    double k = s->ui_scale > 0.0f ? (double)s->ui_scale : 1.0;
    NSPoint pt = [page convertPoint:win_pt fromView:nil];
    double x = pt.x / k, y = pt.y / k;
    bool under = false;
    pthread_mutex_lock(&s->mu);
    const UiOverlayRect *rects = shell_overlay_rects_locked(s);
    for (uint32_t i = 0u; s->overlay_hits_explicit && i < s->overlay_hits_blocking; i++) {
        UiOverlayRect r = rects[i];
        if (x >= (double)r.x && y >= (double)r.y && x <= (double)r.x + (double)r.w && y <= (double)r.y + (double)r.h) { under = true; break; }
    }
    pthread_mutex_unlock(&s->mu);
    return under;
}

// Picture data a pasteboard can hold, the formats as made before the one AppKit converts to.
static NSArray<NSString *> *sys_picture_types(void) {
    static NSArray<NSString *> *types = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        types = @[ @"public.png", @"public.jpeg", @"public.heic", @"public.heif",
                   @"org.webmproject.webp", @"com.compuserve.gif", @"public.tiff" ];
    });
    return types;
}

// The view answers for no picture from the import menu (an iPhone's camera): NSResponder's own
// answer sends the question on to the window and to a responder an app put behind it.
static uint8_t sys_accepts(uint64_t host) {
    BORROW_SHELL(s, host);
    return s ? s->accepts : 0u;
}

@interface UiSysPromise : NSObject <NSFilePromiseProviderDelegate>
@property(nonatomic) uint32_t dragId;
@property(nonatomic, copy) NSString *name;
@property(nonatomic) bool isPicture;
@property(atomic, strong) NSData *picture; // of a drag_picture; its bytes are wiped with it
@property(atomic) bool written;
@property(nonatomic) bool ended;
@property(nonatomic, strong) NSPasteboard *board;
@property(nonatomic) NSInteger boardChange;
- (void)letGo;
@end

static UiSysPromise *g_sys_dragged = nil; // the drag going on; main thread

@interface UiMetalView (UiSystem) <NSDraggingSource>
@end

@implementation UiMetalView (UiSystem)
// Whether the drag counts as pictures. A file is a file, unless the window takes none.
- (BOOL)sysPictures:(id<NSDraggingInfo>)info {
    uint8_t takes = sys_accepts(self.shellHandle);
    if ((takes & UI_SYS_TAKES_PICTURES) == 0u) return NO;
    NSPasteboard *board = info.draggingPasteboard;
    if ((takes & UI_SYS_TAKES_FILES) != 0u && [board availableTypeFromArray:@[ NSPasteboardTypeFileURL ]]) return NO;
    return [board availableTypeFromArray:sys_picture_types()] != nil;
}
// Blood answers a turn later whether the view at the pointer takes the files; AppKit asks again
// all the time while a drag is over the window, moving or not. Until the first answer it is a yes: AppKit
// asks a last time as the button is let go, and with a no a quick drop would fly back. Not on a sheet, where
// hardly a view takes files: what is accepted there and dropped on nobody would be lost without a word.
- (NSDragOperation)sysOver:(id<NSDraggingInfo>)info {
    // What this window gives is for others.
    if ([(id)info.draggingSource isKindOfClass:[UiMetalView class]]) return NSDragOperationNone;
    uint32_t what = [self sysPictures:info] ? UI_DROP_PICTURES : 0u;
    sys_push_drop(self.shellHandle, self, info.draggingLocation, UI_DROP_OVER | what);
    BORROW_SHELL(s, self.shellHandle);
    return s && (s->drop_known ? s->drop_takes : !sys_under_sheet(s, info.draggingLocation)) ? NSDragOperationCopy : NSDragOperationNone;
}
- (void)sysNewDrag {
    BORROW_SHELL(s, self.shellHandle);
    if (s) s->drop_known = s->drop_takes = false;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
    [self sysNewDrag];
    return [self sysOver:info];
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info { return [self sysOver:info]; }
- (void)draggingExited:(id<NSDraggingInfo>)info {
    [self sysNewDrag];
    sys_push_drop(self.shellHandle, self, info ? info.draggingLocation : NSZeroPoint, UI_DROP_LEAVE);
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    if ([(id)info.draggingSource isKindOfClass:[UiMetalView class]]) return NO;
    [self sysNewDrag];
    if ([self sysPictures:info]) {
        uint32_t got = [self sysDropPictures:info.draggingPasteboard];
        sys_push_drop(self.shellHandle, self, info.draggingLocation, got != 0u ? (UI_DROP_FILES | UI_DROP_PICTURES | got << 8) : UI_DROP_LEAVE);
        return got != 0u;
    }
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

- (uint32_t)sysDropPictures:(NSPasteboard *)board {
    // The bytes in memory. A promised file is left alone: AppKit would have it written first.
    NSMutableArray<NSData *> *held = [NSMutableArray array];
    UiSysStr parts[UI_SYS_MAX_PICTURES];
    uint32_t count = 0u;
    for (NSPasteboardItem *item in board.pasteboardItems) {
        if (count == UI_SYS_MAX_PICTURES) break;
        NSString *type = [item availableTypeFromArray:sys_picture_types()];
        NSData *data = type ? [item dataForType:type] : nil;
        if (data.length == 0u || data.length > UI_SYS_MAX_PICTURE) continue;
        [held addObject:data];
        parts[count++] = (UiSysStr){ .ptr = data.bytes, .len = (uint32_t)data.length };
    }
    return ui_system_put_picture_drop(self.shellHandle, parts, count);
}

- (NSDragOperation)draggingSession:(NSDraggingSession *)session
    sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)session; (void)context;
    return NSDragOperationCopy;
}
- (void)draggingSession:(NSDraggingSession *)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)op {
    (void)point;
    uint32_t drag_id = 0u;
    {
        BORROW_SHELL(s, self.shellHandle);
        if (s) drag_id = s->drag_id;
    }
    sys_release_buttons(self.shellHandle);
    UiSysPromise *dragged = g_sys_dragged;
    g_sys_dragged = nil;
    if (dragged) {
        dragged.board = session.draggingPasteboard;
        dragged.boardChange = dragged.board.changeCount;
        dragged.ended = true;
        if (op == NSDragOperationNone || dragged.written) [dragged letGo];
        // Something took it: it has a minute to read what it was offered.
        else dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * (int64_t)NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [dragged letGo]; });
    }
    (void)ui_system_emit_drag_ended(drag_id, op != NSDragOperationNone);
}
@end

// Views that lie over the page, Blood's overlay layer and the boxes of native views, hand a drag to it: a
// view that takes none might else hide the page from it.
#define SYS_HANDS_DRAGS_ON \
    - (UiMetalView *)sysPage { \
        BORROW_SHELL(s, self.shellHandle); \
        return s && [s->metal_view isKindOfClass:[UiMetalView class]] ? (UiMetalView *)s->metal_view : nil; \
    } \
    - (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info { return [[self sysPage] draggingEntered:info]; } \
    - (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info { return [[self sysPage] draggingUpdated:info]; } \
    - (void)draggingExited:(id<NSDraggingInfo>)info { [[self sysPage] draggingExited:info]; } \
    - (BOOL)performDragOperation:(id<NSDraggingInfo>)info { return [[self sysPage] performDragOperation:info]; }

@implementation UiOverlayMetalView (UiSystem)
SYS_HANDS_DRAGS_ON
@end

// One file the receiver of a drag may ask for. The provider keeps it alive as its userInfo.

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
// Main thread. Takes the picture off the drag pasteboard, which otherwise keeps it until the next
// drag. A write that has begun holds it until it is through.
- (void)letGo {
    if (self.board && self.board.changeCount == self.boardChange) [self.board clearContents];
    self.board = nil;
    self.picture = nil;
}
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
    if (self.isPicture) {
        NSData *data = self.picture;
        // Straight to the place itself. The atomic kind would write a second file beside it first.
        NSError *error = nil;
        BOOL ok = data != nil && [data writeToURL:url options:0 error:&error];
        written(ok ? nil : (error ? error : sys_write_error()));
        if (ok) dispatch_async(dispatch_get_main_queue(), ^{
            self.written = true;
            if (self.ended) [self letGo];
        });
        return;
    }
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
    NSEvent *e = g_sys_press;
    if (!e || ([NSEvent pressedMouseButtons] & 1u) == 0u) return 0u;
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

// Offers a picture's bytes beside the promise of a file, for programs that take no files. The bytes
// go to the pasteboard at once: AppKit never asks an NSFilePromiseProvider for a type that was only
// promised and is not one of its own, and the receiver got nothing. letGo takes them off again.
@interface UiSysPictureProvider : NSFilePromiseProvider
@end

@implementation UiSysPictureProvider
- (NSArray<NSPasteboardType> *)writableTypesForPasteboard:(NSPasteboard *)board {
    return [[super writableTypesForPasteboard:board] arrayByAddingObject:self.fileType];
}
- (NSPasteboardWritingOptions)writingOptionsForType:(NSPasteboardType)type pasteboard:(NSPasteboard *)board {
    if ([type isEqualToString:self.fileType]) return (NSPasteboardWritingOptions)0;
    return [super writingOptionsForType:type pasteboard:board];
}
- (id)pasteboardPropertyListForType:(NSPasteboardType)type {
    if ([type isEqualToString:self.fileType]) return ((UiSysPromise *)self.userInfo).picture;
    return [super pasteboardPropertyListForType:type];
}
@end

// Takes a waiting picture out as data over the very same block, wiped when the last user lets go.
static NSData *sys_picture_data(uint32_t token) {
    UiSysRec *rec = ui_system_take_picture(token);
    if (!rec) return nil;
    return [[NSData alloc] initWithBytesNoCopy:rec->data length:rec->len deallocator:^(void *bytes, NSUInteger n) {
        (void)bytes; (void)n;
        sys_rec_free(rec);
    }];
}

static NSString *sys_picture_type(NSData *data) {
    static NSString *const types[] = { nil, @"public.png", @"public.jpeg", @"public.heic", @"org.webmproject.webp", @"com.compuserve.gif", @"public.tiff" };
    return types[ui_system_picture_kind(data.bytes, data.length)];
}

// The small picture at the pointer: at most 120 points wide and high, corners of 6.
static NSImage *sys_drag_image(NSData *shown) {
    NSImage *image = shown ? [[NSImage alloc] initWithData:shown] : nil;
    NSSize full = image.size;
    if (!image || full.width <= 0.0 || full.height <= 0.0) return nil;
    double k = 120.0 / fmax(full.width, full.height);
    NSSize size = NSMakeSize(full.width * k, full.height * k);
    return [NSImage imageWithSize:size flipped:NO drawingHandler:^BOOL(NSRect to) {
        [[NSBezierPath bezierPathWithRoundedRect:to xRadius:6.0 yRadius:6.0] addClip];
        [image drawInRect:to];
        return YES;
    }];
}

// The provider for a picture drag, or nil. Apart from the drag itself, so that a probe can put it
// on a pasteboard of its own.
static UiSysPictureProvider *sys_picture_provider(uint32_t drag_id, NSString *name, uint32_t token) {
    NSData *data = sys_picture_data(token);
    if (!data) return nil;
    UiSysPromise *promise = [[UiSysPromise alloc] init];
    promise.dragId = drag_id;
    promise.name = name;
    promise.isPicture = true;
    promise.picture = data;
    UiSysPictureProvider *provider = [[UiSysPictureProvider alloc] initWithFileType:sys_picture_type(data) delegate:promise];
    provider.userInfo = promise;
    return provider;
}

static uint64_t sys_drag_picture(uint64_t host, const uint8_t *data, uint64_t len) {
    UiSysReader r = ui_sys_reader(data, len);
    uint32_t drag_id = ui_sys_u32(&r);
    NSString *name = sys_nsstring(ui_sys_str(&r));
    uint32_t token = ui_sys_u32(&r);
    NSImage *image = sys_drag_image(sys_picture_data(ui_sys_u32(&r)));
    NSEvent *e = g_sys_press;
    if (!e || ([NSEvent pressedMouseButtons] & 1u) == 0u) return 0u;
    NSView *view = nil;
    {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->metal_view || e.window != s->window) return 0u;
        view = s->metal_view;
        s->drag_id = drag_id;
    }
    UiSysPictureProvider *provider = sys_picture_provider(drag_id, name, token);
    if (!provider) return 0u;
    if (!image) image = [[NSWorkspace sharedWorkspace] iconForContentType:[UTType typeWithIdentifier:provider.fileType]];
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:provider];
    NSPoint pt = [view convertPoint:e.locationInWindow fromView:nil];
    NSSize size = image.size;
    [item setDraggingFrame:NSMakeRect(pt.x - size.width / 2.0, pt.y - size.height / 2.0, size.width, size.height) contents:image];
    g_sys_dragged = provider.userInfo;
    if ([view beginDraggingSessionWithItems:@[ item ] event:e source:(UiMetalView *)view]) return 1u;
    g_sys_dragged = nil;
    return 0u;
}

// ---- Native views in `View.surface` slots ----

// Holds the app's view and cuts it at the slot's clip.
@interface UiSurfaceBox : NSView
@property(nonatomic) uint64_t shellHandle;
@property(nonatomic, strong) NSView *content;
@property(nonatomic) BOOL over; // its slot is in an overlay box: above Blood's overlay layer
@property(nonatomic) BOOL leaving; // it fades out: no clicks, keys or screen reader
@property(nonatomic) BOOL ends; // the host's own view, taken out once it is no longer seen
@end

@implementation UiSurfaceBox
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)point { return self.leaving ? nil : [super hitTest:point]; }
- (BOOL)isAccessibilityHidden { return self.leaving; }
SYS_HANDS_DRAGS_ON
@end

// Holds the system's caret and lets clicks through.
@interface UiCaretBox : NSView
@end

@implementation UiCaretBox
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
- (BOOL)isAccessibilityElement { return NO; }
@end

static bool sys_over_overlay(NSView *view) {
    // Beside the metal view only the caret of a field in an overlay lies; others are inside it.
    if ([view isKindOfClass:[UiCaretBox class]]) return true;
    return [view isKindOfClass:[UiSurfaceBox class]] && ((UiSurfaceBox *)view).over;
}

static uint32_t sys_rank(MacShell *s, NSView *view) {
    if (sys_over_overlay(view)) return 2u;
    return view == s->overlay_metal_view ? 1u : 0u;
}

// Puts Blood's overlay layer above every other view of `root`, and the slots in overlay boxes above
// that. Reorders in place, so no view leaves the window or loses the keyboard.
static void sys_stack(MacShell *s, NSView *root) {
    NSArray<NSView *> *subs = root.subviews;
    uint32_t last = 0u;
    bool stands = true;
    for (NSView *view in subs) {
        uint32_t rank = sys_rank(s, view);
        if (rank < last) stands = false;
        last = rank;
    }
    if (stands) return;
    NSMutableArray<NSView *> *sorted = [NSMutableArray arrayWithCapacity:subs.count];
    for (uint32_t rank = 0u; rank <= 2u; rank++) {
        for (NSView *view in subs) if (sys_rank(s, view) == rank) [sorted addObject:view];
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    root.subviews = sorted;
    [CATransaction commit];
}

static void sys_drop_keyboard(MacShell *s, NSView *leaving) {
    NSResponder *fr = s->window.firstResponder;
    if ([fr isKindOfClass:[NSView class]] && [(NSView *)fr isDescendantOf:leaving]) {
        [s->window makeFirstResponder:s->metal_view];
    }
}

static void sys_place(MacShell *s, UiSurfaceBox *box, const UiSysSurface *sf) {
    box.over = (sf->flags & UI_SYS_SURFACE_OVERLAY) != 0u;
    const BOOL leaving = (sf->flags & UI_SYS_SURFACE_LEAVING) != 0u;
    if (leaving && !box.leaving) sys_drop_keyboard(s, box);
    box.leaving = leaving;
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
    // Shown larger or smaller, the view keeps its own size and AppKit scales what it draws: laid out
    // anew at each frame, its lines would break elsewhere.
    const double z = (double)sf->scale;
    NSRect inner = NSMakeRect((full.origin.x - seen.origin.x) / z, (full.origin.y - seen.origin.y) / z, full.size.width / z, full.size.height / z);
    if (!NSEqualRects(box.frame, outer)) box.frame = outer;
    NSSize room = NSMakeSize(outer.size.width / z, outer.size.height / z);
    if (fabs(box.bounds.size.width - room.width) > 0.001 || fabs(box.bounds.size.height - room.height) > 0.001) [box setBoundsSize:room];
    NSRect has = box.content.frame;
    if (z != 1.0 && fabs(has.size.width - inner.size.width) < 0.05 && fabs(has.size.height - inner.size.height) < 0.05) inner.size = has.size;
    if (!NSEqualRects(has, inner)) box.content.frame = inner;
    if (fabs(box.alphaValue - (double)sf->alpha) > 0.0005) box.alphaValue = (double)sf->alpha;
    box.layer.cornerRadius = NSEqualRects(seen, full) ? (CGFloat)(sf->radius * k) : 0.0;
    if (box.isHidden) box.hidden = NO;
}

// Takes out what the host put into a slot itself and the app has withdrawn, once it is not seen.
static void sys_take_out_ended(MacShell *s) {
    for (NSNumber *slot in s->surface_boxes.allKeys) {
        UiSurfaceBox *box = (UiSurfaceBox *)s->surface_boxes[slot];
        if (!box.ends || (box.leaving && !box.isHidden)) continue;
        sys_drop_keyboard(s, box);
        [box removeFromSuperview];
        [s->surface_boxes removeObjectForKey:slot];
    }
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
    sys_stack(s, s->window.contentView);
    [CATransaction commit];
    sys_take_out_ended(s);
    return all;
}

// ---- Spinners ----

// Seen only: clicks go to what Blood drew under it.
@interface UiSpinView : NSView
@end

@implementation UiSpinView
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
- (BOOL)isAccessibilityElement { return NO; }
@end

// The stroke's path within a box whose top left is at `x`, `y` in points; `way` -1 where the layer counts upwards.
static CGPathRef sys_spin_path(const UiSysSpin *sp, double x, double y, double h, double way, double k) {
    CGMutablePathRef path = CGPathCreateMutable();
    double p[6];
    for (int i = 0; i < 6; i += 2) {
        p[i] = ((double)sp->at[i] - x) * k;
        p[i + 1] = ((double)sp->at[i + 1] - y) * k;
        if (way < 0.0) p[i + 1] = h - p[i + 1];
    }
    if (sp->kind == UI_SYS_RUNS) {
        CGPathMoveToPoint(path, NULL, p[0], p[1]);
        CGPathAddQuadCurveToPoint(path, NULL, p[2], p[3], p[4], p[5]);
        return path;
    }
    // Blood's angles run clockwise, as y does downwards; in a layer that counts upwards they are mirrored.
    const double r = (double)sp->at[2] * k, a0 = (double)sp->at[3], a1 = (double)sp->at[4];
    // From where it starts, by an angle that may be all round: two angles would not tell that from none.
    if (sp->kind == UI_SYS_TURNS) CGPathAddArc(path, NULL, p[0], p[1], r, a0 * way, a1 * way, way < 0.0);
    else CGPathAddRelativeArc(path, NULL, p[0], p[1], r, a0 * way, fmin(a1 - a0, 2.0 * M_PI) * way);
    return path;
}

// One round of its motion, without when it begins.
static CAAnimation *sys_spin_motion(const UiSysSpin *sp, double way) {
    if (sp->kind == UI_SYS_TURNS || sp->kind == UI_SYS_FILLS) {
        const bool fills = sp->kind == UI_SYS_FILLS;
        CABasicAnimation *turn = [CABasicAnimation animationWithKeyPath:fills ? @"strokeEnd" : @"transform.rotation.z"];
        turn.fromValue = @0.0;
        turn.toValue = fills ? @1.0 : @((sp->rate < 0.0f ? -2.0 : 2.0) * M_PI * way);
        // Each picture costs the window server alike. Sixty a second are twice what AppKit's own spinner has.
        if (!fills) turn.preferredFrameRateRange = CAFrameRateRangeMake(30.0f, 60.0f, 60.0f);
        return turn;
    }
    // Its head comes in at the beginning and stays at the end until the tail is there too.
    const double part = (double)sp->part, whole = 1.0 + part;
    CAKeyframeAnimation *head = [CAKeyframeAnimation animationWithKeyPath:@"strokeEnd"], *tail = [CAKeyframeAnimation animationWithKeyPath:@"strokeStart"];
    head.values = @[ @0.0, @1.0, @1.0 ];
    head.keyTimes = @[ @0.0, @(1.0 / whole), @1.0 ];
    tail.values = @[ @0.0, @0.0, @1.0 ];
    tail.keyTimes = @[ @0.0, @(part / whole), @1.0 ];
    head.duration = tail.duration = (double)sp->period_ns / 1e9;
    CAAnimationGroup *both = [CAAnimationGroup animation];
    both.animations = @[ head, tail ];
    return both;
}

static UiSpinView *sys_spin_view(MacShell *s, const UiSysSpin *sp) {
    const double k = s->ui_scale > 0.0f ? (double)s->ui_scale : 1.0, edge = (double)sp->half_w + 1.0;
    double x0 = (double)sp->at[0], y0 = (double)sp->at[1], x1 = x0, y1 = y0;
    if (sp->kind == UI_SYS_RUNS) {
        for (int i = 2; i < 6; i += 2) {
            x0 = fmin(x0, (double)sp->at[i]); x1 = fmax(x1, (double)sp->at[i]);
            y0 = fmin(y0, (double)sp->at[i + 1]); y1 = fmax(y1, (double)sp->at[i + 1]);
        }
    } else {
        const double r = (double)sp->at[2];
        x0 -= r; y0 -= r; x1 += r; y1 += r;
    }
    x0 -= edge; y0 -= edge; x1 += edge; y1 += edge;
    UiSpinView *v = [[UiSpinView alloc] initWithFrame:NSMakeRect(x0 * k, y0 * k, (x1 - x0) * k, (y1 - y0) * k)];
    v.wantsLayer = YES;
    [s->metal_view addSubview:v];
    CAShapeLayer *arc = [CAShapeLayer layer];
    arc.frame = NSMakeRect(0.0, 0.0, (x1 - x0) * k, (y1 - y0) * k);
    arc.contentsScale = s->window.backingScaleFactor;
    const double way = [v.layer contentsAreFlipped] ? 1.0 : -1.0;
    CGPathRef path = sys_spin_path(sp, x0, y0, (y1 - y0) * k, way, k);
    arc.path = path;
    CGPathRelease(path);
    arc.fillColor = NULL;
    arc.lineWidth = (CGFloat)sp->half_w * 2.0 * k;
    arc.lineCap = kCALineCapRound;
    const CGFloat a = (CGFloat)sp->ink[3], by = a > 0.0 ? 1.0 / a : 0.0;
    CGColorSpaceRef linear = CGColorSpaceCreateWithName(kCGColorSpaceLinearSRGB);
    CGColorRef ink = CGColorCreate(linear, (const CGFloat[]){ (CGFloat)sp->ink[0] * by, (CGFloat)sp->ink[1] * by, (CGFloat)sp->ink[2] * by, a });
    arc.strokeColor = ink;
    CGColorRelease(ink);
    CGColorSpaceRelease(linear);
    // Where Blood drew it: whole rounds are counted from time 0 of the same clock.
    CAAnimation *moves = sys_spin_motion(sp, way);
    const double whole = sp->kind == UI_SYS_TURNS ? 2.0 * M_PI / fabs((double)sp->rate) : (double)sp->period_ns / 1e9;
    moves.duration = whole;
    moves.repeatCount = HUGE_VALF;
    moves.removedOnCompletion = NO;
    // Blood's frames reach the display some refreshes after the time they are drawn for. As late as they
    // are, this lies on Blood's while both show, and nothing jumps when one of them goes. The last
    // beginning that has passed: before its beginning a ring would be whole.
    const double from = ui_metal_behind_s(s->metal) - whole * (double)sp->gone / (1.0 + (double)sp->part);
    moves.beginTime = [arc convertTime:floor((CACurrentMediaTime() - from) / whole) * whole + from fromLayer:nil];
    [v.layer addSublayer:arc];
    [arc addAnimation:moves forKey:@"moves"];
    return v;
}

// Makes the views of the last message. They are made for one zoom and one display, and Blood, which
// counts in points, sends nothing new when those change: then the shell calls this again.
static void sys_make_spins(MacShell *s) {
    if (!s->spins_told && s->spins.count == 0u) return;
    if (!s->window || !s->metal_view) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (NSView *v in s->spins) [v removeFromSuperview];
    s->spins = [NSMutableArray array];
    UiSysReader r = ui_sys_reader(s->spins_told.bytes, s->spins_told.length);
    UiSysSpin sp;
    while (s->spins_told && ui_sys_spin(&r, &sp)) [s->spins addObject:sys_spin_view(s, &sp)];
    [CATransaction commit];
}

// Without data it runs just before the frame that has them again, in one transaction with it. New ones
// reach the display when the run loop next does; Blood draws them beside for a tenth of a second.
static uint64_t sys_set_spins(uint64_t host, const uint8_t *data, uint64_t len) {
    BORROW_SHELL(s, host);
    if (!s || s->headless || !s->window || !s->metal_view) return 0u;
    s->spins_told = len > 0u ? [NSData dataWithBytes:data length:len] : nil;
    sys_make_spins(s);
    return 1u;
}

// ---- Countdowns ----

static CGColorRef sys_ink(const float ink[4]) CF_RETURNS_RETAINED {
    const CGFloat a = (CGFloat)ink[3], by = a > 0.0 ? 1.0 / a : 0.0;
    CGColorSpaceRef linear = CGColorSpaceCreateWithName(kCGColorSpaceLinearSRGB);
    CGColorRef made = CGColorCreate(linear, (const CGFloat[]){ (CGFloat)ink[0] * by, (CGFloat)ink[1] * by, (CGFloat)ink[2] * by, a });
    CGColorSpaceRelease(linear);
    return made;
}

// The number in the middle of a picture of `w` by `h` points, as Blood sets it: the line's own height centred.
static CGImageRef sys_number(uint32_t n, NSFont *font, NSColor *ink, CGFloat w, CGFloat h, CGFloat px) CF_RETURNS_RETAINED {
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, (size_t)(w * px), (size_t)(h * px), 8u, 0u, rgb, (uint32_t)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(rgb);
    if (!c) return NULL;
    CGContextScaleCTM(c, px, px);
    CGContextSetShouldSmoothFonts(c, false); // no fattening: Blood's glyphs have none
    NSAttributedString *text = [[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"%u", n]
                                                              attributes:@{ NSFontAttributeName : font, NSForegroundColorAttributeName : ink }];
    CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)text);
    const CGFloat wide = (CGFloat)CTLineGetTypographicBounds(line, NULL, NULL, NULL);
    // `descender` is below zero.
    CGContextSetTextPosition(c, (w - wide) / 2.0, (h - font.ascender - font.descender) / 2.0);
    CTLineDraw(line, c);
    CFRelease(line);
    CGImageRef made = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    return made;
}

static void sys_run_countdown(CALayer *on, NSString *path, NSArray *values, NSArray<NSNumber *> *times, bool steps, uint32_t period, double from) {
    CAKeyframeAnimation *run = [CAKeyframeAnimation animationWithKeyPath:path];
    run.values = values;
    run.keyTimes = times;
    run.calculationMode = steps ? kCAAnimationDiscrete : kCAAnimationLinear;
    run.duration = (double)period;
    run.repeatCount = HUGE_VALF;
    run.removedOnCompletion = NO;
    run.beginTime = [on convertTime:from fromLayer:nil];
    [on addAnimation:run forKey:path];
}

static UiSpinView *sys_countdown_view(MacShell *s, const UiSysCountdown *cd) {
    const CGFloat k = s->ui_scale > 0.0f ? (CGFloat)s->ui_scale : 1.0, px = s->window.backingScaleFactor;
    const CGFloat half = ceil(((CGFloat)cd->radius + (CGFloat)cd->half_w + 1.0) * k), side = half * 2.0;
    UiSpinView *v = [[UiSpinView alloc] initWithFrame:NSMakeRect((CGFloat)cd->x * k - half, (CGFloat)cd->y * k - half, side, side)];
    v.wantsLayer = YES;
    [s->metal_view addSubview:v];
    // When the period that runs now began, by Core Animation's clock.
    const double period = (double)cd->period, unix_now = [NSDate date].timeIntervalSince1970;
    const double from = CACurrentMediaTime() - fmod(unix_now, period);

    CAShapeLayer *arc = [CAShapeLayer layer];
    arc.frame = NSMakeRect(0.0, 0.0, side, side);
    arc.contentsScale = px;
    const CGFloat way = [v.layer contentsAreFlipped] ? 1.0 : -1.0; // as in sys_spin_view
    CGMutablePathRef path = CGPathCreateMutable();
    CGPathAddRelativeArc(path, NULL, half, half, (CGFloat)cd->radius * k, -M_PI_2 * way, 2.0 * M_PI * way);
    arc.path = path;
    CGPathRelease(path);
    arc.fillColor = NULL;
    arc.lineWidth = (CGFloat)cd->half_w * 2.0 * k;
    arc.lineCap = kCALineCapRound;
    CGColorRef ink = sys_ink(cd->ink), late = sys_ink(cd->late), number = sys_ink(cd->text);
    arc.strokeColor = ink;
    [v.layer addSublayer:arc];
    float at[UI_SYS_COUNTDOWN_KEYS], level[UI_SYS_COUNTDOWN_KEYS];
    const uint32_t n = ui_sys_countdown_keys(cd->period, at, level);
    NSMutableArray *times = [NSMutableArray array], *levels = [NSMutableArray array];
    for (uint32_t i = 0u; i < n; i++) { [times addObject:@(at[i])]; [levels addObject:@(level[i])]; }
    sys_run_countdown(arc, @"strokeEnd", levels, times, false, cd->period, from);
    if (cd->last > 0u) {
        const double turn = (period - (double)cd->last) / period, move = (double)UI_SYS_COUNTDOWN_MOVE / period;
        sys_run_countdown(arc, @"strokeColor", @[ (__bridge id)late, (__bridge id)ink, (__bridge id)ink, (__bridge id)late, (__bridge id)late ],
                              @[ @0.0, @(move), @(turn), @(turn + move), @1.0 ], false, cd->period, from);
    }

    CALayer *face = [CALayer layer];
    const CGFloat w = ceil((CGFloat)cd->size * k * 2.5), h = ceil((CGFloat)cd->size * k * 1.6);
    // On whole pixels, or every digit is blurred.
    face.frame = NSMakeRect(round((half - w / 2.0) * px) / px, round((half - h / 2.0) * px) / px, w, h);
    face.contentsScale = px;
    NSFont *font = [NSFont monospacedDigitSystemFontOfSize:(CGFloat)cd->size * k weight:NSFontWeightRegular];
    NSColor *color = number ? [NSColor colorWithCGColor:number] : [NSColor labelColor];
    NSMutableArray *faces = [NSMutableArray array], *steps = [NSMutableArray array];
    for (uint32_t i = 0u; i < cd->period; i++) {
        CGImageRef one = sys_number(cd->period - i, font, color, w, h, px);
        if (!one) break;
        [faces addObject:(__bridge id)one];
        [steps addObject:@((double)i / period)];
        CGImageRelease(one);
    }
    [steps addObject:@1.0]; // one more than the pictures: when the last one ends
    [v.layer addSublayer:face];
    if (faces.count == cd->period) sys_run_countdown(face, @"contents", faces, steps, true, cd->period, from);
    CGColorRelease(ink); CGColorRelease(late); CGColorRelease(number);
    return v;
}

// As sys_make_spins, and again when the clock was set or the Mac slept: Core Animation's stood still then.
static void sys_make_countdowns(MacShell *s) {
    if (!s->countdowns_told && s->countdowns.count == 0u) return;
    if (!s->window || !s->metal_view) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (NSView *v in s->countdowns) [v removeFromSuperview];
    s->countdowns = [NSMutableArray array];
    UiSysReader r = ui_sys_reader(s->countdowns_told.bytes, s->countdowns_told.length);
    UiSysCountdown cd;
    while (s->countdowns_told && ui_sys_countdown(&r, &cd)) [s->countdowns addObject:sys_countdown_view(s, &cd)];
    [CATransaction commit];
}

static uint64_t sys_set_countdowns(uint64_t host, const uint8_t *data, uint64_t len) {
    BORROW_SHELL(s, host);
    if (!s || s->headless || !s->window || !s->metal_view) return 0u;
    s->countdowns_told = len > 0u ? [NSData dataWithBytes:data length:len] : nil;
    sys_make_countdowns(s);
    return 1u;
}

// ---- Alerts ----

@interface UiAlertField : NSTextField <NSTextFieldDelegate>
@property(nonatomic) uint32_t rev;
@end

@implementation UiAlertField
- (void)tell {
    const char *text = self.stringValue.UTF8String;
    if (text) (void)ui_system_emit_alert_text(self.rev, (const uint8_t *)text, strlen(text));
}
- (void)controlTextDidChange:(NSNotification *)n {
    (void)n;
    [self tell];
}
@end

static void sys_enable_buttons(MacShell *s, uint32_t enabled) {
    NSArray<NSButton *> *buttons = s->alert.buttons;
    for (NSUInteger i = 0; i < buttons.count && i < UI_SYS_MAX_ALERT_BUTTONS; i++) buttons[i].enabled = (enabled >> s->alert_order[i] & 1u) != 0u;
}

static void sys_end_alert(MacShell *s) {
    NSAlert *old = s->alert;
    s->alert = nil; // first: its handler then says nothing
    if (old && s->window.attachedSheet == old.window) [s->window endSheet:old.window returnCode:NSModalResponseStop];
}

static uint64_t sys_set_alert(uint64_t host, const uint8_t *data, uint64_t len) {
    BORROW_SHELL(s, host);
    if (!s || s->headless || !s->window || !s->metal_view) return 0u;
    if (len == 0u) {
        sys_end_alert(s);
        return 1u;
    }
    UiSysReader r = ui_sys_reader(data, len);
    UiSysAlert al;
    if (!ui_sys_alert(&r, &al)) return 0u;
    if (s->alert_rev == al.rev) { // perhaps answered already, and the app has yet to hear it
        sys_enable_buttons(s, al.enabled);
        return 1u;
    }
    sys_end_alert(s);
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = sys_nsstring(al.title);
    alert.informativeText = sys_nsstring(al.text);
    // AppKit puts the first at the right and goes on to the left, where Cancel belongs.
    uint32_t n = 0u;
    for (uint32_t pass = 0u; pass < 2u; pass++) {
        for (uint32_t i = 0u; i < al.buttons; i++) {
            if ((al.role[i] == UI_SYS_BUTTON_CANCEL) != (pass == 1u)) continue;
            NSButton *b = [alert addButtonWithTitle:sys_nsstring(al.name[i])];
            // Its own guess goes by the place and by the English word.
            const bool enter = al.role[i] == UI_SYS_BUTTON_DEFAULT || (al.buttons == 1u && al.role[i] == UI_SYS_BUTTON_PLAIN);
            b.keyEquivalent = enter ? @"\r" : al.role[i] == UI_SYS_BUTTON_CANCEL ? @"\033" : @"";
            if (al.role[i] == UI_SYS_BUTTON_DESTRUCTIVE) b.hasDestructiveAction = YES;
            s->alert_order[n++] = i;
        }
    }
    if (al.field) {
        UiAlertField *field = [[UiAlertField alloc] initWithFrame:NSMakeRect(0.0, 0.0, 204.0, 24.0)];
        field.rev = al.rev;
        field.stringValue = sys_nsstring(al.value);
        field.placeholderString = sys_nsstring(al.label);
        [field setAccessibilityLabel:sys_nsstring(al.label)];
        field.delegate = field;
        alert.accessoryView = field;
        alert.window.initialFirstResponder = field;
    }
    s->alert = alert;
    s->alert_rev = al.rev;
    sys_enable_buttons(s, al.enabled);
    const uint32_t rev = al.rev;
    NSWindow *win = s->window;
    // Not inside Blood's update: AppKit may run its loop while the sheet comes down.
    dispatch_async(dispatch_get_main_queue(), ^{
        {
            BORROW_SHELL(now, host);
            if (!now || now->alert != alert) return;
        }
        [alert beginSheetModalForWindow:win completionHandler:^(NSModalResponse code) {
            uint32_t button = UI_SYS_MAX_ALERT_BUTTONS;
            {
                BORROW_SHELL(then, host);
                if (!then || then->alert != alert) return; // the app took it down
                if (code >= NSAlertFirstButtonReturn && code < NSAlertFirstButtonReturn + (NSModalResponse)then->alert.buttons.count)
                    button = then->alert_order[code - NSAlertFirstButtonReturn];
                then->alert = nil;
            }
            if (button == UI_SYS_MAX_ALERT_BUTTONS) return;
            // What an input method still held is in the field by now.
            if ([alert.accessoryView isKindOfClass:[UiAlertField class]]) [(UiAlertField *)alert.accessoryView tell];
            (void)ui_system_emit_alert(rev, button);
        }];
    });
    return 1u;
}

// ---- The caret at rest ----

static void sys_caret_key(MacShell *s, bool key) {
    // As a text field of the system's: none in a window that does not get the keys.
    s->caret.displayMode = key ? NSTextInsertionIndicatorDisplayModeAutomatic : NSTextInsertionIndicatorDisplayModeHidden;
}

// Shows it where the last message says, if it is shown at all: for another zoom or display too.
static void sys_put_caret(MacShell *s) {
    [s->caret_view removeFromSuperview];
    s->caret_view = nil;
    s->caret = nil;
    if (!s->caret_told || !s->window || !s->metal_view) return;
    UiSysReader r = ui_sys_reader(s->caret_told.bytes, s->caret_told.length);
    UiSysCaret ct;
    if (!ui_sys_caret(&r, &ct)) return;
    const CGFloat k = s->ui_scale > 0.0f ? (CGFloat)s->ui_scale : 1.0;
    NSRect at = NSMakeRect((CGFloat)ct.rect[0] * k, (CGFloat)ct.rect[1] * k, (CGFloat)ct.rect[2] * k, (CGFloat)ct.rect[3] * k);
    NSView *root = s->window.contentView;
    if (ct.overlay == 1u) at = [root convertRect:at fromView:s->metal_view];
    UiCaretBox *v = [[UiCaretBox alloc] initWithFrame:at];
    v.wantsLayer = YES;
    NSTextInsertionIndicator *caret = [[NSTextInsertionIndicator alloc] initWithFrame:v.bounds];
    CGColorRef ink = sys_ink(ct.ink);
    NSColor *color = ink ? [NSColor colorWithCGColor:ink] : nil;
    if (color) caret.color = color;
    CGColorRelease(ink);
    [v addSubview:caret];
    if (ct.overlay == 1u) {
        // Above Blood's overlay layer, which lies over what is in the metal view.
        v.autoresizingMask = NSViewMinYMargin;
        [root addSubview:v positioned:NSWindowAbove relativeTo:nil];
        sys_stack(s, root);
    } else {
        [s->metal_view addSubview:v];
    }
    s->caret_view = v;
    s->caret = caret;
    sys_caret_key(s, s->window.isKeyWindow);
}

static void sys_make_caret(MacShell *s) {
    if (s->caret_view) sys_put_caret(s);
}

static uint64_t sys_set_caret(uint64_t host, const uint8_t *data, uint64_t len) {
    uint32_t rev = 0u;
    {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->window || !s->metal_view) return 0u;
        [s->caret_view removeFromSuperview];
        s->caret_view = nil;
        s->caret = nil;
        s->caret_told = len > 0u ? [NSData dataWithBytes:data length:len] : nil;
        if (len == 0u) return 1u;
        UiSysReader r = ui_sys_reader(data, len);
        rev = ui_sys_u32(&r);
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)UI_SYS_CARET_REST_NS), dispatch_get_main_queue(), ^{
        @autoreleasepool {
            {
                BORROW_SHELL(s, host);
                if (!s || !s->caret_told || s->caret_view) return;
                UiSysReader r = ui_sys_reader(s->caret_told.bytes, s->caret_told.length);
                if (ui_sys_u32(&r) != rev) return;
                sys_put_caret(s);
                if (!s->caret_view) return;
            }
            // Over Blood's own, which goes with its next frame.
            (void)ui_system_emit_caret(host, rev);
        }
    });
    return 1u;
}

// The page was zoomed. A slot that is where it was, in Blood's points, is not sent again.
static void sys_rescaled(MacShell *s) {
    for (NSNumber *slot in s->surface_boxes) {
        UiSysSurface sf;
        NSData *place = s->surface_places[slot];
        if (place.length != sizeof(sf)) continue;
        [place getBytes:&sf length:sizeof(sf)];
        sys_place(s, (UiSurfaceBox *)s->surface_boxes[slot], &sf);
    }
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
// under what Blood draws as overlay unless the slot is in an overlay itself. Returns 1 on success.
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
        box.shellHandle = host;
        sys_take_drags(s, box);
        sys_watch_surfaces(s);
        UiSysSurface sf;
        NSData *place = s->surface_places[@(slot)];
        if (place.length == sizeof(sf)) {
            [place getBytes:&sf length:sizeof(sf)];
            sys_place(s, box, &sf);
            sys_stack(s, s->window.contentView);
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

// ---- The system's date field in a slot ----

// Stands before and after the field in the order of Tab, and hands the keyboard back to Blood.
@interface UiSysTabEnd : NSView
@property(nonatomic) uint64_t host;
@property(nonatomic) bool backwards;
@end

@implementation UiSysTabEnd
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)canBecomeKeyView { return YES; }
- (BOOL)isAccessibilityElement { return NO; }
- (BOOL)becomeFirstResponder {
    uint64_t host = self.host;
    bool backwards = self.backwards;
    {
        // The keys behind this one are Blood's. Without a hold they would come here and be lost.
        BORROW_SHELL(s, host);
        if (s) {
            pthread_mutex_lock(&s->mu);
            ui_key_hold_begin(&s->key_hold);
            pthread_mutex_unlock(&s->mu);
        }
    }
    // Not from inside AppKit's own change of the first responder.
    dispatch_async(dispatch_get_main_queue(), ^{ (void)blood_mac_surface_tab(host, backwards ? 1u : 0u); });
    return YES;
}
@end

@interface UiSysDateView : NSView
@property(nonatomic, strong) NSDatePicker *picker;
@property(nonatomic) uint64_t host;
@property(nonatomic) uint32_t slot;
@end

static NSCalendar *sys_gregorian(void) {
    NSCalendar *c = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    c.timeZone = [NSTimeZone localTimeZone];
    return c;
}

// What SwiftUI's DatePicker in its `field` style is: a day in a bezelled text field.
static NSDatePicker *sys_new_picker(void) {
    NSDatePicker *p = [[NSDatePicker alloc] initWithFrame:NSZeroRect];
    p.datePickerStyle = NSDatePickerStyleTextField;
    p.datePickerElements = NSDatePickerElementFlagYearMonthDay;
    p.calendar = sys_gregorian();
    p.timeZone = p.calendar.timeZone;
    p.bezeled = YES;
    p.drawsBackground = YES;
    return p;
}

@implementation UiSysDateView
- (BOOL)isFlipped { return YES; }
- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    self.picker.frame = self.bounds;
}
- (NSDateComponents *)shown {
    return [self.picker.calendar components:(NSCalendarUnitEra | NSCalendarUnitYear | NSCalendarUnitMonth | NSCalendarUnitDay) fromDate:self.picker.dateValue];
}
- (void)picked:(id)sender {
    (void)sender;
    NSDateComponents *c = [self shown];
    if (c.era == 1) (void)ui_system_emit_date(self.host, self.slot, (uint32_t)c.year, (uint32_t)c.month, (uint32_t)c.day);
}
// Left alone when it shows this day already: setting it would end a number being typed.
- (void)showYear:(uint32_t)year month:(uint32_t)month day:(uint32_t)day {
    NSDateComponents *c = [self shown];
    if (c.era == 1 && c.year == (NSInteger)year && c.month == (NSInteger)month && c.day == (NSInteger)day) return;
    NSDateComponents *to = [[NSDateComponents alloc] init];
    to.year = (NSInteger)year;
    to.month = (NSInteger)month;
    to.day = (NSInteger)day;
    NSDate *date = [self.picker.calendar dateFromComponents:to];
    if (date) self.picker.dateValue = date;
}
@end

static uint64_t sys_date_field(uint64_t host, const uint8_t *data, uint64_t len) {
    UiSysReader r = ui_sys_reader(data, len);
    uint32_t slot = ui_sys_u32(&r);
    UiSysDateView *view = nil;
    {
        BORROW_SHELL(s, host);
        if (!s || s->headless || !s->surface_boxes) return 0u;
        NSView *content = ((UiSurfaceBox *)s->surface_boxes[@(slot)]).content;
        if ([content isKindOfClass:[UiSysDateView class]]) view = (UiSysDateView *)content;
        if (view && len > 4u) ((UiSurfaceBox *)s->surface_boxes[@(slot)]).ends = NO;
        // A slot the app filled itself stays the app's.
        else if (content) return 0u;
    }
    if (len == 4u) {
        if (!view) return 0u;
        BORROW_SHELL(s, host);
        UiSurfaceBox *box = s ? (UiSurfaceBox *)s->surface_boxes[@(slot)] : nil;
        if (!box) return 0u;
        // It may still fade out with the box round it; sys_set_surfaces takes it out then. No frame
        // may come, as in a window that is covered: at the latest in a second.
        box.ends = YES;
        if (box.isHidden) sys_take_out_ended(s);
        else dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            BORROW_SHELL(now, host);
            if (!now || !box.ends || now->surface_boxes[@(slot)] != box) return;
            box.leaving = NO;
            sys_take_out_ended(now);
        });
        return 1u;
    }
    uint32_t year = ui_sys_u32(&r), month = ui_sys_u32(&r), day = ui_sys_u32(&r);
    NSString *label = sys_nsstring(ui_sys_str(&r));
    bool fresh = view == nil;
    if (fresh) {
        view = [[UiSysDateView alloc] initWithFrame:NSZeroRect];
        view.host = host;
        view.slot = slot;
        view.picker = sys_new_picker();
        view.picker.target = view;
        view.picker.action = @selector(picked:);
        UiSysTabEnd *before = [[UiSysTabEnd alloc] initWithFrame:NSZeroRect];
        UiSysTabEnd *after = [[UiSysTabEnd alloc] initWithFrame:NSZeroRect];
        before.host = after.host = host;
        before.backwards = true;
        // The field first: it is what sys_first_taker is to find.
        [view addSubview:view.picker];
        [view addSubview:before];
        [view addSubview:after];
        before.nextKeyView = view.picker;
        view.picker.nextKeyView = after;
    }
    [view.picker setAccessibilityLabel:label];
    [view showYear:year month:month day:day];
    return fresh ? blood_mac_surface_attach(host, slot, (__bridge void *)view) : 1u;
}

static bool ui_system_platform_date_size(uint32_t size_out[2]) {
    if (![NSThread isMainThread]) return false;
    static NSSize size = { 0.0, 0.0 };
    @autoreleasepool {
        if (size.width <= 0.0) size = sys_new_picker().fittingSize;
    }
    size_out[0] = (uint32_t)ceil(size.width);
    size_out[1] = (uint32_t)ceil(size.height);
    return size.width > 0.0 && size.height > 0.0;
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
    START_STEP("the window where it was left");
    if (![win setFrameAutosaveName:name]) return 0u;
    NSSize size = [win contentRectForFrameRect:win.frame].size;
    return (uint64_t)lround(size.width / k) << 32 | (uint64_t)lround(size.height / k);
}

// ---- Messages from Blood ----

static void sys_take_drags(MacShell *s, NSView *view) {
    NSArray<NSString *> *types = (s->accepts & UI_SYS_TAKES_FILES) != 0u ? @[ NSPasteboardTypeFileURL ] : @[];
    if ((s->accepts & UI_SYS_TAKES_PICTURES) != 0u) types = [types arrayByAddingObjectsFromArray:sys_picture_types()];
    [view unregisterDraggedTypes];
    if (types.count > 0u) [view registerForDraggedTypes:types];
}

static uint64_t sys_accept(uint64_t host, uint8_t takes) {
    BORROW_SHELL(s, host);
    if (!s || s->headless || !s->metal_view) return 0u;
    s->drop_known = s->drop_takes = false;
    s->accepts = takes;
    sys_take_drags(s, s->metal_view);
    if (s->overlay_metal_view) sys_take_drags(s, s->overlay_metal_view);
    for (NSNumber *slot in s->surface_boxes) sys_take_drags(s, s->surface_boxes[slot]);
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
    if (key == UI_SYS_FORGET_TEXTS) {
        BORROW_SHELL(s, host);
        if (!s) return 0u;
        pthread_mutex_lock(&s->a11y_mu);
        if (s->a11y) ui_mac_a11y_forget_texts(s->a11y);
        pthread_mutex_unlock(&s->a11y_mu);
        if (!s->metal) return 0u;
        ui_metal_forget_texts(s->metal);
        return 1u;
    }
    if (key == UI_SYS_TEXT_AREA) {
        BORROW_SHELL(s, host);
        if (!s) return 0u;
        pthread_mutex_lock(&s->a11y_mu);
        bool taken = s->a11y && ui_mac_a11y_text_area(s->a11y, data, len);
        pthread_mutex_unlock(&s->a11y_mu);
        return taken ? 1u : 0u;
    }
    if (key == UI_SYS_CARET_MOVED) {
        BORROW_SHELL(s, host);
        if (!s) return 0u;
        pthread_mutex_lock(&s->a11y_mu);
        bool said = s->a11y && ui_mac_a11y_caret_moved(s->a11y);
        pthread_mutex_unlock(&s->a11y_mu);
        return said ? 1u : 0u;
    }
    @autoreleasepool {
        switch (key) {
            case UI_SYS_MENU_BAR:      return sys_set_menu_bar(data, len);
            case UI_SYS_STATUS_ITEM:   return sys_set_status_item(data, len);
            case UI_SYS_POPUP_MENU:    return sys_popup(host, data, len);
            case UI_SYS_ACCEPT_FILES:  return sys_accept(host, len == 1u ? data[0] : 0u);
            case UI_SYS_DROP_VERDICT: {
                BORROW_SHELL(s, host);
                if (!s) return 0u;
                s->drop_takes = len == 1u && data[0] == 1u;
                s->drop_known = true;
                return 1u;
            }
            case UI_SYS_FRAME_LOG: {
                BORROW_SHELL(s, host);
                if (!s || !s->metal || s->headless) return 0u;
                ui_metal_frame_times_start(s->metal, len == 1u && data[0] == 1u);
                return 1u;
            }
            case UI_SYS_SURFACES:      return sys_set_surfaces(host, data, len);
            case UI_SYS_SPINS:         return sys_set_spins(host, data, len);
            case UI_SYS_COUNTDOWNS:    return sys_set_countdowns(host, data, len);
            case UI_SYS_ALERT:         return sys_set_alert(host, data, len);
            case UI_SYS_CARET:         return sys_set_caret(host, data, len);
            case UI_SYS_FRAME_NAME:    return sys_frame_name(host, data, len);
            case UI_SYS_FOCUS_SURFACE: return sys_focus_surface(host, data, len);
            case UI_SYS_DRAG_FILE:     return len > 0u ? sys_drag_file(host, data, len) : 0u;
            case UI_SYS_DATE_FIELD:    return sys_date_field(host, data, len);
            case UI_SYS_DRAG_PICTURE:  return sys_drag_picture(host, data, len);
            default:                   return 0u;
        }
    }
}
