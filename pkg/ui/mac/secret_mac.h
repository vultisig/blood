// Secure keyboard input, key translation and concealed copies for shell_mac.m (macOS only).
// Everything here runs on the main thread.
#pragma once
#include "../ui_secret.h"
#include "../ui_host_abi.h"
#include <mach-o/dyld.h>

// --- Secure keyboard input ---------------------------------------------------------------------
// EnableSecureEventInput is counted for the process and goes with it, so a trap or a crash ends
// it. Held at most once, whatever the number of windows.
static bool g_secure_input = false;

static void mac_secure_input_set(bool on) {
    if (on == g_secure_input) return;
    if (on) {
        if (EnableSecureEventInput() == noErr) g_secure_input = true;
    } else {
        (void)DisableSecureEventInput();
        g_secure_input = false;
    }
}

// --- Keys without the text input system ----------------------------------------------------------
// NSTextInputContext would hand the key to an input method and keep the text in objects of its
// own. UCKeyTranslate only looks it up in the keyboard layout: dead keys work, composition,
// autocorrection and the press-and-hold panel do not exist. With an input method chosen, the
// layout is the one that method types with.
static UInt32 g_secure_dead = 0u;
// The first half of a character that a program posts in two events, until the second one comes.
static UniChar g_secure_half = 0u;

static void mac_secure_dead_reset(void) { g_secure_dead = 0u; g_secure_half = 0u; }

// One more: a half that waited makes four bytes with a single unit.
enum { MAC_KEY_UNITS = 64, MAC_KEY_UTF8 = 3 * MAC_KEY_UNITS + 1 };
// Where AppKit has the arrows, F1 and what else types nothing (NSUpArrowFunctionKey to NSModeSwitchFunctionKey). The Apple sign,
// U+F8FF, is text.
#define MAC_IS_FUNCTION_KEY(c) ((c) >= 0xF700u && (c) <= 0xF747u)

// What the layout types for the key of `e`, in UTF-16. `dead` NULL: the key by itself, without an accent before it.
static UniCharCount mac_secure_translate(NSEvent *e, UInt32 *dead, UniChar out[8]) {
    TISInputSourceRef src = TISCopyCurrentKeyboardLayoutInputSource();
    CFDataRef data = src ? (CFDataRef)TISGetInputSourceProperty(src, kTISPropertyUnicodeKeyLayoutData) : NULL;
    UniCharCount got = 0u;
    if (data) {
        NSEventModifierFlags f = e.modifierFlags;
        UInt32 mods = ((f & NSEventModifierFlagShift) ? (UInt32)shiftKey : 0u)
            | ((f & NSEventModifierFlagOption) ? (UInt32)optionKey : 0u)
            | ((f & NSEventModifierFlagCapsLock) ? (UInt32)alphaLock : 0u);
        UInt32 fresh = 0u;
        if (UCKeyTranslate((const UCKeyboardLayout *)(const void *)CFDataGetBytePtr(data), e.keyCode, kUCKeyActionDown,
                (mods >> 8) & 0xFFu, LMGetKbdType(), dead ? 0u : (OptionBits)kUCKeyTranslateNoDeadKeysMask, dead ? dead : &fresh, 8u, &got, out) != noErr) got = 0u;
    }
    if (src) CFRelease(src);
    return got;
}

static bool mac_same_units(NSString *t, const UniChar *u, UniCharCount n) {
    if (t.length != n) return false;
    for (UniCharCount i = 0; i < n; i++) if ([t characterAtIndex:i] != u[i]) return false;
    return true;
}

// Whether the event brings a text that is not what its key types. Programs that type for a person set the text
// and leave the key code at 0, which is the key of `a`. AppKit's own fields insert the text, so it counts here too.
// A dead key brings none. `named` is the shell's code of a key that types nothing, or of the space bar.
static bool mac_secure_key_has_text(NSEvent *e, int32_t named) {
    NSString *t = e.characters;
    if (t.length == 0u) return false;
    unichar first = [t characterAtIndex:0];
    if (named != 0 && named != ' ') return first >= 32u && first != 127u && !MAC_IS_FUNCTION_KEY(first);
    UniChar u[8] = { 0 };
    bool own = !mac_same_units(t, u, mac_secure_translate(e, NULL, u));
    ui_secret_wipe(u, sizeof u);
    return own;
}

// The key that such a text means when it is one of these alone, as AppKit binds them; 0 for none.
static int32_t mac_secure_text_key(NSEvent *e) {
    NSString *t = e.characters;
    unichar c = t.length == 1u ? [t characterAtIndex:0] : 0u;
    return c == 13u || c == 10u || c == 3u ? 13 : c == 9u ? 9 : c == 27u ? 27 : c == 127u || c == 8u ? 127 : 0;
}

// UTF-16 to UTF-8, without what is no text. Line breaks and tabs stay: the field knows whether it takes them. A character left out
// of a password locks its owner out, so nothing else is: a first half at the end waits for the next text, and only a half that
// never finds its other one is lost.
static size_t mac_units_utf8(const UniChar *u, UniCharCount got, uint8_t out[MAC_KEY_UTF8]) {
    size_t n = 0u;
    for (UniCharCount i = 0; i < got; i++) {
        uint32_t c = u[i], half = g_secure_half;
        g_secure_half = 0u;
        if (c >= 0xD800u && c <= 0xDBFFu) { g_secure_half = (UniChar)c; continue; }
        if (c >= 0xDC00u && c <= 0xDFFFu) {
            if (half == 0u) continue;
            c = 0x10000u + ((half - 0xD800u) << 10) + (c - 0xDC00u);
        }
        if (c == 13u) c = 10u;
        if ((c < 32u && c != 9u && c != 10u) || c == 127u || MAC_IS_FUNCTION_KEY(c)) continue;
        if (c < 0x80u) { out[n++] = (uint8_t)c; }
        else if (c < 0x800u) { out[n++] = (uint8_t)(0xC0u | (c >> 6)); out[n++] = (uint8_t)(0x80u | (c & 63u)); }
        else if (c < 0x10000u) {
            out[n++] = (uint8_t)(0xE0u | (c >> 12)); out[n++] = (uint8_t)(0x80u | ((c >> 6) & 63u));
            out[n++] = (uint8_t)(0x80u | (c & 63u));
        } else {
            out[n++] = (uint8_t)(0xF0u | (c >> 18)); out[n++] = (uint8_t)(0x80u | ((c >> 12) & 63u));
            out[n++] = (uint8_t)(0x80u | ((c >> 6) & 63u)); out[n++] = (uint8_t)(0x80u | (c & 63u));
        }
    }
    return n;
}

// The text of a key press as UTF-8. 0 for a dead key, a function key or none.
static size_t mac_secure_key_utf8(NSEvent *e, uint8_t out[MAC_KEY_UTF8]) {
    UniChar u[8] = { 0 };
    g_secure_half = 0u;
    size_t n = mac_units_utf8(u, mac_secure_translate(e, &g_secure_dead, u), out);
    ui_secret_wipe(u, sizeof u);
    return n;
}

// The event's own text from unit `*at` on, as much as fits; moves `*at` past it. False at the end.
static bool mac_secure_own_text(NSEvent *e, NSUInteger *at, uint8_t out[MAC_KEY_UTF8], size_t *len) {
    NSString *t = e.characters;
    if (*at >= t.length) return false;
    NSUInteger n = t.length - *at < MAC_KEY_UNITS ? t.length - *at : MAC_KEY_UNITS;
    UniChar u[MAC_KEY_UNITS] = { 0 };
    for (NSUInteger i = 0; i < n; i++) u[i] = [t characterAtIndex:*at + i];
    *len = mac_units_utf8(u, n, out);
    *at += n;
    ui_secret_wipe(u, sizeof u);
    return true;
}

// AppKit and Core Graphics read an event's text by way of buffers on the stack, below the frame that asked them, and leave it there:
// found on a Mac 25 seconds after a lock. This overwrites the part of the stack that such calls reach. To be called from the frame
// that took the event, or one above it.
enum { MAC_STACK_WIPE = 64 * 1024 };
__attribute__((noinline))
static void mac_secure_wipe_stack(void) {
    uint8_t below[MAC_STACK_WIPE];
    ui_secret_wipe(below, sizeof below);
}

// --- Concealed copies ----------------------------------------------------------------------------
// The mark is a type of its own on the pasteboard item: asking for the types of a pasteboard is
// not reading it. The two org.nspasteboard types ask clipboard managers to keep out.
#define MAC_CLIP_MARK_PREFIX @"org.bloodlang.ui.secret."

// A pasteboard of its own instead of the user's, for tests: BLOOD_UI_TEST_PASTEBOARD=<name>.
static NSPasteboard *mac_secret_pasteboard(void) {
    const char *name = UI_TEST_SWITCH("BLOOD_UI_TEST_PASTEBOARD");
    return name && *name ? [NSPasteboard pasteboardWithName:@(name)] : NSPasteboard.generalPasteboard;
}

bool ui_clip_has_mark(const char *mark) {
    @autoreleasepool {
        return [mac_secret_pasteboard().types containsObject:[MAC_CLIP_MARK_PREFIX stringByAppendingString:@(mark)]];
    }
}

void ui_clip_clear(void) {
    @autoreleasepool { [mac_secret_pasteboard() clearContents]; }
}

static const char *mac_exe_path(void) {
    static char path[4096];
    uint32_t cap = sizeof path;
    return _NSGetExecutablePath(path, &cap) == 0 ? path : NULL;
}

// Returns 0 when nothing was copied, 1 when the copy will also be cleared if this program dies,
// 2 when no guard could be started and only this program's own timer will clear it.
static uint64_t mac_copy_secret(const uint8_t *text, size_t len, uint64_t ms) {
    if (!text || len == 0u || ms == 0uLL || ms > UI_CLIP_MAX_MS) return 0uLL;
    if (ui_utf8_clamp(text, len, len) != len) return 0uLL;
    char mark[UI_CLIP_MARK_CAP];
    if (!ui_clip_new_mark(mark)) return 0uLL;
    bool guarded = ui_clip_guard_start(mac_exe_path(), mark, ms, *_NSGetEnviron());
    @autoreleasepool {
        NSPasteboard *b = mac_secret_pasteboard();
        // Bytes that are ours to overwrite; the pasteboard server has its own copy.
        NSMutableData *bytes = [NSMutableData dataWithBytes:text length:len];
        NSPasteboardItem *item = [NSPasteboardItem new];
        BOOL ok = [item setData:bytes forType:NSPasteboardTypeString];
        for (NSString *t in @[ @"org.nspasteboard.ConcealedType", @"org.nspasteboard.TransientType",
                               [MAC_CLIP_MARK_PREFIX stringByAppendingString:@(mark)] ]) {
            ok = [item setData:NSData.data forType:t] && ok;
        }
        [b prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
        ok = ok && [b writeObjects:@[ item ]];
        ui_secret_wipe(bytes.mutableBytes, bytes.length);
        if (!ok) [b clearContents];
        ui_clip_guard_settle(mark);
        if (!ok) {
            (void)ui_clip_forget();
            return 0uLL;
        }
    }
    if (!guarded) {
        NSString *mine = @(mark);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(ms * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
            if (ui_clip_has_mark(mine.UTF8String)) ui_clip_clear();
        });
    }
    return guarded ? 1uLL : 2uLL;
}
