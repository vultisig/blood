// Native macOS accessibility cache (pkg/ui/mac/a11y_mac.m):
// Bridges incremental ui.engine.Access / TreeUpdate diffs (UiA11yNode) to persistent
// NSAccessibilityElement objects without touching mut App state during VoiceOver queries.
// Works headless when ns_view_or_null == NULL (zero display wakes or AppKit windows).
#if !__has_feature(objc_arc)
#error "pkg/ui/mac requires -fobjc-arc"
#endif
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "ui_abi.h"
#include "a11y_map.h"
#include "../ui_text_area.h"
#if __has_include(<CoreFoundation/CoreFoundation.h>) // Not in the stand-in for AppKit of the tests.
#include "secret_text_mac.h"
#define UI_AX_WIPED_STRINGS 1
#endif

typedef struct {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} UiCursorRect;
_Static_assert(sizeof(UiCursorRect) == 16, "UiCursorRect must have no padding");

#define A11Y_MAX_PARENT_DEPTH 128u

static NSAccessibilityActionName const kScrollToVisible = @"AXScrollToVisible";

@class UiA11yStore;

static NSString *utf8_slice(const uint8_t *bytes, uint64_t total, uint32_t at, uint32_t len) {
    if (!bytes || len == 0u) return @"";
    uint64_t start = (uint64_t)at;
    uint64_t span = (uint64_t)len;
    if (start > total || span > total - start) return @"";
#ifdef UI_AX_WIPED_STRINGS
    // Overwritten when the last element that says it is gone.
    NSString *s = (NSString *)CFBridgingRelease(mac_secret_string(bytes + start, span));
#else
    NSString *s = [[NSString alloc] initWithBytes:bytes + start
                                           length:(NSUInteger)span
                                         encoding:NSUTF8StringEncoding];
#endif
    if (!s) {
        // Invalid UTF-8 bytes fall back to lossy ASCII '?' replacement rather than returning nil.
        NSMutableString *safe = [NSMutableString stringWithCapacity:(NSUInteger)span];
        for (uint64_t i = 0; i < span; i++) {
            uint8_t b = bytes[start + i];
            unichar ch = (b < 128u) ? (unichar)b : (unichar)'?';
            [safe appendFormat:@"%C", ch];
        }
        return safe;
    }
    return s;
}

@interface UiA11yElement : NSAccessibilityElement
@property (nonatomic, weak)   UiA11yStore *store;
@property (nonatomic, assign) uint64_t     nodeId;
@property (nonatomic, assign) uint64_t     parentId;
@property (nonatomic, assign) uint8_t      roleRaw;
@property (nonatomic, assign) uint8_t      flagsRaw;
@property (nonatomic, assign) float        relX;
@property (nonatomic, assign) float        relY;
@property (nonatomic, assign) float        relW;
@property (nonatomic, assign) float        relH;
@property (nonatomic, assign) uint32_t     posInSet;
@property (nonatomic, assign) uint32_t     setSize;
@property (nonatomic, copy)   NSString    *labelText;
@property (nonatomic, copy)   NSString    *valueText;
// A shown secret that the app lets a screen reader read: bytes of ours, wiped when they change or
// go. A string is made from them only when it is asked for.
@property (nonatomic, assign) uint8_t     *secretBytes;
@property (nonatomic, assign) size_t       secretLen;
@property (nonatomic, copy)   NSString    *helpText;
@property (nonatomic, copy)   NSString    *tagText;
@property (nonatomic, assign) uint16_t     actionBits;
@property (nonatomic, assign) uint32_t     level;
@property (nonatomic, assign) float        rangeNow;
@property (nonatomic, assign) float        rangeMin;
@property (nonatomic, assign) float        rangeMax;
// A row nobody has built: `listId` is its list and `posInSet` its place, and `nodeId` is 0.
// The object stays the same when the row is built and when it goes again, so a reader that
// stands on it keeps its place.
@property (nonatomic, assign) uint64_t     listId;
@property (nonatomic, assign) NSUInteger   orderIndex;
@property (nonatomic, assign) uint64_t     seenSeq;
@property (nonatomic, assign) uint64_t     addedSeq;
@property (nonatomic, assign) uint8_t      visitState;
@property (nonatomic, strong) NSMutableArray<UiA11yElement *> *childList;
// A list only: rows asked for while they were not built, by position from 1.
@property (nonatomic, strong) NSMutableDictionary<NSNumber *, UiA11yElement *> *standIns;
- (UiA11yNode)record;
- (BOOL)takesSelection;
- (void)settle;
- (void)invalidateElement;
- (void)wipeSecret;
- (BOOL)takeSecret:(const uint8_t *)bytes length:(size_t)len;
@end

// A plain field that can be edited. No variables of its own: an element becomes one, and stops being one (settle).
@interface UiA11yPlainField : UiA11yElement
@end

@interface UiA11yStore : NSObject
@property (nonatomic, weak)   NSView *hostView;
@property (nonatomic, assign) UiA11yActionCb actionCb;
@property (nonatomic, assign) void *actionCtx;
@property (nonatomic, assign) UiA11yEmbedFn embedFn;
@property (nonatomic, assign) void *embedCtx;
@property (nonatomic, assign) float uiScale;
@property (nonatomic, assign) uint64_t focusId;
@property (nonatomic, assign) uint64_t updateSeq;
@property (nonatomic, strong) NSMutableDictionary<NSNumber *, UiA11yElement *> *byId;
@property (nonatomic, strong) NSMutableArray<UiA11yElement *> *order;
@property (nonatomic, strong) NSMutableArray<UiA11yElement *> *roots;
@property (nonatomic, strong) NSMutableSet<UiA11yElement *> *textFields;
// The texts of the editors of many lines, by node: ours, and overwritten when they go.
@property (nonatomic, assign) UiTextArea *areas;
- (UiTextArea *)areaOf:(uint64_t)nodeId;
- (BOOL)takeArea:(const uint8_t *)msg length:(uint64_t)len;
- (void)dropArea:(uint64_t)nodeId;
- (NSRect)screenRect:(const float *)rect;
- (NSPoint)windowPoint:(NSPoint)screen;
- (NSRect)viewFrameForElement:(UiA11yElement *)el;
- (NSRect)screenFrameForElement:(UiA11yElement *)el;
- (void)emitAction:(uint32_t)action nodeId:(uint64_t)nodeId;
- (void)rebuildLinks;
- (NSArray<UiA11yElement *> *)shown:(NSArray<UiA11yElement *> *)kids in:(UiA11yElement *)owner;
- (NSArray<UiA11yElement *> *)rowsOf:(UiA11yElement *)list;
- (UiA11yElement *)takeStandInFor:(const UiA11yNode *)n;
- (void)keepStandIn:(UiA11yElement *)el;
@end

@implementation UiA11yElement

- (instancetype)initWithNodeId:(uint64_t)nid store:(UiA11yStore *)store {
    self = [super init];
    if (self) {
        _nodeId = nid;
        _store = store;
        _labelText = @"";
        _valueText = @"";
        _helpText = @"";
        _tagText = @"";
        _childList = [NSMutableArray array];
    }
    return self;
}

- (void)wipeSecret {
    if (_secretBytes) {
        memset(_secretBytes, 0, _secretLen);
        __asm__ __volatile__("" : : "r"(_secretBytes) : "memory"); // Keeps the store.
        free(_secretBytes);
    }
    _secretBytes = NULL;
    _secretLen = 0u;
}

// Returns whether the bytes are other ones than before.
- (BOOL)takeSecret:(const uint8_t *)bytes length:(size_t)len {
    if (len == _secretLen && (len == 0u || memcmp(bytes, _secretBytes, len) == 0)) return NO;
    [self wipeSecret];
    if (len > 0u) _secretBytes = (uint8_t *)malloc(len);
    if (_secretBytes) {
        memcpy(_secretBytes, bytes, len);
        _secretLen = len;
    }
    return YES;
}

- (void)dealloc { [self wipeSecret]; }

// The text of an editor of many lines, or NULL: this is no such editor. A secure field never has one.
- (UiTextArea *)area {
    return self.roleRaw == UI_A11Y_ROLE_TEXT_FIELD && self.nodeId != 0uLL ? [self.store areaOf:self.nodeId] : NULL;
}

- (NSString *)textOf:(UiTextSpan)span in:(const UiTextArea *)a {
    size_t len = 0u;
    const uint8_t *bytes = ui_text_slice(a, span, &len);
    return bytes && len > 0u && len <= UINT32_MAX ? utf8_slice(bytes, len, 0u, (uint32_t)len) : @"";
}

// The part of a range that is in the text.
static UiTextSpan area_span(const UiTextArea *a, NSRange r) {
    uint32_t from = r.location < a->units ? (uint32_t)r.location : a->units;
    uint32_t left = a->units - from;
    return (UiTextSpan){ from, r.length < left ? (uint32_t)r.length : left };
}

// Enough of the wire record for a11y_map.h to answer from.
- (UiA11yNode)record {
    return (UiA11yNode){
        .id = self.nodeId, .role = self.roleRaw, .flags = self.flagsRaw, .actions = self.actionBits, .level = self.level,
        .label_len = self.labelText.length > 0 ? 1u : 0u, .value_len = self.hasValue ? 1u : 0u,
        .help_len = self.helpText.length > 0 ? 1u : 0u, .tag_len = self.tagText.length > 0 ? 1u : 0u,
        .range_now = self.rangeNow, .range_min = self.rangeMin, .range_max = self.rangeMax,
    };
}

- (BOOL)hasValue {
    UiTextArea *a = [self area];
    return a ? a->len > 0u : self.valueText.length > 0 || self.secretLen > 0u;
}

- (BOOL)valueRepeatsLabel {
    return self.valueText.length > 0 && [self.labelText isEqualToString:self.valueText];
}

- (UiAxName)nameKind {
    return ui_ax_name(self.roleRaw, self.labelText.length > 0, self.hasValue && !self.valueRepeatsLabel);
}

- (UiAxValue)valueKind {
    UiA11yNode n = [self record];
    return ui_ax_value(&n, self.labelText.length > 0, self.hasValue, self.valueRepeatsLabel);
}

- (BOOL)isAccessibilityElement {
    UiA11yNode n = [self record];
    return ui_ax_is_layout(&n) ? NO : YES;
}

- (NSAccessibilityRole)accessibilityRole {
    if ([self area]) return @"AXTextArea";
    return @(ui_ax_role(self.roleRaw));
}

- (NSAccessibilitySubrole)accessibilitySubrole {
    const char *sub = ui_ax_subrole(self.roleRaw);
    return sub ? @(sub) : nil;
}

// macOS says the role in the reader's own language. The place in a list is in the index and the
// row count, not in the words for the role.
- (NSString *)accessibilityRoleDescription {
    return NSAccessibilityRoleDescription(self.accessibilityRole, self.accessibilitySubrole);
}

- (NSString *)accessibilityLabel {
    return self.nameKind == UI_AX_NAME_LABEL ? self.labelText : nil;
}

- (NSString *)accessibilityTitle {
    return self.nameKind == UI_AX_NAME_TITLE ? self.labelText : nil;
}

- (NSString *)accessibilityHelp {
    return self.helpText.length > 0 ? self.helpText : nil;
}

- (NSString *)accessibilityIdentifier {
    return self.tagText.length > 0 ? self.tagText : nil;
}

- (id)accessibilityValue {
    UiTextArea *a = [self area];
    if (a) return [self textOf:(UiTextSpan){ 0u, a->units } in:a];
    UiA11yNode n = [self record];
    switch (self.valueKind) {
        case UI_AX_VALUE_TEXT:
            if (self.secretLen == 0u) return self.valueText;
            return [[NSString alloc] initWithBytes:self.secretBytes length:self.secretLen encoding:NSUTF8StringEncoding];
        case UI_AX_VALUE_NAME:  return self.labelText;
        case UI_AX_VALUE_STATE: return @(ui_ax_state(&n, [self.valueText isEqualToString:@"mixed"]));
        case UI_AX_VALUE_RANGE: return @(self.rangeNow);
        case UI_AX_VALUE_LEVEL: return @(self.level);
        case UI_AX_VALUE_NONE:  return nil;
    }
    return nil;
}

- (id)accessibilityMinValue {
    UiA11yNode n = [self record];
    return ui_ax_has_range(&n) ? @(self.rangeMin) : nil;
}

- (id)accessibilityMaxValue {
    UiA11yNode n = [self record];
    return ui_ax_has_range(&n) ? @(self.rangeMax) : nil;
}

// The OS may retain a removed object across a later reuse of the same id.
- (void)invalidateElement {
    [self wipeSecret];
    self.store = nil;
    self.flagsRaw = UI_A11Y_FLAG_DISABLED;
    [self settle];
    [self.childList removeAllObjects];
    for (UiA11yElement *el in self.standIns.allValues) [el invalidateElement];
    self.standIns = nil;
}

- (BOOL)isAccessibilityEnabled {
    return (self.flagsRaw & UI_A11Y_FLAG_DISABLED) == 0u;
}

- (BOOL)isAccessibilitySelected {
    return (self.flagsRaw & UI_A11Y_FLAG_SELECTED) != 0u;
}

- (BOOL)isAccessibilityExpanded {
    return (self.flagsRaw & UI_A11Y_FLAG_EXPANDED) != 0u;
}

- (BOOL)isAccessibilityFocused {
    UiA11yStore *st = self.store;
    return st != nil && st.focusId == self.nodeId && self.nodeId != 0uLL;
}

- (NSInteger)accessibilityNumberOfCharacters {
    // Not even how long a secret is.
    if (self.roleRaw == UI_A11Y_ROLE_SECURE_FIELD) return 0;
    UiTextArea *a = [self area];
    if (a) return (NSInteger)a->units;
    return (NSInteger)self.valueText.length;
}

- (NSRange)accessibilitySelectedTextRange {
    // The input method counts in a part of a long text; the area has the places in all of it.
    UiTextArea *a = [self area];
    if (a) return self.isAccessibilityFocused ? NSMakeRange(a->sel_from, a->sel_to - a->sel_from) : NSMakeRange(NSNotFound, 0);
    NSView *view = self.store.hostView;
    if (self.roleRaw != UI_A11Y_ROLE_TEXT_FIELD || !self.isAccessibilityFocused ||
        ![view conformsToProtocol:@protocol(NSTextInputClient)]) return NSMakeRange(NSNotFound, 0);
    NSRange r = [(id<NSTextInputClient>)view selectedRange];
    // The host value excludes a marked, provisional replacement.
    if (r.location > self.valueText.length) return NSMakeRange(NSNotFound, 0);
    return NSMakeRange(r.location, MIN(r.length, self.valueText.length - r.location));
}

// A plain field's alone, one line or many. Not a secret one's: where its caret can go tells how long it is.
- (BOOL)takesSelection {
    return self.roleRaw == UI_A11Y_ROLE_TEXT_FIELD && [self takesActions]
        && (self.flagsRaw & (UI_A11Y_FLAG_READ_ONLY | UI_A11Y_FLAG_SECURE)) == 0u;
}

- (NSString *)accessibilitySelectedText {
    NSRange r = [self accessibilitySelectedTextRange];
    if (r.location == NSNotFound) return nil;
    UiTextArea *a = [self area];
    return a ? [self textOf:area_span(a, r) in:a] : [self.valueText substringWithRange:r];
}

// By lines and places, for an editor of many lines alone: isAccessibilitySelectorAllowed: hides these
// everywhere else, and what they answer there says nothing.
- (NSInteger)accessibilityInsertionPointLineNumber {
    UiTextArea *a = [self area];
    UiTextSpan s;
    return a ? (NSInteger)ui_text_line(a, UINT32_MAX, a->sel_to, &s) : 0;
}

- (NSInteger)accessibilityLineForIndex:(NSInteger)index {
    UiTextArea *a = [self area];
    UiTextSpan s;
    if (!a || index < 0) return 0;
    return (NSInteger)ui_text_line(a, UINT32_MAX, (uint64_t)index < a->units ? (uint32_t)index : a->units, &s);
}

- (NSRange)accessibilityRangeForLine:(NSInteger)line {
    UiTextArea *a = [self area];
    UiTextSpan s;
    if (!a || line < 0 || (uint64_t)line >= UINT32_MAX ||
        ui_text_line(a, (uint32_t)line, UINT32_MAX, &s) != (uint32_t)line) return NSMakeRange(NSNotFound, 0);
    return NSMakeRange(s.from, s.units);
}

- (NSString *)accessibilityStringForRange:(NSRange)range {
    UiTextArea *a = [self area];
    return a && range.location <= a->units ? [self textOf:area_span(a, range) in:a] : nil;
}

- (NSAttributedString *)accessibilityAttributedStringForRange:(NSRange)range {
    NSString *s = [self accessibilityStringForRange:range];
    return s ? [[NSAttributedString alloc] initWithString:s] : nil;
}

// What is out of view has no place on the screen: then the editor's own.
- (NSRect)accessibilityFrameForRange:(NSRange)range {
    UiTextArea *a = [self area];
    float r[4];
    if (!a || !ui_text_rect(a, area_span(a, range), r)) return [self accessibilityFrame];
    return [self.store screenRect:r];
}

- (NSRange)accessibilityRangeForPosition:(NSPoint)point {
    UiTextArea *a = [self area];
    UiTextSpan s;
    if (!a) return NSMakeRange(NSNotFound, 0);
    NSPoint p = [self.store windowPoint:point];
    if (!ui_text_at_point(a, (float)p.x, (float)p.y, &s)) return NSMakeRange(NSNotFound, 0);
    return NSMakeRange(s.from, s.units);
}

- (NSRange)accessibilityVisibleCharacterRange {
    UiTextArea *a = [self area];
    UiTextSpan s = a ? ui_text_seen(a) : (UiTextSpan){ 0u, 0u };
    return NSMakeRange(s.from, s.units);
}

- (void)setAccessibilityFocused:(BOOL)focused {
    if (!focused) return;
    if (self.nodeId == 0uLL) { [self scrollToVisible]; return; }
    UiA11yStore *st = self.store;
    if (st) [st emitAction:UI_A11Y_ACT_FOCUS nodeId:self.nodeId];
}

- (NSInteger)accessibilityIndex {
    return self.posInSet > 0u ? (NSInteger)(self.posInSet - 1u) : 0;
}

- (NSInteger)accessibilityRowCount {
    if (self.roleRaw == UI_A11Y_ROLE_LIST && self.childList.count > 0) {
        for (UiA11yElement *child in self.childList) {
            if (child.setSize > 0u) return (NSInteger)child.setSize;
        }
        return (NSInteger)self.childList.count;
    }
    return 0;
}

- (NSArray *)accessibilityRows {
    UiA11yStore *st = self.store;
    return st && self.roleRaw == UI_A11Y_ROLE_LIST ? [st rowsOf:self] : nil;
}

- (NSArray *)accessibilityVisibleRows {
    if (self.roleRaw != UI_A11Y_ROLE_LIST) return nil;
    NSMutableArray *rows = [NSMutableArray array];
    for (UiA11yElement *child in self.childList) if (child.setSize > 0u) [rows addObject:child];
    return rows;
}

- (NSArray *)accessibilitySelectedRows {
    if (self.roleRaw != UI_A11Y_ROLE_LIST) return nil;
    NSMutableArray *rows = [NSMutableArray array];
    for (UiA11yElement *child in self.childList) if (child.isAccessibilitySelected) [rows addObject:child];
    return rows;
}

- (NSArray *)accessibilityTabs {
    if (self.roleRaw != UI_A11Y_ROLE_TAB_LIST) return nil;
    return [self accessibilityChildren];
}

- (id)accessibilityParent {
    UiA11yStore *st = self.store;
    if (!st) return nil;
    // Boxes that only lay things out are left out of the tree, upwards as well as downwards.
    uint64_t up = self.nodeId != 0uLL ? self.parentId : self.listId;
    for (uint32_t depth = 0u; up != 0uLL && depth < A11Y_MAX_PARENT_DEPTH; depth++) {
        UiA11yElement *p = st.byId[@(up)];
        if (!p || p == self) break;
        if ([p isAccessibilityElement]) return p;
        up = p.parentId;
    }
    return st.hostView;
}

- (NSArray *)accessibilityChildren {
    UiA11yStore *st = self.store;
    if (!st) return @[];
    if (self.roleRaw == UI_A11Y_ROLE_LIST) return [st rowsOf:self];
    if (self.roleRaw == UI_A11Y_ROLE_EMBED && self.level > 0u && st.embedFn) {
        // A native view is read where the page has it, not after the page.
        NSView *view = (__bridge NSView *)st.embedFn(st.embedCtx, self.level - 1u);
        if (view) {
            [view setAccessibilityParent:self];
            return NSAccessibilityUnignoredChildren(@[ view ]);
        }
    }
    return [st shown:self.childList in:self];
}

- (NSRect)accessibilityFrame {
    UiA11yStore *st = self.store;
    return st ? [st screenFrameForElement:self] : NSZeroRect;
}

// Nothing can be done to a disabled control, or to a row that is not built.
- (BOOL)takesActions {
    return self.nodeId != 0uLL && (self.flagsRaw & UI_A11Y_FLAG_DISABLED) == 0u;
}

- (BOOL)ask:(uint32_t)action if:(BOOL)allowed {
    UiA11yStore *st = self.store;
    if (!allowed || !st || ![self takesActions]) return NO;
    [st emitAction:action nodeId:self.nodeId];
    return YES;
}

- (BOOL)accessibilityPerformPress {
    return [self ask:UI_A11Y_ACT_PRESS if:ui_ax_can_press(self.roleRaw)];
}

- (BOOL)accessibilityPerformIncrement {
    return [self ask:UI_A11Y_ACT_INCREMENT if:(self.actionBits & UI_A11Y_CAN_INCREMENT) != 0u];
}

- (BOOL)accessibilityPerformDecrement {
    return [self ask:UI_A11Y_ACT_DECREMENT if:(self.actionBits & UI_A11Y_CAN_DECREMENT) != 0u];
}

- (BOOL)accessibilityPerformShowMenu {
    return [self ask:UI_A11Y_ACT_SHOW_MENU if:(self.actionBits & UI_A11Y_CAN_SHOW_MENU) != 0u];
}

// Only what a node can do is offered: without this every element would claim every action whose
// method exists above.
- (BOOL)isAccessibilitySelectorAllowed:(SEL)selector {
    if (selector == @selector(accessibilityLineForIndex:) || selector == @selector(accessibilityRangeForLine:) ||
        selector == @selector(accessibilityStringForRange:) || selector == @selector(accessibilityAttributedStringForRange:) ||
        selector == @selector(accessibilityFrameForRange:) || selector == @selector(accessibilityRangeForPosition:) ||
        selector == @selector(accessibilityVisibleCharacterRange) ||
        selector == @selector(accessibilityInsertionPointLineNumber)) return [self area] != NULL;
    if (selector == @selector(setAccessibilitySelectedTextRange:)) return [self takesSelection];
    // NSAccessibilityElement would keep what these are given, and nothing would come of it.
    if (selector == @selector(setAccessibilitySelectedText:) || selector == @selector(setAccessibilityValue:) ||
        selector == @selector(setAccessibilityVisibleCharacterRange:)) return NO;
    if (selector == @selector(accessibilityPerformPress)) return [self takesActions] && ui_ax_can_press(self.roleRaw);
    if (selector == @selector(accessibilityPerformIncrement)) return [self takesActions] && (self.actionBits & UI_A11Y_CAN_INCREMENT) != 0u;
    if (selector == @selector(accessibilityPerformDecrement)) return [self takesActions] && (self.actionBits & UI_A11Y_CAN_DECREMENT) != 0u;
    if (selector == @selector(accessibilityPerformShowMenu)) return [self takesActions] && (self.actionBits & UI_A11Y_CAN_SHOW_MENU) != 0u;
    return [super isAccessibilitySelectorAllowed:selector];
}

- (void)scrollToVisible {
    UiA11yStore *st = self.store;
    if (!st) return;
    if (self.nodeId != 0uLL) [st emitAction:UI_A11Y_ACT_REVEAL nodeId:self.nodeId];
    else [st emitAction:ui_ax_row_event(self.posInSet) nodeId:self.listId];
}

// Scrolling to an element has no method in the NSAccessibility protocol, only this action name,
// which VoiceOver sends as its cursor moves. The methods are the older interface to actions. AppKit
// declares it for every object, but NSAccessibilityElement does not implement it: a call to super
// here raises, and the element then answers with an error instead of its actions.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#pragma clang diagnostic ignored "-Wdeprecated-implementations"
- (NSArray<NSAccessibilityActionName> *)accessibilityActionNames {
    NSMutableArray<NSAccessibilityActionName> *names = [NSMutableArray array];
    if ([self isAccessibilitySelectorAllowed:@selector(accessibilityPerformPress)]) [names addObject:NSAccessibilityPressAction];
    if ([self isAccessibilitySelectorAllowed:@selector(accessibilityPerformIncrement)]) [names addObject:NSAccessibilityIncrementAction];
    if ([self isAccessibilitySelectorAllowed:@selector(accessibilityPerformDecrement)]) [names addObject:NSAccessibilityDecrementAction];
    if ([self isAccessibilitySelectorAllowed:@selector(accessibilityPerformShowMenu)]) [names addObject:NSAccessibilityShowMenuAction];
    [names addObject:kScrollToVisible];
    return names;
}

- (NSString *)accessibilityActionDescription:(NSAccessibilityActionName)action {
    return NSAccessibilityActionDescription(action);
}

- (void)accessibilityPerformAction:(NSAccessibilityActionName)action {
    if ([action isEqualToString:kScrollToVisible]) [self scrollToVisible];
    else if ([action isEqualToString:NSAccessibilityPressAction]) [self accessibilityPerformPress];
    else if ([action isEqualToString:NSAccessibilityIncrementAction]) [self accessibilityPerformIncrement];
    else if ([action isEqualToString:NSAccessibilityDecrementAction]) [self accessibilityPerformDecrement];
    else if ([action isEqualToString:NSAccessibilityShowMenuAction]) [self accessibilityPerformShowMenu];
}
#pragma clang diagnostic pop

// What a selection can be set in. macOS 26.6 says "settable" of AXSelectedTextRange for every object whose class has
// this setter, whatever isAccessibilitySelectorAllowed: answers (measured): a password would promise it too.
- (void)settle {
    Class c = [self takesSelection] ? [UiA11yPlainField class] : [UiA11yElement class];
    if (object_getClass(self) != c) object_setClass(self, c);
}

- (id)accessibilityHitTest:(NSPoint)point {
    NSArray<UiA11yElement *> *kids = self.childList;
    for (NSInteger i = (NSInteger)kids.count - 1; i >= 0; i--) {
        UiA11yElement *child = kids[(NSUInteger)i];
        id hit = [child accessibilityHitTest:point];
        if (hit) return hit;
    }
    if (!NSPointInRect(point, [self accessibilityFrame])) return nil;
    return [self isAccessibilityElement] ? self : [self accessibilityParent];
}

@end

@implementation UiA11yPlainField
// Asks for it: the answer to accessibilitySelectedTextRange is the new one once the app has drawn.
- (void)setAccessibilitySelectedTextRange:(NSRange)range {
    UiA11yStore *st = self.store;
    if (!st || ![self takesSelection] || range.location == (NSUInteger)NSNotFound) return;
    uint64_t units = (uint64_t)[self accessibilityNumberOfCharacters];
    if (range.location > units) return;
    uint64_t left = units - range.location;
    if (!self.isAccessibilityFocused) [st emitAction:UI_A11Y_ACT_FOCUS nodeId:self.nodeId];
    [st emitAction:ui_ax_place_event(UI_A11Y_ACT_CARET, range.location, units) nodeId:self.nodeId];
    if (range.length > 0u && left > 0u)
        [st emitAction:ui_ax_place_event(UI_A11Y_ACT_SELECT_TO, range.location + (range.length < left ? range.length : left), units) nodeId:self.nodeId];
}

@end

static bool is_field_role(uint8_t role) {
    return role == UI_A11Y_ROLE_TEXT_FIELD || role == UI_A11Y_ROLE_SECURE_FIELD;
}

static uint64_t next_update_seq(UiA11yStore *st) {
    st.updateSeq += 1uLL;
    if (st.updateSeq == 0uLL) {
        for (UiA11yElement *el in st.byId.allValues) {
            el.seenSeq = 0uLL;
            el.addedSeq = 0uLL;
        }
        st.updateSeq = 1uLL;
    }
    return st.updateSeq;
}

@implementation UiA11yStore

- (instancetype)initWithView:(NSView *)view cb:(UiA11yActionCb)cb ctx:(void *)ctx {
    self = [super init];
    if (self) {
        _hostView = view;
        _actionCb = cb;
        _actionCtx = ctx;
        _uiScale = 1.0f;
        _focusId = 0uLL;
        _updateSeq = 0uLL;
        _byId = [NSMutableDictionary dictionary];
        _order = [NSMutableArray array];
        _roots = [NSMutableArray array];
        _textFields = [NSMutableSet set];
    }
    return self;
}

- (NSRect)viewFrameForElement:(UiA11yElement *)el {
    double ax = isfinite(el.relX) ? (double)el.relX : 0.0;
    double ay = isfinite(el.relY) ? (double)el.relY : 0.0;
    uint64_t pid = el.parentId;
    uint32_t depth = 0u;
    while (pid != 0uLL && depth < A11Y_MAX_PARENT_DEPTH) {
        UiA11yElement *p = self.byId[@(pid)];
        if (!p || p == el) break;
        if (isfinite(p.relX)) ax += (double)p.relX;
        if (isfinite(p.relY)) ay += (double)p.relY;
        pid = p.parentId;
        depth++;
    }
    double rw = (isfinite(el.relW) && el.relW > 0.0f) ? (double)el.relW : 0.0;
    double rh = (isfinite(el.relH) && el.relH > 0.0f) ? (double)el.relH : 0.0;
    double sc = (isfinite(self.uiScale) && self.uiScale > 0.0f) ? (double)self.uiScale : 1.0;
    return NSMakeRect(ax * sc, ay * sc, rw * sc, rh * sc);
}

- (NSRect)screenFrameForElement:(UiA11yElement *)el {
    NSRect vr = [self viewFrameForElement:el];
    NSView *view = self.hostView;
    if (!view || !view.window) return vr;
    NSRect wr = [view convertRect:vr toView:nil];
    return [view.window convertRectToScreen:wr];
}

- (UiTextArea *)areaOf:(uint64_t)nodeId {
    UiTextArea *a = self.areas;
    while (a && a->id != nodeId) a = a->next;
    return a;
}

- (BOOL)takeArea:(const uint8_t *)msg length:(uint64_t)len {
    if (!msg || (len != 8uLL && len < UI_TEXT_AREA_HEAD) || len > SIZE_MAX) return NO;
    uint64_t nodeId = ui_text_id(msg);
    if (nodeId == 0uLL) return NO;
    if (len == 8uLL) { [self dropArea:nodeId]; return YES; }
    // A text goes when its node does, so one without a node would stay.
    UiA11yElement *el = self.byId[@(nodeId)];
    if (el.roleRaw != UI_A11Y_ROLE_TEXT_FIELD) return NO;
    UiTextArea *a = [self areaOf:nodeId];
    BOOL fresh = a == NULL;
    if (fresh) {
        // A piece, also one at place 0, is not the whole.
        if (ui_text_u32(msg + 12) != UI_TEXT_AREA_ALL || !(a = calloc(1u, sizeof *a))) return NO;
        a->id = nodeId;
    }
    bool changed = false;
    if (!ui_text_area_take(a, msg, (size_t)len, &changed)) {
        if (fresh) free(a);
        return NO;
    }
    if (fresh) { a->next = self.areas; self.areas = a; }
    if (changed && self.hostView.window)
        NSAccessibilityPostNotification(el, NSAccessibilityValueChangedNotification);
    return YES;
}

// 0 drops them all.
- (void)dropArea:(uint64_t)nodeId {
    UiTextArea *kept = NULL;
    for (UiTextArea *a = self.areas; a;) {
        UiTextArea *next = a->next;
        if (nodeId == 0uLL || a->id == nodeId) { ui_text_area_clear(a); free(a); }
        else { a->next = kept; kept = a; }
        a = next;
    }
    self.areas = kept;
}

- (void)dealloc { [self dropArea:0uLL]; }

- (double)pointScale { return (isfinite(self.uiScale) && self.uiScale > 0.0f) ? (double)self.uiScale : 1.0; }

- (NSRect)screenRect:(const float *)rect {
    double sc = [self pointScale];
    NSRect vr = NSMakeRect((double)rect[0] * sc, (double)rect[1] * sc, (double)rect[2] * sc, (double)rect[3] * sc);
    NSView *view = self.hostView;
    if (!view || !view.window) return vr;
    return [view.window convertRectToScreen:[view convertRect:vr toView:nil]];
}

- (NSPoint)windowPoint:(NSPoint)screen {
    double sc = [self pointScale];
    NSView *view = self.hostView;
    if (!view || !view.window) return NSMakePoint(screen.x / sc, screen.y / sc);
    NSRect r = [view convertRect:[view.window convertRectFromScreen:NSMakeRect(screen.x, screen.y, 0.0, 0.0)] fromView:nil];
    return NSMakePoint(r.origin.x / sc, r.origin.y / sc);
}

// `kids` with each layout box replaced by what is in it, and without what the name of `owner`
// says already.
- (NSArray<UiA11yElement *> *)shown:(NSArray<UiA11yElement *> *)kids in:(UiA11yElement *)owner {
    NSMutableArray<UiA11yElement *> *out = [NSMutableArray arrayWithCapacity:kids.count];
    BOOL named = owner.labelText.length > 0;
    for (UiA11yElement *el in kids) {
        if (![el isAccessibilityElement]) [out addObjectsFromArray:[self shown:el.childList in:owner]];
        else if (!owner || !ui_ax_hides(owner.roleRaw, named, el.roleRaw)) [out addObject:el];
    }
    return out;
}

// All the rows a list says it has, in order. Ones that are not built are stand-ins, made when
// first asked for: an app nobody inspects never pays for them.
- (NSArray<UiA11yElement *> *)rowsOf:(UiA11yElement *)list {
    UiA11yElement *near = nil;
    uint32_t first = 0u, last = 0u;
    NSMutableArray<UiA11yElement *> *rest = [NSMutableArray array];
    NSMutableDictionary<NSNumber *, UiA11yElement *> *built = [NSMutableDictionary dictionary];
    for (UiA11yElement *el in list.childList) {
        if (el.setSize == 0u || el.posInSet == 0u) { [rest addObject:el]; continue; }
        built[@(el.posInSet)] = el;
        if (first == 0u || el.posInSet < first) first = el.posInSet;
        if (el.posInSet > last) { last = el.posInSet; near = el; }
    }
    if (!near) return [self shown:list.childList in:list];
    uint32_t from = 0u, to = 0u;
    ui_ax_row_span(near.setSize, first, last, &from, &to);
    NSMutableArray<UiA11yElement *> *out = [NSMutableArray arrayWithCapacity:(NSUInteger)(to - from + 1u) + rest.count];
    [out addObjectsFromArray:[self shown:rest in:list]];
    for (uint32_t pos = from; pos <= to; pos++) {
        NSNumber *key = @(pos);
        UiA11yElement *el = built[key];
        if (!el) {
            if (!list.standIns) list.standIns = [NSMutableDictionary dictionary];
            el = list.standIns[key];
            if (!el) {
                el = [[UiA11yElement alloc] initWithNodeId:0uLL store:self];
                el.roleRaw = UI_A11Y_ROLE_LIST_ITEM;
                el.listId = list.nodeId;
                el.posInSet = pos;
                list.standIns[key] = el;
            }
            el.setSize = near.setSize;
            // Relative to the list, as a built row's bounds are.
            el.parentId = list.nodeId;
            el.relX = near.relX;
            el.relW = near.relW;
            el.relH = near.relH;
            el.relY = ui_ax_row_y(pos, near.posInSet, near.relY, near.relH);
        }
        [out addObject:el];
        if (pos == UINT32_MAX) break;
    }
    return out;
}

// The stand-in for the row that `n` now builds, or nil: it becomes that row.
- (UiA11yElement *)takeStandInFor:(const UiA11yNode *)n {
    if (n->pos_in_set == 0u || n->parent == 0uLL) return nil;
    UiA11yElement *list = self.byId[@(n->parent)];
    NSNumber *key = @(n->pos_in_set);
    UiA11yElement *el = list.standIns[key];
    if (!el) return nil;
    [list.standIns removeObjectForKey:key];
    el.nodeId = n->id;
    el.listId = 0uLL;
    return el;
}

// A row went out of being while someone reads its list: the same object stands in for it, without
// its name, which may belong to another row by now.
- (void)keepStandIn:(UiA11yElement *)el {
    UiA11yElement *list = el.posInSet > 0u ? self.byId[@(el.parentId)] : nil;
    if (!list.standIns || list.standIns[@(el.posInSet)]) { [el invalidateElement]; return; }
    el.listId = list.nodeId;
    el.nodeId = 0uLL;
    el.flagsRaw = 0u;
    [el settle];
    el.actionBits = 0u;
    el.labelText = @"";
    el.valueText = @"";
    el.helpText = @"";
    el.tagText = @"";
    [el.childList removeAllObjects];
    list.standIns[@(el.posInSet)] = el;
}

- (void)emitAction:(uint32_t)action nodeId:(uint64_t)nodeId {
    if (self.actionCb && action != 0u && nodeId != 0uLL) {
        self.actionCb(self.actionCtx, action, nodeId);
    }
}

// Blood normally sends a forest in declaration order. A parent on the active path
// must precede its child, which proves acyclicity without a second walk. The order
// array retains every element while we replace child lists. A partial update may
// legitimately put a parent later (or omit it); rebuild from scratch in that case.
- (BOOL)linkPreorder {
    UiA11yElement *path[A11Y_MAX_PARENT_DEPTH];
    NSUInteger depth = 0;
    [self.roots removeAllObjects];
    for (UiA11yElement *el in self.order) {
        uint64_t parent = el.parentId;
        if (!parent) {
            depth = 0;
        } else {
            while (depth && path[depth - 1].nodeId != parent) depth--;
            if (!depth) return NO;
        }
        if (depth == A11Y_MAX_PARENT_DEPTH) return NO;
        [el.childList removeAllObjects];
        if (depth) [path[depth - 1].childList addObject:el];
        else [self.roots addObject:el];
        path[depth++] = el;
    }
    return YES;
}

- (void)rebuildLinks {
    if ([self linkPreorder]) return;
    [self.roots removeAllObjects];
    for (UiA11yElement *el in self.order) {
        [el.childList removeAllObjects];
        el.visitState = 0u;
    }
    // O(N) 3-color parent-chain cycle detection (0 = unvisited, 1 = active path, 2 = acyclic).
    // Clears parentId on the broken edge so accessibilityParent and screenFrameForElement: never loop,
    // while leaving unresolved (not-yet-inserted) parentIds intact for future incremental updates.
    NSMutableArray<UiA11yElement *> *path = [NSMutableArray array];
    for (UiA11yElement *start in self.order) {
        UiA11yElement *cur = start;
        if (cur.visitState == 2u) continue;
        [path removeAllObjects];
        while (cur && cur.visitState == 0u) {
            cur.visitState = 1u;
            [path addObject:cur];
            cur = (cur.parentId != 0uLL) ? self.byId[@(cur.parentId)] : nil;
        }
        if (cur && cur.visitState == 1u) {
            cur.parentId = 0uLL;
        }
        for (UiA11yElement *visited in path) {
            visited.visitState = 2u;
        }
    }
    // Link children in strict declaration order (never hash-sorted by nodeId).
    for (UiA11yElement *el in self.order) {
        UiA11yElement *p = (el.parentId != 0uLL) ? self.byId[@(el.parentId)] : nil;
        if (p && p != el) {
            [p.childList addObject:el];
        } else {
            [self.roots addObject:el];
        }
    }
}

@end

struct UiMacA11y {
    // Retained UiA11yStore via CFBridgingRetain so no ARC strong pointers sit inside calloc memory.
    void         *store_ref;
    atomic_bool   cursor_override;
    bool          cursor_scale_dirty;
    UiCursorRect *cursor_rects;
    size_t        cursor_rect_count;
    size_t        cursor_rect_cap;
};

static inline UiA11yStore *store_of(UiMacA11y *a) {
    return (a && a->store_ref) ? (__bridge UiA11yStore *)a->store_ref : nil;
}

static inline int32_t clamp_round_pt(double v) {
    if (!isfinite(v)) return 0;
    if (v <= -1.0e9) return -1000000000;
    if (v >= 1.0e9) return 1000000000;
    return (int32_t)llround(v);
}

static bool quantize_cursor_rect(NSRect rect, NSRect visible, UiCursorRect *out) {
    NSRect inter = NSIntersectionRect(rect, visible);
    if (NSIsEmptyRect(inter)) return false;
    double r_left = (double)inter.origin.x;
    double r_top = (double)inter.origin.y;
    double r_right = r_left + (double)inter.size.width;
    double r_bottom = r_top + (double)inter.size.height;
    if (!isfinite(r_left) || !isfinite(r_top) || !isfinite(r_right) || !isfinite(r_bottom)) return false;
    int32_t q_left = clamp_round_pt(r_left);
    int32_t q_top = clamp_round_pt(r_top);
    int32_t q_right = clamp_round_pt(r_right);
    int32_t q_bottom = clamp_round_pt(r_bottom);
    if (q_right <= q_left || q_bottom <= q_top) return false;
    out->x = q_left;
    out->y = q_top;
    out->w = q_right - q_left;
    out->h = q_bottom - q_top;
    return true;
}

static int cmp_cursor_rect(const void *pa, const void *pb) {
    const UiCursorRect *ra = (const UiCursorRect *)pa;
    const UiCursorRect *rb = (const UiCursorRect *)pb;
    if (ra->y != rb->y) return ra->y < rb->y ? -1 : 1;
    if (ra->x != rb->x) return ra->x < rb->x ? -1 : 1;
    if (ra->h != rb->h) return ra->h < rb->h ? -1 : 1;
    if (ra->w != rb->w) return ra->w < rb->w ? -1 : 1;
    return 0;
}

// Recomputes the canonical quantized set of visible enabled text-field cursor rects in view
// coordinates. Returns true when the set changed relative to the last stored snapshot.
static bool store_cursor_rects(UiMacA11y *a, UiA11yStore *st, NSView *view, bool apply_to_view) {
    NSUInteger max_n = st.textFields.count;
    UiCursorRect stack_buf[16];
    UiCursorRect *heap_buf = NULL;
    UiCursorRect *buf = stack_buf;
    if (max_n > 16u) {
        if ((size_t)max_n > SIZE_MAX / sizeof(UiCursorRect)) return false;
        heap_buf = malloc((size_t)max_n * sizeof(UiCursorRect));
        if (!heap_buf) return false;
        buf = heap_buf;
    }
    size_t count = 0u;
    NSRect visible = view.visibleRect;
    if (max_n > 0u && !NSIsEmptyRect(visible)) {
        for (UiA11yElement *el in st.textFields) {
            if (!is_field_role(el.roleRaw) || !el.isAccessibilityEnabled) continue;
            UiCursorRect q;
            if (quantize_cursor_rect([st viewFrameForElement:el], visible, &q)) {
                buf[count++] = q;
            }
        }
    }
    if (count > 1u) {
        qsort(buf, count, sizeof(UiCursorRect), cmp_cursor_rect);
        size_t uniq = 1u;
        for (size_t i = 1u; i < count; i++) {
            if (memcmp(&buf[uniq - 1u], &buf[i], sizeof(UiCursorRect)) != 0) {
                buf[uniq++] = buf[i];
            }
        }
        count = uniq;
    }
    bool changed = (count != a->cursor_rect_count) ||
        (count > 0u && memcmp(buf, a->cursor_rects, count * sizeof(UiCursorRect)) != 0);
    if (changed) {
        if (count > a->cursor_rect_cap) {
            UiCursorRect *grown = realloc(a->cursor_rects, count * sizeof(UiCursorRect));
            if (grown) {
                a->cursor_rects = grown;
                a->cursor_rect_cap = count;
            } else {
                a->cursor_rect_count = 0u;
            }
        }
        if (count <= a->cursor_rect_cap) {
            if (count > 0u) memcpy(a->cursor_rects, buf, count * sizeof(UiCursorRect));
            a->cursor_rect_count = count;
        }
    }
    a->cursor_scale_dirty = false;
    if (apply_to_view) {
        for (size_t i = 0u; i < count; i++) {
            NSRect r = NSMakeRect((CGFloat)buf[i].x, (CGFloat)buf[i].y, (CGFloat)buf[i].w, (CGFloat)buf[i].h);
            [view addCursorRect:r cursor:NSCursor.IBeamCursor];
        }
    }
    free(heap_buf);
    return changed;
}

UiMacA11y *ui_mac_a11y_create(void *ns_view_or_null, UiA11yActionCb cb, void *ctx) {
    UiMacA11y *a = calloc(1, sizeof(UiMacA11y));
    if (!a) return NULL;
    @autoreleasepool {
        NSView *view = ns_view_or_null ? (__bridge NSView *)ns_view_or_null : nil;
        UiA11yStore *st = [[UiA11yStore alloc] initWithView:view cb:cb ctx:ctx];
        a->store_ref = (void *)CFBridgingRetain(st);
    }
    return a;
}

void ui_mac_a11y_set_embed(UiMacA11y *a, UiA11yEmbedFn fn, void *ctx) {
    UiA11yStore *st = store_of(a);
    st.embedFn = fn;
    st.embedCtx = ctx;
}

void ui_mac_a11y_set_ui_scale(UiMacA11y *a, float ui_scale) {
    UiA11yStore *st = store_of(a);
    if (!st || !isfinite(ui_scale) || !(ui_scale > 0.0f)) return;
    if (st.uiScale != ui_scale) {
        st.uiScale = ui_scale;
        a->cursor_scale_dirty = true;
    }
}

bool ui_mac_a11y_update(
    UiMacA11y *a,
    const UiA11yNode *nodes, uint64_t node_count,
    const uint64_t *removed, uint64_t removed_count,
    const uint8_t *text_bytes, uint64_t text_len,
    uint64_t focus_id, bool focus_changed
) {
    UiA11yStore *st = store_of(a);
    if (!st) return false;
    if (node_count > 0 && !nodes) return false;
    if (removed_count > 0 && !removed) return false;
    @autoreleasepool {
        uint64_t prev_focus = st.focusId;
        UiA11yElement *prev_focus_el = (prev_focus != 0uLL) ? st.byId[@(prev_focus)] : nil;
        bool structure_changed = false;
        bool bounds_changed = false;
        bool field_bounds_changed = false;
        bool ancestor_geometry_changed = false;
        NSMutableIndexSet *deleted = nil;
        NSMutableArray<UiA11yElement *> *gone = nil;
        for (uint64_t i = 0; i < removed_count; i++) {
            NSNumber *key = @(removed[i]);
            UiA11yElement *el = st.byId[key];
            if (removed[i] != 0uLL) [st dropArea:removed[i]];
            if (el) {
                if (is_field_role(el.roleRaw)) {
                    field_bounds_changed = true;
                    [st.textFields removeObject:el];
                } else {
                    ancestor_geometry_changed = true;
                }
                if (!deleted) deleted = [NSMutableIndexSet indexSet];
                [deleted addIndex:el.orderIndex];
                // Its list may go in this same update, so what becomes of it waits for the end.
                if (!gone) gone = [NSMutableArray array];
                [gone addObject:el];
                [st.byId removeObjectForKey:key];
                structure_changed = true;
            }
            if (st.focusId == removed[i]) st.focusId = 0uLL;
        }
        if (deleted) {
            NSMutableArray<UiA11yElement *> *order = st.order;
            [order removeObjectsAtIndexes:deleted];
            for (NSUInteger i = deleted.firstIndex; i < order.count; i++) order[i].orderIndex = i;
        }
        for (UiA11yElement *el in gone) [st keepStandIn:el];

        NSView *view = st.hostView;
        NSMutableArray<UiA11yElement *> *title_changed_els = nil;
        NSMutableArray<UiA11yElement *> *value_changed_els = nil;
        uint64_t seq = next_update_seq(st);
        NSUInteger distinct_count = 0;
        bool has_new = false;
        bool existing_reordered = false;
        bool full_reordered = false;
        NSUInteger prev_existing_idx = 0;
        bool have_prev_existing = false;
        NSUInteger prev_any_idx = 0;
        bool have_prev_any = false;

        for (uint64_t i = 0; i < node_count; i++) {
            const UiA11yNode *n = &nodes[i];
            if (n->id == 0uLL) continue;
            NSNumber *key = @(n->id);
            UiA11yElement *el = st.byId[key];
            bool is_new = (el == nil);
            if (is_new) {
                has_new = true;
                el = [st takeStandInFor:n] ?: [[UiA11yElement alloc] initWithNodeId:n->id store:st];
                el.orderIndex = st.order.count;
                el.addedSeq = seq;
                st.byId[key] = el;
                [st.order addObject:el];
                structure_changed = true;
            } else if (el.parentId != n->parent) {
                structure_changed = true;
            }
            if (el.seenSeq != seq) {
                el.seenSeq = seq;
                distinct_count++;
                NSUInteger idx = el.orderIndex;
                if (!is_new) {
                    if (have_prev_existing && idx < prev_existing_idx) existing_reordered = true;
                    prev_existing_idx = idx;
                    have_prev_existing = true;
                }
                if (have_prev_any && idx < prev_any_idx) full_reordered = true;
                prev_any_idx = idx;
                have_prev_any = true;
            }
            NSString *next_label = utf8_slice(text_bytes, text_len, n->label_at, n->label_len);
            // The tree sends no value for a secure field; should it ever, none is kept here. The value
            // of a shown secret goes to bytes of ours and never into `valueText`.
            bool secret = n->role != UI_A11Y_ROLE_SECURE_FIELD && (n->flags & UI_A11Y_FLAG_SECURE) != 0u;
            bool has_secret = secret && text_bytes && n->value_len > 0u && n->value_at <= text_len &&
                n->value_len <= text_len - n->value_at;
            bool secret_diff = [el takeSecret:has_secret ? text_bytes + n->value_at : NULL length:has_secret ? n->value_len : 0u];
            NSString *next_value = n->role == UI_A11Y_ROLE_SECURE_FIELD ? @""
                : secret ? @"" : utf8_slice(text_bytes, text_len, n->value_at, n->value_len);
            NSString *next_help = utf8_slice(text_bytes, text_len, n->help_at, n->help_len);
            if (!is_new) {
                if (el.relX != n->x || el.relY != n->y || el.relW != n->w || el.relH != n->h ||
                    el.roleRaw != n->role) {
                    bounds_changed = true;
                }
                if (view) {
                    bool label_diff = ![el.labelText isEqualToString:next_label];
                    bool value_diff = secret_diff || ![el.valueText isEqualToString:next_value];
                    uint8_t state_bit = n->role == UI_A11Y_ROLE_TAB ? UI_A11Y_FLAG_SELECTED : UI_A11Y_FLAG_CHECKED;
                    bool checked_diff = ((el.flagsRaw ^ n->flags) & state_bit) != 0u || el.rangeNow != n->range_now;
                    if (label_diff && ui_ax_name(n->role, true, next_value.length > 0) == UI_AX_NAME_TITLE) {
                        if (!title_changed_els) title_changed_els = [NSMutableArray array];
                        [title_changed_els addObject:el];
                    }
                    bool static_text_diff = n->role == UI_A11Y_ROLE_LABEL &&
                                            label_diff && next_value.length == 0;
                    if (value_diff || checked_diff || static_text_diff) {
                        if (!value_changed_els) value_changed_els = [NSMutableArray array];
                        [value_changed_els addObject:el];
                    }
                }
            }
            bool was_field = !is_new && is_field_role(el.roleRaw);
            bool is_field = is_field_role(n->role);
            if (was_field || is_field) {
                bool disabled_diff = !is_new && (((el.flagsRaw ^ n->flags) & UI_A11Y_FLAG_DISABLED) != 0u);
                bool geom_diff = is_new || el.parentId != n->parent ||
                    el.relX != n->x || el.relY != n->y || el.relW != n->w || el.relH != n->h;
                if (was_field != is_field || disabled_diff || geom_diff) {
                    field_bounds_changed = true;
                }
                if (is_field && !was_field) [st.textFields addObject:el];
                else if (!is_field && was_field) [st.textFields removeObject:el];
            } else if (is_new || el.parentId != n->parent || el.relX != n->x || el.relY != n->y) {
                ancestor_geometry_changed = true;
            }
            if (was_field && n->role != UI_A11Y_ROLE_TEXT_FIELD) [st dropArea:n->id];
            el.parentId = n->parent;
            el.roleRaw = n->role;
            el.flagsRaw = n->flags;
            [el settle];
            el.relX = n->x;
            el.relY = n->y;
            el.relW = n->w;
            el.relH = n->h;
            el.posInSet = n->pos_in_set;
            el.setSize = n->set_size;
            el.labelText = next_label;
            el.valueText = next_value;
            el.helpText = next_help;
            el.tagText = utf8_slice(text_bytes, text_len, n->tag_at, n->tag_len);
            el.actionBits = n->actions;
            el.level = n->level;
            el.rangeNow = n->range_now;
            el.rangeMin = n->range_min;
            el.rangeMax = n->range_max;
        }

        if (distinct_count == st.order.count && full_reordered) {
            uint64_t rseq = next_update_seq(st);
            NSMutableArray<UiA11yElement *> *rebuilt = [NSMutableArray arrayWithCapacity:st.order.count];
            for (uint64_t i = 0; i < node_count; i++) {
                if (nodes[i].id == 0uLL) continue;
                NSNumber *k = @(nodes[i].id);
                UiA11yElement *el = st.byId[k];
                if (!el || el.seenSeq == rseq) continue;
                el.seenSeq = rseq;
                el.orderIndex = rebuilt.count;
                [rebuilt addObject:el];
            }
            st.order = rebuilt;
            structure_changed = true;
        } else if (existing_reordered || full_reordered) {
            if (existing_reordered) {
                NSMutableArray<NSNumber *> *slots = [NSMutableArray array];
                for (NSUInteger idx = 0; idx < st.order.count; idx++) {
                    UiA11yElement *el = st.order[idx];
                    if (el && el.seenSeq == seq && el.addedSeq != seq) {
                        [slots addObject:@(idx)];
                    }
                }
                uint64_t eseq = next_update_seq(st);
                NSUInteger out_pos = 0;
                for (uint64_t i = 0; i < node_count && out_pos < slots.count; i++) {
                    if (nodes[i].id == 0uLL) continue;
                    NSNumber *k = @(nodes[i].id);
                    UiA11yElement *el = st.byId[k];
                    if (!el || el.addedSeq == seq || el.seenSeq == eseq) continue;
                    el.seenSeq = eseq;
                    NSUInteger slot = slots[out_pos++].unsignedIntegerValue;
                    st.order[slot] = el;
                    el.orderIndex = slot;
                }
            }
            if (has_new && full_reordered) {
                uint64_t nseq = next_update_seq(st);
                NSMutableDictionary<NSNumber *, NSMutableArray<UiA11yElement *> *> *before = [NSMutableDictionary dictionary];
                NSMutableArray<UiA11yElement *> *pending_new = [NSMutableArray array];
                for (uint64_t i = 0; i < node_count; i++) {
                    if (nodes[i].id == 0uLL) continue;
                    NSNumber *k = @(nodes[i].id);
                    UiA11yElement *el = st.byId[k];
                    if (!el || el.seenSeq == nseq) continue;
                    el.seenSeq = nseq;
                    if (el.addedSeq == seq) {
                        [pending_new addObject:el];
                    } else if (pending_new.count > 0) {
                        before[k] = pending_new;
                        pending_new = [NSMutableArray array];
                    }
                }
                NSMutableArray<UiA11yElement *> *rebuilt = [NSMutableArray arrayWithCapacity:st.order.count];
                for (UiA11yElement *el in st.order) {
                    if (el.addedSeq == seq) continue;
                    for (UiA11yElement *added in before[@(el.nodeId)]) {
                        added.orderIndex = rebuilt.count;
                        [rebuilt addObject:added];
                    }
                    el.orderIndex = rebuilt.count;
                    [rebuilt addObject:el];
                }
                for (UiA11yElement *added in pending_new) {
                    added.orderIndex = rebuilt.count;
                    [rebuilt addObject:added];
                }
                st.order = rebuilt;
            }
            structure_changed = true;
        }

        if (structure_changed) [st rebuildLinks];
        if (!view || !view.window) {
            a->cursor_rect_count = 0u;
        } else if (!atomic_load_explicit(&a->cursor_override, memory_order_acquire) &&
                   (field_bounds_changed || a->cursor_scale_dirty ||
                    (ancestor_geometry_changed && st.textFields.count > 0u))) {
            if (store_cursor_rects(a, st, view, false)) {
                [view.window invalidateCursorRectsForView:view];
            }
        }

        uint64_t next_focus = st.focusId;
        if (focus_changed) {
            next_focus = (focus_id != 0uLL && st.byId[@(focus_id)] != nil) ? focus_id : 0uLL;
        }
        st.focusId = next_focus;
        UiA11yElement *next_focus_el = (next_focus != 0uLL) ? st.byId[@(next_focus)] : nil;
        bool did_focus_change = (next_focus != prev_focus) || (next_focus_el != prev_focus_el);

        if (view) {
            if (structure_changed || bounds_changed) {
                NSAccessibilityPostNotification(view, NSAccessibilityLayoutChangedNotification);
            }
            for (UiA11yElement *tel in title_changed_els) {
                NSAccessibilityPostNotification(tel, NSAccessibilityTitleChangedNotification);
            }
            for (UiA11yElement *vel in value_changed_els) {
                NSAccessibilityPostNotification(vel, NSAccessibilityValueChangedNotification);
            }
            if (did_focus_change) {
                id target = next_focus_el ? (id)next_focus_el : (id)view;
                NSAccessibilityPostNotification(target, NSAccessibilityFocusedUIElementChangedNotification);
            }
        }
    }
    return true;
}

bool ui_mac_a11y_text_area(UiMacA11y *a, const uint8_t *msg, uint64_t len) {
    UiA11yStore *st = store_of(a);
    bool taken = false;
    @autoreleasepool { taken = st && [st takeArea:msg length:len]; }
    return taken;
}

void ui_mac_a11y_forget_texts(UiMacA11y *a) {
    @autoreleasepool { [store_of(a) dropArea:0uLL]; }
}

bool ui_mac_a11y_caret_moved(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    if (!st || st.focusId == 0uLL || !st.hostView || !st.hostView.window) return false;
    UiA11yElement *el = st.byId[@(st.focusId)];
    if (!el || el.roleRaw != UI_A11Y_ROLE_TEXT_FIELD) return false;  // not where a secret's caret goes
    NSAccessibilityPostNotification(el, NSAccessibilitySelectedTextChangedNotification);
    return true;
}

bool ui_mac_a11y_announce(UiMacA11y *a, const uint8_t *text, uint64_t text_len, bool polite) {
    UiA11yStore *st = store_of(a);
    if (!st || !text || text_len == 0u) return false;
    bool posted = false;
    @autoreleasepool {
        uint32_t clamped = text_len > UINT32_MAX ? UINT32_MAX : (uint32_t)text_len;
        NSString *msg = utf8_slice(text, text_len, 0u, clamped);
        if (msg.length == 0) return false;
        NSView *view = st.hostView;
        if (view && view.window) {
            NSAccessibilityPriorityLevel prio = polite
                ? NSAccessibilityPriorityMedium
                : NSAccessibilityPriorityHigh;
            NSDictionary *info = @{
                NSAccessibilityAnnouncementKey: msg,
                NSAccessibilityPriorityKey: @(prio),
            };
            NSAccessibilityPostNotificationWithUserInfo(
                view.window,
                NSAccessibilityAnnouncementRequestedNotification,
                info
            );
            posted = true;
        }
    }
    return posted;
}

// Cursor rects follow the same committed bounds as accessibility hit testing.
// No global NSCursor changes, even during a modal tracking loop.
void ui_mac_a11y_reset_cursor_rects(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    NSView *view = st.hostView;
    if (!view || !view.window) return;
    (void)store_cursor_rects(a, st, view, true);
}

void ui_mac_a11y_set_cursor_override(UiMacA11y *a, bool active) {
    if (!a) return;
    atomic_store_explicit(&a->cursor_override, active, memory_order_release);
}

void ui_mac_a11y_sync_cursor_rects(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    if (!st) return;
    NSView *view = st.hostView;
    if (!view || !view.window) {
        a->cursor_rect_count = 0u;
        return;
    }
    (void)store_cursor_rects(a, st, view, false);
}

void *ui_mac_a11y_root_children(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    if (!st) return NULL;
    return (__bridge void *)st.roots;
}

void *ui_mac_a11y_shown_roots(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    if (!st) return NULL;
    return (void *)CFAutorelease(CFBridgingRetain([st shown:st.roots in:nil]));
}

void *ui_mac_a11y_focused_element(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    if (!st || st.focusId == 0uLL) return NULL;
    UiA11yElement *el = st.byId[@(st.focusId)];
    return el ? (__bridge void *)el : NULL;
}

void *ui_mac_a11y_hit_test(UiMacA11y *a, float screen_x, float screen_y) {
    UiA11yStore *st = store_of(a);
    if (!st) return NULL;
    NSPoint pt = NSMakePoint((CGFloat)screen_x, (CGFloat)screen_y);
    NSArray<UiA11yElement *> *roots = st.roots;
    for (NSInteger i = (NSInteger)roots.count - 1; i >= 0; i--) {
        UiA11yElement *r = roots[(NSUInteger)i];
        id hit = [r accessibilityHitTest:pt];
        if ([hit isKindOfClass:[UiA11yElement class]]) {
            // The text of a control is part of the control.
            UiA11yElement *el = hit;
            id up = [el accessibilityParent];
            UiA11yElement *owner = [up isKindOfClass:[UiA11yElement class]] ? up : nil;
            if (owner && ui_ax_hides(owner.roleRaw, owner.labelText.length > 0, el.roleRaw)) hit = owner;
        }
        if (hit) return (__bridge void *)hit;
    }
    return NULL;
}

uint64_t ui_mac_a11y_node_count(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    return st ? (uint64_t)st.byId.count : 0uLL;
}

void ui_mac_a11y_detach(UiMacA11y *a) {
    UiA11yStore *st = store_of(a);
    if (!st) return;
    st.hostView = nil;
    st.actionCb = NULL;
    st.actionCtx = NULL;
    st.embedFn = NULL;
    a->cursor_rect_count = 0u;
}

void ui_mac_a11y_destroy(UiMacA11y *a) {
    if (!a) return;
    @autoreleasepool {
        if (a->store_ref) {
            UiA11yStore *st = (UiA11yStore *)CFBridgingRelease(a->store_ref);
            a->store_ref = NULL;
            [st dropArea:0uLL];
            st.hostView = nil;
            st.actionCb = NULL;
            st.actionCtx = NULL;
    st.embedFn = NULL;
            for (UiA11yElement *el in st.order) {
                [el invalidateElement];
            }
            [st.textFields removeAllObjects];
            [st.roots removeAllObjects];
            [st.order removeAllObjects];
            [st.byId removeAllObjects];
        }
    }
    free(a->cursor_rects);
    free(a);
}
