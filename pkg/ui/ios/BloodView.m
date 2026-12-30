// memset_s is there only for who asks for it, before the first header.
#define __STDC_WANT_LIB_EXT1__ 1
#import "BloodView.h"
#import "BloodApp.h"
#import "../mac/ui_abi.h"
#import <QuartzCore/CAMetalLayer.h>
#include <string.h>

// HostEvent on the wire: points in sixteenths, time in monotonic ns.
enum { Tick = 1, Resize, Move, Down, Up, Scroll, Key };
// ui.ios.EV_SELECT, EV_EDGES and EV_EXTERNAL.
enum { Select = 256, Edges = 257, External = 265 };
// ui.ios.REQ_*. The upper 24 bits are ui.ios.TYPING_*.
enum { WantsFrame = 1, WantsKeyboard = 2, Dragging = 16, Back = 32, RichSelection = 64 };
enum { EventPaste = 266 }; // ui.ios.EV_PASTE
enum { TypingNone = 0, TypingText = 1, TypingSecret = UI_IME_SECURE };

static int32_t fixed(CGFloat x) { return (int32_t)lrint(x * 16); }

// ------------------------------------------------------------------ the keyboard's idea of a text

@interface BloodPosition : UITextPosition
@property(nonatomic) NSUInteger at;
@end
@implementation BloodPosition
@end

@interface BloodRange : UITextRange
@property(nonatomic) NSRange range;
@end
@implementation BloodRange
- (UITextPosition *)start { BloodPosition *p = [BloodPosition new]; p.at = _range.location; return p; }
- (UITextPosition *)end { BloodPosition *p = [BloodPosition new]; p.at = NSMaxRange(_range); return p; }
- (BOOL)isEmpty { return _range.length == 0; }
@end

static BloodPosition *position(NSUInteger at) { BloodPosition *p = [BloodPosition new]; p.at = at; return p; }
static BloodRange *range(NSRange r) { BloodRange *t = [BloodRange new]; t.range = r; return t; }

@class BloodView;

// Takes the finger's movement from the view, and gives it back as UIKit's own scrolling: its slop, its momentum, its end.
@interface BloodScroller : UIScrollView
@property(nonatomic, weak) BloodView *owner;
@end

@interface BloodSpoken : UIAccessibilityElement
@property(nonatomic) uint64_t node;
@property(nonatomic) BOOL field;
@property(nonatomic, readonly) BOOL accessibilityActivates;
@end

@interface BloodView () <UIScrollViewDelegate>
@property(nonatomic, readwrite) uint64_t handle;
@property(nonatomic) UiMetal *renderer;
@property(nonatomic) BOOL inFlight, controlDrag;
@property(nonatomic) NSDictionary<NSNumber *, BloodSpoken *> *spoken;
- (void)event:(uint32_t)kind mods:(uint32_t)mods a:(int32_t)a b:(int32_t)b;
@end

@implementation BloodScroller
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)recognizer {
    // A slider or a row that is being dragged keeps the finger.
    return !_owner.controlDrag && [super gestureRecognizerShouldBegin:recognizer];
}
@end

// ------------------------------------------------------------------ VoiceOver

static UIAccessibilityTraits traits(const UiA11yNode *node) {
    UIAccessibilityTraits t = UIAccessibilityTraitStaticText;
    uint8_t role = ui_a11y_basic_role(node->role);
    if (role == UI_A11Y_ROLE_BUTTON || role == UI_A11Y_ROLE_SWITCH) {
        t = UIAccessibilityTraitButton;
        if (role == UI_A11Y_ROLE_SWITCH) t |= UIAccessibilityTraitToggleButton;
    }
    if (node->flags & UI_A11Y_FLAG_DISABLED) t |= UIAccessibilityTraitNotEnabled;
    if (node->flags & (UI_A11Y_FLAG_SELECTED | UI_A11Y_FLAG_CHECKED)) t |= UIAccessibilityTraitSelected;
    return t;
}

@implementation BloodSpoken
// Whether a press does something here. A text in a frame is read and no more.
- (BOOL)accessibilityActivates {
    return (_field || (self.accessibilityTraits & UIAccessibilityTraitButton)) && !(self.accessibilityTraits & UIAccessibilityTraitNotEnabled);
}
- (BOOL)accessibilityActivate {
    if (!self.accessibilityActivates) return NO;
    BloodView *view = (BloodView *)self.accessibilityContainer;
    if (view.spoken[@(_node)] != self) return NO;
    // A field gets the keyboard; nothing else is done by its press.
    [view event:UI_EV_A11Y_ACTION mods:_field ? UI_A11Y_ACT_FOCUS : UI_A11Y_ACT_PRESS a:(int32_t)_node b:(int32_t)(_node >> 32)];
    return YES;
}
// Keep the command on the originating element. A stale rotor action may
// outlive a row, or be delivered after its menu has been withdrawn.
- (BOOL)showMenu:(UIAccessibilityCustomAction *)action {
    BloodView *view = (BloodView *)self.accessibilityContainer;
    if (!action || self.accessibilityCustomActions.firstObject != action ||
        (self.accessibilityTraits & UIAccessibilityTraitNotEnabled) || view.spoken[@(_node)] != self) return NO;
    [view event:UI_EV_A11Y_ACTION mods:UI_A11Y_ACT_SHOW_MENU a:(int32_t)_node b:(int32_t)(_node >> 32)];
    return YES;
}
@end

// ------------------------------------------------------------------ what Blood calls while one event is under way

// By Blood's handle, for the length of one event. A number from Blood is never taken for a pointer.
static __weak BloodView *g_view;
static uint64_t g_handle;

static BloodView *view_of(uint64_t h) { return h && h == g_handle && NSThread.isMainThread ? g_view : nil; }

float blood_ui_measure_text(uint64_t h, const uint8_t *p, uint64_t n, float pt, uint64_t weight, const uint8_t *family, uint64_t len) {
    UiMetal *m = view_of(h).renderer;
    float w = 0.0f;
    if (!m || weight > UINT32_MAX) return 0.0f;
    if (!len && ui_metal_measure_text_cached(m, p, n, pt, (uint32_t)weight, &w)) return w;
    @autoreleasepool { return ui_metal_measure_text(m, p, n, pt, (uint32_t)weight, family, len); }
}

uint64_t blood_ui_font_metrics(uint64_t h, float size_pt, uint64_t face, float *out, uint64_t out_cap) {
    UiMetal *m = view_of(h).renderer;
    float got[4] = { 0 };
    if (!m || !out || out_cap < 4u || face > UINT32_MAX || !ui_metal_font_metrics(m, size_pt, (uint32_t)face, got)) return 0;
    memcpy(out, got, sizeof got);
    return 4;
}

uint64_t blood_ui_field_offsets(uint64_t h, const uint8_t *text, uint64_t len, float size, uint64_t face,
                                const uint64_t *bytes, uint64_t count, float *out, uint64_t cap) {
    UiMetal *m = view_of(h).renderer;
    if (!m) return 0;
    @autoreleasepool { return ui_metal_field_offsets(m, text, len, size, face, bytes, count, out, cap); }
}

uint64_t blood_ui_image(uint64_t h, uint64_t image, const uint8_t *rgba, uint64_t len, uint64_t w, uint64_t ht) {
    UiMetal *m = view_of(h).renderer;
    if (!m || image > UINT32_MAX || w > UINT32_MAX || ht > UINT32_MAX) return 0;
    @autoreleasepool { return ui_metal_upload_image(m, (uint32_t)image, rgba, len, (uint32_t)w, (uint32_t)ht); }
}

uint64_t blood_ui_image_release(uint64_t h, uint64_t image) {
    UiMetal *m = view_of(h).renderer;
    if (!m || !image || image > UINT32_MAX) return 0;
    ui_metal_release_image(m, (uint32_t)image);
    return 1;
}

uint64_t blood_ui_toggle_fullscreen(uint64_t h) { (void)h; return 0; }
// A desktop's menus, panels and native views: none. The words of the frames before go at a lock.
uint64_t blood_ui_system_set(uint64_t h, uint64_t op, const uint8_t *data, uint64_t len) {
    (void)data;
    if (op != UI_SYS_FORGET_TEXTS || len) return 0;
    UiMetal *m = view_of(h).renderer;
    if (!m) return 0;
    ui_metal_forget_texts(m);
    return 1;
}

uint64_t blood_ui_present_frame(uint64_t h, const QuadInst *q, uint64_t nq, const TriInst *tri, uint64_t nt,
    const IconRun *icons, uint64_t ni, const TextRun *runs, uint64_t nr, const uint8_t *bytes, uint64_t nb,
    const StrokeInst *lines, uint64_t nl, const ImageInst *images, uint64_t nm, const ClipRect *clips, uint64_t nc,
    uint64_t flags, uint64_t sidebar) {
    BloodView *v = view_of(h);
    // The bits of PresentArgs.flags: active, the frame's kind, offscreen, with the transaction.
    const uint64_t known = 1uLL | 6uLL | (uint64_t)UI_PRESENT_OFFSCREEN | (uint64_t)UI_PRESENT_SYNC_TX;
    if (!v.renderer || (flags & ~known) || sidebar || (nq | nt | ni | nr | nl | nm | nc) > UINT32_MAX) return 0;
    // iOS ends a program that draws in the background. The frame is drawn again when the app comes back.
    if (v.away) return 0;
    bool offscreen = (flags & UI_PRESENT_OFFSCREEN) != 0, sync = (flags & UI_PRESENT_SYNC_TX) != 0;
    uint64_t us;
    @autoreleasepool {
        us = ui_metal_render_frame(v.renderer, q, (uint32_t)nq, tri, (uint32_t)nt, icons, (uint32_t)ni, runs, (uint32_t)nr,
            bytes, nb, lines, (uint32_t)nl, images, (uint32_t)nm, clips, (uint32_t)nc, 0,
            (sync ? UI_METAL_FRAME_SYNC : 0u) | (offscreen ? UI_METAL_FRAME_OFFSCREEN : 0u));
    }
    return us;
}

static NSString *span(const uint8_t *p, uint64_t n, uint32_t start, uint32_t size) {
    if (!size || start > n || size > n - start) return nil;
    return [[NSString alloc] initWithBytes:p + start length:size encoding:NSUTF8StringEncoding];
}

// ------------------------------------------------------------------ the clipboard

static NSString *const Plain = @"public.utf8-plain-text";
static NSInteger g_secret_change = -1;

uint64_t blood_ui_clipboard_read(uint64_t h, uint8_t *out, uint64_t cap) {
    if (!view_of(h)) return 0;
    @autoreleasepool {
        NSString *s = UIPasteboard.generalPasteboard.string;
        NSUInteger n = [s lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
        if (!cap || !out) return n;
        if (!n || n > cap) return 0;
        return [s getBytes:out maxLength:cap usedLength:NULL encoding:NSUTF8StringEncoding options:0
                     range:NSMakeRange(0, s.length) remainingRange:NULL] ? n : 0;
    }
}

uint64_t blood_ui_clipboard_write(uint64_t h, const uint8_t *text, uint64_t len) {
    if (!view_of(h) || (len && !text)) return 0;
    @autoreleasepool {
        if (!len) { UIPasteboard.generalPasteboard.items = @[]; return 1; }
        UIPasteboard.generalPasteboard.items = @[ @{ Plain: [NSData dataWithBytes:text length:len] } ];
        return 1;
    }
}

// On this device alone, and gone after `ms`, whether or not the app still runs.
uint64_t blood_ui_clipboard_write_secret(uint64_t h, const uint8_t *text, uint64_t len, uint64_t ms) {
    if (!view_of(h) || !text || !len) return 0;
    @autoreleasepool {
        NSMutableData *held = [NSMutableData dataWithBytes:text length:len];
        NSMutableDictionary *how = [@{ UIPasteboardOptionLocalOnly: @YES } mutableCopy];
        if (ms) how[UIPasteboardOptionExpirationDate] = [NSDate dateWithTimeIntervalSinceNow:(double)ms / 1000.0];
        [UIPasteboard.generalPasteboard setItems:@[ @{ Plain: held } ] options:how];
        g_secret_change = UIPasteboard.generalPasteboard.changeCount;
        memset_s(held.mutableBytes, held.length, 0, held.length);
        return 1;
    }
}

uint64_t blood_ui_clipboard_forget(uint64_t h) {
    if (!view_of(h) || g_secret_change < 0 || UIPasteboard.generalPasteboard.changeCount != g_secret_change) return 0;
    g_secret_change = -1;
    UIPasteboard.generalPasteboard.items = @[];
    return 1;
}

// ------------------------------------------------------------------ the view

@implementation BloodView {
    NSData *_state;
    CADisplayLink *_link;
    CGSize _size;
    CGFloat _scale;
    BOOL _dead, _retry;
    // The finger.
    __weak UITouch *_finger;
    CGPoint _origin, _from;
    BOOL _stopped;
    BloodScroller *_scroller;
    UIScreenEdgePanGestureRecognizer *_edge;
    BOOL _back;
    // The room that the system takes.
    UIView *_above;
    UIEdgeInsets _safe;
    CGFloat _covered;
    CFTimeInterval _keyboardMoves;
    // The field. `_text` is nil for a secret and for a field that lends no text.
    uint32_t _typing, _asked;
    NSString *_text, *_nextText;
    NSRange _selected, _nextSelected;
    NSString *_marked;
    NSRange _inMarked;
    CGRect _caret;
    BOOL _byKeyboard, _richSelection;
    UIEditMenuInteraction *_editMenu API_AVAILABLE(ios(16.0));
    UITextInputStringTokenizer *_tokenizer;
}
@synthesize inputDelegate = _inputDelegate;

+ (Class)layerClass { return CAMetalLayer.class; }

- (instancetype)initWithState:(NSData *)state {
    if (!(self = [super initWithFrame:CGRectZero])) return nil;
    _state = [state copy];
    self.multipleTouchEnabled = NO;

    // Nobody sees it: it is there for UIKit's numbers. The room is larger than any list, and refilled when a movement ends.
    _scroller = [[BloodScroller alloc] initWithFrame:CGRectZero];
    _scroller.owner = self;
    _scroller.delegate = self;
    _scroller.hidden = YES;
    if (@available(iOS 16.0, *)) {
        _editMenu = [[UIEditMenuInteraction alloc] initWithDelegate:nil];
        [self addInteraction:_editMenu];
    }
    _scroller.scrollsToTop = NO;
    _scroller.directionalLockEnabled = YES;
    _scroller.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    [self addSubview:_scroller];
    [self addGestureRecognizer:_scroller.panGestureRecognizer];
    _edge = [[UIScreenEdgePanGestureRecognizer alloc] initWithTarget:self action:@selector(edge:)];
    _edge.edges = UIRectEdgeLeft;
    _edge.enabled = NO;
    [self addGestureRecognizer:_edge];
    [_scroller.panGestureRecognizer requireGestureRecognizerToFail:_edge];
    [self addGestureRecognizer:[[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(hover:)]];

    // What the keyboard leaves free, moving with it, also under a finger that pulls it down.
    _above = [[UIView alloc] initWithFrame:CGRectZero];
    _above.hidden = YES;
    _above.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:_above];
    [NSLayoutConstraint activateConstraints:@[
        [_above.topAnchor constraintEqualToAnchor:self.topAnchor],
        [_above.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
        [_above.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
        [_above.bottomAnchor constraintEqualToAnchor:self.keyboardLayoutGuide.topAnchor],
    ]];

    NSNotificationCenter *nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:self selector:@selector(leave:) name:UIApplicationDidEnterBackgroundNotification object:nil];
    [nc addObserver:self selector:@selector(come:) name:UIApplicationWillEnterForegroundNotification object:nil];
    [nc addObserver:self selector:@selector(keyboard:) name:UIKeyboardWillChangeFrameNotification object:nil];
    return self;
}

- (void)didMoveToWindow {
    [super didMoveToWindow];
    [_link invalidate];
    _link = nil;
    if (!self.window) return;
    _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
    _link.preferredFrameRateRange = CAFrameRateRangeMake(80, 120, 120);
    _link.paused = YES;
    [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    [self setNeedsLayout];
}

- (void)close {
    [_link invalidate];
    _link = nil;
    _dead = YES;
    if (_handle) blood_ios_close(_handle);
    _handle = 0;
}

- (void)dealloc {
    if (_handle) blood_ios_close(_handle);
    if (_renderer) ui_metal_destroy(_renderer);
}

- (void)leave:(NSNotification *)notification { (void)notification; self.away = YES; }
- (void)come:(NSNotification *)notification { (void)notification; self.away = NO; }

- (void)setAway:(BOOL)away {
    if (_away == away) return;
    [self letGo];
    _away = away;
    _link.paused = YES;
    if (away) return;
    // Nothing that was asked for while it was away has been drawn.
    _size = CGSizeZero;
    [self setNeedsLayout];
}

- (void)fail:(NSString *)why {
    _dead = YES;
    _link.paused = YES;
    if (_failed) _failed(why);
}

- (void)layoutSubviews {
    [super layoutSubviews];
    CGSize size = CGSizeMake(floor(self.bounds.size.width), floor(self.bounds.size.height));
    // The scale of the screen the view is on now: a phone that folds has two.
    CGFloat scale = self.traitCollection.displayScale;
    if (_dead || _away || !self.window || size.width < 1 || size.height < 1 || scale <= 0) return;
    if (_handle && _renderer && CGSizeEqualToSize(_size, size) && _scale == scale) { [self edges]; return; }
    [self letGo];
    if (!_renderer) {
        _renderer = ui_metal_create((__bridge void *)self.layer, (uint32_t)size.width, (uint32_t)size.height, (float)scale, false);
        if (!_renderer) { [self fail:@"Metal"]; return; }
    } else {
        ui_metal_resize(_renderer, (uint32_t)size.width, (uint32_t)size.height, (float)scale);
    }
    if (!_handle) {
        _handle = blood_ios_open(_state.bytes, _state.length);
        _state = nil;
        if (!_handle) { [self fail:[NSString stringWithFormat:@"trap %d", (int)blood_last_trap_code()]]; return; }
        if (_opened) _opened(_handle);
    }
    _size = size;
    _scale = scale;
    _scroller.frame = CGRectMake(0, 0, size.width, size.height);
    _scroller.contentSize = CGSizeMake(4e6, 4e6);
    [self refill];
    _safe = UIEdgeInsetsMake(-1, -1, -1, -1);
    [self edges];
    [self send:Resize mods:0 a:fixed(size.width) b:fixed(size.height) bytes:NULL length:0];
    [self drawNow];
}

- (void)safeAreaInsetsDidChange {
    [super safeAreaInsetsDidChange];
    [self setNeedsLayout];
}

// ------------------------------------------------------------------ events and frames

- (BOOL)send:(uint32_t)kind mods:(uint32_t)mods a:(int32_t)a b:(int32_t)b bytes:(const void *)bytes length:(NSUInteger)length {
    if (_dead || !_renderer || !_handle || _inFlight || !NSThread.isMainThread) return NO;
    uint64_t dropped = ui_metal_dropped_frames(_renderer);
    _inFlight = YES;
    g_view = self;
    g_handle = _handle;
    uint32_t asks = blood_ios_event(_handle, kind, mods, a, b, (uint64_t)(CACurrentMediaTime() * 1e9),
                                    UIAccessibilityIsReduceMotionEnabled(), bytes, length);
    g_handle = 0;
    g_view = nil;
    _inFlight = NO;
    if (blood_last_trap_code()) { [self fail:[NSString stringWithFormat:@"trap %d", (int)blood_last_trap_code()]]; return NO; }
    if (kind == Tick) _retry = ui_metal_dropped_frames(_renderer) != dropped;
    _controlDrag = _finger && (asks & Dragging);
    if (_richSelection && !(asks & RichSelection)) {
        if (@available(iOS 16.0, *)) [_editMenu dismissMenu];
    }
    _richSelection = (asks & RichSelection) != 0;
    _back = (asks & Back) != 0;
    _edge.enabled = _back;
    _asked = asks & WantsKeyboard ? asks >> 8 : TypingNone;
    _link.paused = _away || !(_retry || (asks & WantsFrame) || CACurrentMediaTime() < _keyboardMoves);
    [self syncTyping];
    return YES;
}

// What an event did is seen in this frame and not in the next one: from rest the link takes one more.
- (void)drawNow {
    if (!_away) [self send:Tick mods:0 a:fixed(_size.width) b:fixed(_size.height) bytes:NULL length:0];
}

- (void)event:(uint32_t)kind mods:(uint32_t)mods a:(int32_t)a b:(int32_t)b {
    BOOL rested = _link.paused;
    if ([self send:kind mods:mods a:a b:b bytes:NULL length:0] && rested) [self drawNow];
}

- (void)tick:(CADisplayLink *)link {
    (void)link;
    [self edges];
    // The drawable was not there: the whole frame once more.
    if (_retry) [self send:Resize mods:0 a:fixed(_size.width) b:fixed(_size.height) bytes:NULL length:0];
    [self drawNow];
}

- (void)wake {
    if (_away) [self send:Tick mods:0 a:fixed(_size.width) b:fixed(_size.height) bytes:NULL length:0];
    else _link.paused = NO;
}

- (void)post:(int32_t)what bytes:(NSData *)bytes {
    [self send:External mods:0 a:what b:0 bytes:bytes.bytes length:bytes.length];
    [self wake];
}

// ------------------------------------------------------------------ bars and keyboard

- (void)keyboard:(NSNotification *)notification {
    double took = [notification.userInfo[UIKeyboardAnimationDurationUserInfoKey] doubleValue];
    _keyboardMoves = CACurrentMediaTime() + took + 0.1;
    if (!_away) _link.paused = NO;
}

- (void)edges {
    if (!_handle) return;
    // Where the keyboard is on the glass while it moves; otherwise where the layout has just put the guide. What is on the glass is a frame
    // behind: after the view's room changed (a phone that folds open) it still said the room of before, and no frame followed to say otherwise.
    CALayer *now = CACurrentMediaTime() < _keyboardMoves ? (_above.layer.presentationLayer ?: _above.layer) : _above.layer;
    CGFloat covered = MAX(self.bounds.size.height - CGRectGetMaxY(now.frame), 0);
    UIEdgeInsets safe = self.safeAreaInsets;
    // With no keyboard the guide stops at the safe area, which is said already.
    if (covered <= safe.bottom + 0.5) covered = 0;
    if (UIEdgeInsetsEqualToEdgeInsets(safe, _safe) && fabs(covered - _covered) < 0.05) return;
    _safe = safe;
    _covered = covered;
    int32_t all[5] = { fixed(safe.left), fixed(safe.top), fixed(safe.right), fixed(safe.bottom), fixed(covered) };
    [self send:Edges mods:0 a:0 b:0 bytes:all length:sizeof all];
    if (!_away) _link.paused = NO;
}

// ------------------------------------------------------------------ the finger

- (void)point:(uint32_t)kind at:(CGPoint)p { [self event:kind mods:0 a:fixed(p.x) b:fixed(p.y)]; }

- (void)hover:(UIHoverGestureRecognizer *)recognizer {
    if (_finger) return;
    BOOL over = recognizer.state == UIGestureRecognizerStateBegan || recognizer.state == UIGestureRecognizerStateChanged;
    [self point:Move at:over ? [recognizer locationInView:self] : CGPointMake(-1, -1)];
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (_finger) return;
    _finger = touches.anyObject;
    _origin = [_finger locationInView:self];
    // A finger on a list that runs stops it, and presses nothing.
    _stopped = _scroller.decelerating;
    if (_stopped) { [_scroller setContentOffset:_scroller.contentOffset animated:NO]; return; }
    [self point:Down at:_origin];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    // Otherwise the finger is still where it was, or the scroller's.
    if (_finger && [touches containsObject:_finger] && _controlDrag) [self point:Move at:[_finger locationInView:self]];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (!_finger || ![touches containsObject:_finger]) return;
    CGPoint p = [_finger locationInView:self];
    _finger = nil;
    _controlDrag = NO;
    if (!_stopped) [self point:Up at:p];
    [self syncTyping];
    if (@available(iOS 16.0, *)) {
        if (!_stopped && _richSelection && self.isFirstResponder) {
            [_editMenu presentEditMenuWithConfiguration:[UIEditMenuConfiguration configurationWithIdentifier:nil sourcePoint:p]];
        }
    }
}

// Also when the scroller takes the finger.
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (_finger && [touches containsObject:_finger]) [self letGo];
}

- (void)letGo {
    BOOL pressed = _finger && !_stopped;
    _finger = nil;
    _controlDrag = NO;
    if (pressed) [self point:UI_EV_BLUR at:_origin];
}

- (void)refill {
    _scroller.delegate = nil;
    _scroller.contentOffset = CGPointMake(2e6, 2e6);
    _scroller.delegate = self;
    _from = _scroller.contentOffset;
}

- (void)scrollViewWillBeginDragging:(UIScrollView *)scroll { _from = scroll.contentOffset; }

- (void)scrollViewDidScroll:(UIScrollView *)scroll {
    CGPoint at = scroll.contentOffset;
    // Sixteenths of both places, so that nothing is lost on the way. EV_SCROLL counts as the content moves.
    int32_t a = fixed(_from.x) - fixed(at.x), b = fixed(_from.y) - fixed(at.y);
    _from = at;
    if (a || b) [self event:Scroll mods:0 a:a b:b];
}

- (void)scrollViewDidEndDragging:(UIScrollView *)scroll willDecelerate:(BOOL)on { (void)scroll; if (!on) [self refill]; }
- (void)scrollViewDidEndDecelerating:(UIScrollView *)scroll { (void)scroll; [self refill]; }

- (void)edge:(UIScreenEdgePanGestureRecognizer *)recognizer {
    if (recognizer.state != UIGestureRecognizerStateEnded || !_back) return;
    CGFloat gone = [recognizer translationInView:self].x, speed = [recognizer velocityInView:self].x;
    // As a navigation controller decides: past the middle, or thrown there.
    if (gone + speed * 0.2 > _size.width / 2) [self press:UI_KEY_ESCAPE mods:0];
}

- (void)press:(int32_t)key mods:(uint32_t)mods {
    [self send:Key mods:mods a:key b:0 bytes:NULL length:0];
    [self send:UI_EV_KEY_UP mods:mods a:key b:0 bytes:NULL length:0];
    [self drawNow];
}

// ------------------------------------------------------------------ VoiceOver

- (BOOL)accessibilityScroll:(UIAccessibilityScrollDirection)direction {
    if (direction != UIAccessibilityScrollDirectionDown && direction != UIAccessibilityScrollDirectionUp) return NO;
    [self point:Move at:CGPointMake(_size.width / 2, _size.height / 2)];
    CGFloat by = _size.height / 3 * (direction == UIAccessibilityScrollDirectionDown ? -1 : 1);
    [self event:Scroll mods:0 a:0 b:fixed(by)];
    UIAccessibilityPostNotification(UIAccessibilityPageScrolledNotification, nil);
    return YES;
}

- (BOOL)accessibilityPerformEscape {
    if (!_back) return NO;
    [self press:UI_KEY_ESCAPE mods:0];
    return YES;
}

- (void)hear:(const UiA11yNode *)nodes count:(uint64_t)count text:(const uint8_t *)p length:(uint64_t)n {
    NSArray *had = self.accessibilityElements;
    BOOL moved = had.count != count;
    NSMutableArray *ordered = [NSMutableArray arrayWithCapacity:(NSUInteger)count];
    NSMutableDictionary *next = [NSMutableDictionary dictionaryWithCapacity:(NSUInteger)count];
    for (uint64_t i = 0; i < count; i++) {
        const UiA11yNode *node = &nodes[i];
        NSNumber *key = @(node->id);
        BloodSpoken *e = _spoken[key];
        CGRect frame = CGRectMake(node->x, node->y, node->w, node->h);
        if (!moved && (!e || had[(NSUInteger)i] != e || !CGRectEqualToRect(e.accessibilityFrameInContainerSpace, frame))) moved = YES;
        if (!e) e = [[BloodSpoken alloc] initWithAccessibilityContainer:self];
        e.node = node->id;
        e.field = ui_a11y_basic_role(node->role) == UI_A11Y_ROLE_TEXT_FIELD;
        e.accessibilityLabel = span(p, n, node->label_at, node->label_len);
        e.accessibilityValue = span(p, n, node->value_at, node->value_len);
        e.accessibilityTraits = traits(node);
        BOOL menu = (node->actions & UI_A11Y_CAN_SHOW_MENU) && !(node->flags & UI_A11Y_FLAG_DISABLED);
        if (menu && !e.accessibilityCustomActions.count) {
            NSString *name = NSLocalizedString(@"Show menu", @"VoiceOver action for a row with a context menu");
            e.accessibilityCustomActions = @[[[UIAccessibilityCustomAction alloc] initWithName:name target:e selector:@selector(showMenu:)]];
        } else if (!menu && e.accessibilityCustomActions.count) {
            e.accessibilityCustomActions = nil;
        }
        e.accessibilityFrameInContainerSpace = frame;
        next[key] = e;
        [ordered addObject:e];
    }
    _spoken = next;
    self.accessibilityElements = ordered;
    if (moved) UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, nil);
}

// ------------------------------------------------------------------ typing

- (void)lend:(NSString *)text selected:(NSRange)selected {
    _nextText = text;
    _nextSelected = selected;
}

- (void)caret:(const UiImeCursor *)c {
    _caret = CGRectMake(c->x, c->y, c->w, c->h);
    [self lend:nil selected:NSMakeRange(0, 0)];
}

// After each event: whether there is a keyboard, and what it may know. It neither comes nor goes under a finger.
- (void)syncTyping {
    uint32_t kind = _asked;
    if (kind != TypingText) { _nextText = nil; _nextSelected = NSMakeRange(0, 0); }
    BOOL other = kind != _typing;
    if (other && _finger) return;
    BOOL text = !(_text == _nextText || [_text isEqualToString:_nextText]), at = !NSEqualRanges(_selected, _nextSelected);
    if (other) { _marked = nil; text = YES; }
    BOOL tell = (text || at) && !_byKeyboard && !_marked && self.isFirstResponder;
    if (tell) { [_inputDelegate textWillChange:self]; [_inputDelegate selectionWillChange:self]; }
    _typing = kind;
    _text = _nextText;
    _selected = NSMakeRange(MIN(_nextSelected.location, _text.length), 0);
    _selected.length = MIN(_nextSelected.length, _text.length - _selected.location);
    if (tell) { [_inputDelegate selectionDidChange:self]; [_inputDelegate textDidChange:self]; }
    if (kind == TypingNone) {
        if (self.isFirstResponder) [self resignFirstResponder];
    } else if (!self.isFirstResponder) {
        [self becomeFirstResponder];
    } else if (other) {
        [self reloadInputViews];
    }
}

- (BOOL)canBecomeFirstResponder { return _typing != TypingNone; }

// A piece of text on its way to Blood: in a buffer that is wiped, never in an object of this view's.
- (void)type:(NSString *)text as:(uint32_t)kind mods:(uint32_t)mods a:(int32_t)a b:(int32_t)b {
    NSUInteger n = [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding], got = 0;
    uint8_t few[64], *all = n <= sizeof few ? few : malloc(n);
    if (!all) return;
    [text getBytes:all maxLength:n usedLength:&got encoding:NSUTF8StringEncoding options:0 range:NSMakeRange(0, text.length) remainingRange:NULL];
    BOOL was = _byKeyboard;
    _byKeyboard = YES;
    [self send:kind mods:mods a:a b:b bytes:all length:got];
    // The keyboard asks for the text around the caret at once: it has to be the new one.
    [self drawNow];
    _byKeyboard = was;
    memset_s(all, n, 0, n);
    if (all != few) free(all);
}

- (void)key:(int32_t)key mods:(uint32_t)mods {
    BOOL was = _byKeyboard;
    _byKeyboard = YES;
    [self press:key mods:mods];
    _byKeyboard = was;
}

- (BOOL)hasText { return _typing == TypingSecret || !_text || _text.length || _marked.length; }

- (void)insertText:(NSString *)text {
    BOOL composed = _marked.length != 0;
    _marked = nil;
    if ([text isEqualToString:@"\n"]) {
        if (composed) [self type:@"" as:UI_EV_PREEDIT mods:0 a:0 b:0];
        [self key:UI_KEY_ENTER mods:0];
    } else {
        [self type:text as:UI_EV_COMMIT mods:composed ? UI_COMMIT_COMPOSED : 0 a:0 b:0];
    }
}

- (void)deleteBackward {
    if (_marked) { [self setMarkedText:nil selectedRange:NSMakeRange(0, 0)]; return; }
    [self key:UI_KEY_BACKSPACE mods:0];
}

- (void)paste:(id)sender {
    (void)sender;
    NSString *text = UIPasteboard.generalPasteboard.string;
    if (!text.length) return;
    if (_typing == TypingSecret || _marked.length) { [self insertText:text]; return; }
    [self type:text as:EventPaste mods:0 a:0 b:0];
}

- (BOOL)canPerformAction:(SEL)action withSender:(id)sender {
    (void)sender;
    return action == @selector(paste:) && _typing != TypingNone && UIPasteboard.generalPasteboard.hasStrings;
}

// The marked text stands where the selection is, until it is committed.
- (NSString *)seen {
    NSString *text = _text ?: @"";
    return _marked ? [text stringByReplacingCharactersInRange:_selected withString:_marked] : text;
}
- (NSRange)caretRange {
    return _marked ? NSMakeRange(_selected.location + _inMarked.location, _inMarked.length) : _selected;
}

- (void)setMarkedText:(NSString *)text selectedRange:(NSRange)selected {
    // A secret is never composed: the keyboard for one has no candidates.
    if (_typing == TypingSecret) { if (text.length) [self insertText:text]; return; }
    if (!text.length && !_marked) return;
    NSUInteger length = text.length, from = MIN(selected.location, length), to = MIN(NSMaxRange(selected), length);
    _marked = length ? [text copy] : nil;
    _inMarked = NSMakeRange(from, to - from);
    int32_t a = (int32_t)[[text substringToIndex:from] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    int32_t b = (int32_t)[[text substringToIndex:to] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    uint32_t n = (uint32_t)[text lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    [self type:text ?: @"" as:UI_EV_PREEDIT mods:n a:a b:b];
}

- (void)unmarkText {
    NSString *text = _marked;
    if (text) [self insertText:text];
}

- (NSString *)textInRange:(UITextRange *)r {
    NSRange a = ((BloodRange *)r).range;
    NSString *all = [self seen];
    if (a.location > all.length) return @"";
    return [all substringWithRange:NSMakeRange(a.location, MIN(a.length, all.length - a.location))];
}

- (void)replaceRange:(UITextRange *)r withText:(NSString *)text {
    if (_typing == TypingSecret) { if (text.length) [self insertText:text]; return; }
    [self setSelectedTextRange:r];
    // A field of several lines does not take a selection from here yet: then nothing is replaced, for it would be the wrong piece.
    if (!NSEqualRanges(_selected, ((BloodRange *)r).range)) return;
    if (text.length) [self insertText:text];
    else if (!r.isEmpty) [self key:UI_KEY_BACKSPACE mods:0];
}

- (UITextRange *)selectedTextRange { return _typing == TypingNone ? nil : range([self caretRange]); }
- (void)setSelectedTextRange:(UITextRange *)r {
    if (!r || !_text || _marked) return;
    NSRange to = ((BloodRange *)r).range;
    if (NSEqualRanges(to, _selected)) return;
    BOOL was = _byKeyboard;
    _byKeyboard = YES;
    [self send:Select mods:0 a:(int32_t)to.location b:(int32_t)NSMaxRange(to) bytes:NULL length:0];
    [self drawNow];
    _byKeyboard = was;
}

- (UITextRange *)markedTextRange { return _marked ? range(NSMakeRange(_selected.location, _marked.length)) : nil; }
- (NSDictionary<NSAttributedStringKey, id> *)markedTextStyle { return nil; }
- (void)setMarkedTextStyle:(NSDictionary<NSAttributedStringKey, id> *)style { (void)style; }
- (UITextPosition *)beginningOfDocument { return position(0); }
- (UITextPosition *)endOfDocument { return position([self seen].length); }
- (UITextRange *)textRangeFromPosition:(UITextPosition *)a toPosition:(UITextPosition *)b {
    NSUInteger x = ((BloodPosition *)a).at, y = ((BloodPosition *)b).at;
    return range(NSMakeRange(MIN(x, y), x > y ? x - y : y - x));
}
- (UITextPosition *)positionFromPosition:(UITextPosition *)p offset:(NSInteger)offset {
    NSInteger to = (NSInteger)((BloodPosition *)p).at + offset;
    return to < 0 || to > (NSInteger)[self seen].length ? nil : position((NSUInteger)to);
}
- (UITextPosition *)positionFromPosition:(UITextPosition *)p inDirection:(UITextLayoutDirection)way offset:(NSInteger)offset {
    return [self positionFromPosition:p offset:way == UITextLayoutDirectionLeft || way == UITextLayoutDirectionUp ? -offset : offset];
}
- (NSComparisonResult)comparePosition:(UITextPosition *)a toPosition:(UITextPosition *)b {
    NSUInteger x = ((BloodPosition *)a).at, y = ((BloodPosition *)b).at;
    return x < y ? NSOrderedAscending : x > y ? NSOrderedDescending : NSOrderedSame;
}
- (NSInteger)offsetFromPosition:(UITextPosition *)a toPosition:(UITextPosition *)b {
    return (NSInteger)((BloodPosition *)b).at - (NSInteger)((BloodPosition *)a).at;
}
- (id<UITextInputTokenizer>)tokenizer {
    if (!_tokenizer) _tokenizer = [[UITextInputStringTokenizer alloc] initWithTextInput:self];
    return _tokenizer;
}
- (UITextPosition *)positionWithinRange:(UITextRange *)r farthestInDirection:(UITextLayoutDirection)way {
    return way == UITextLayoutDirectionLeft || way == UITextLayoutDirectionUp ? r.start : r.end;
}
- (UITextRange *)characterRangeByExtendingPosition:(UITextPosition *)p inDirection:(UITextLayoutDirection)way {
    UITextPosition *to = [self positionFromPosition:p inDirection:way offset:1];
    return to ? [self textRangeFromPosition:p toPosition:to] : nil;
}
- (NSWritingDirection)baseWritingDirectionForPosition:(UITextPosition *)p inDirection:(UITextStorageDirection)way {
    (void)p; (void)way;
    return NSWritingDirectionNatural;
}
- (void)setBaseWritingDirection:(NSWritingDirection)way forRange:(UITextRange *)r { (void)way; (void)r; }
// Blood knows where its letters are, and draws the caret and the selection. The keyboard needs the caret alone.
- (CGRect)firstRectForRange:(UITextRange *)r { (void)r; return _caret; }
- (CGRect)caretRectForPosition:(UITextPosition *)p { (void)p; return _caret; }
- (NSArray<UITextSelectionRect *> *)selectionRectsForRange:(UITextRange *)r { (void)r; return @[]; }
- (UITextPosition *)closestPositionToPoint:(CGPoint)p { (void)p; return position(NSMaxRange([self caretRange])); }
- (UITextPosition *)closestPositionToPoint:(CGPoint)p withinRange:(UITextRange *)r { (void)r; return [self closestPositionToPoint:p]; }
- (UITextRange *)characterRangeAtPoint:(CGPoint)p { (void)p; return nil; }

// UITextInputTraits. `secureTextEntry` gives iOS's own keyboard, with nothing suggested and nothing learned.
- (BOOL)isSecureTextEntry { return _typing == TypingSecret; }
- (void)setSecureTextEntry:(BOOL)on { (void)on; }
- (UITextAutocorrectionType)autocorrectionType { return UITextAutocorrectionTypeNo; }
- (void)setAutocorrectionType:(UITextAutocorrectionType)type { (void)type; }
- (UITextAutocapitalizationType)autocapitalizationType { return UITextAutocapitalizationTypeNone; }
- (void)setAutocapitalizationType:(UITextAutocapitalizationType)type { (void)type; }
- (UITextSpellCheckingType)spellCheckingType { return UITextSpellCheckingTypeNo; }
- (void)setSpellCheckingType:(UITextSpellCheckingType)type { (void)type; }
- (UITextSmartQuotesType)smartQuotesType { return UITextSmartQuotesTypeNo; }
- (void)setSmartQuotesType:(UITextSmartQuotesType)type { (void)type; }
- (UITextSmartDashesType)smartDashesType { return UITextSmartDashesTypeNo; }
- (void)setSmartDashesType:(UITextSmartDashesType)type { (void)type; }
- (UITextSmartInsertDeleteType)smartInsertDeleteType { return UITextSmartInsertDeleteTypeNo; }
- (void)setSmartInsertDeleteType:(UITextSmartInsertDeleteType)type { (void)type; }

// A keyboard on a desk. Letters come by insertText.
- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    UIKey *key = presses.anyObject.key;
    int32_t code = 0;
    switch (key ? key.keyCode : 0) {
        case UIKeyboardHIDUsageKeyboardEscape: code = UI_KEY_ESCAPE; break;
        case UIKeyboardHIDUsageKeyboardTab: code = UI_KEY_TAB; break;
        case UIKeyboardHIDUsageKeyboardUpArrow: code = UI_KEY_UP; break;
        case UIKeyboardHIDUsageKeyboardDownArrow: code = UI_KEY_DOWN; break;
        case UIKeyboardHIDUsageKeyboardLeftArrow: code = UI_KEY_LEFT; break;
        case UIKeyboardHIDUsageKeyboardRightArrow: code = UI_KEY_RIGHT; break;
        case UIKeyboardHIDUsageKeyboardReturnOrEnter: if (_typing == TypingNone) code = UI_KEY_ENTER; break;
        default: break;
    }
    // While something is composed, the arrows and the rest are the keyboard's.
    if (!code || _marked) { [super pressesBegan:presses withEvent:event]; return; }
    UIKeyModifierFlags with = key.modifierFlags;
    [self press:code mods:(code == UI_KEY_TAB ? 32u : 0u) | (with & UIKeyModifierCommand ? 1u : 0u) | (with & UIKeyModifierShift ? 2u : 0u)
                          | (with & UIKeyModifierAlternate ? 4u : 0u) | (with & UIKeyModifierControl ? 8u : 0u)];
}
@end

// ------------------------------------------------------------------ the rest of what Blood calls

uint64_t blood_ui_a11y_update(uint64_t h, const UiA11yNode *nodes, uint64_t count, const uint64_t *removed, uint64_t removed_count,
    const uint8_t *p, uint64_t n, uint64_t focus, uint64_t focus_changed) {
    (void)focus; (void)focus_changed;
    BloodView *v = view_of(h);
    // ui.ios sends all that is seen each time, so what is gone is not in it.
    if (!v || count > UINT32_MAX || (count && !nodes) || (removed_count && !removed) || (n && !p)) return 0;
    @autoreleasepool {
        // One text field without a place is the text of the field that has the focus, for the keyboard: never VoiceOver's.
        if (count == 1 && nodes[0].role == UI_A11Y_ROLE_TEXT_FIELD && nodes[0].w == 0.0f && nodes[0].h == 0.0f) {
            uint32_t from = nodes[0].pos_in_set, to = MAX(nodes[0].set_size, from);
            [v lend:span(p, n, nodes[0].value_at, nodes[0].value_len) ?: @"" selected:NSMakeRange(from, to - from)];
        } else {
            [v hear:nodes count:count text:p length:n];
        }
    }
    return 1;
}

uint64_t blood_ui_a11y_announce(uint64_t h, const uint8_t *p, uint64_t n, uint64_t polite) {
    if (!view_of(h) || !p || !n || n > UINT32_MAX) return 0;
    @autoreleasepool {
        NSString *said = span(p, n, 0, (uint32_t)n);
        if (!said.length) return 0;
        UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, [[NSAttributedString alloc]
            initWithString:said attributes:@{ UIAccessibilitySpeechAttributeQueueAnnouncement: @(polite != 0) }]);
    }
    return 1;
}

uint64_t blood_ui_set_ime_cursor(uint64_t h, const UiImeCursor *cursor, uint64_t count) {
    BloodView *v = view_of(h);
    if (!v || count != 1 || !cursor) return 0;
    [v caret:cursor];
    return 1;
}
