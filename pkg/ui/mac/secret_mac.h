// Secure keyboard input, key translation and concealed copies for shell_mac.m (macOS only).
// Everything here runs on the main thread.
#pragma once
#include "../ui_secret.h"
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

static void mac_secure_dead_reset(void) { g_secure_dead = 0u; }

// The text of a key press as UTF-8. 0 for a dead key, a function key or none.
static size_t mac_secure_key_utf8(NSEvent *e, uint8_t out[32]) {
    TISInputSourceRef src = TISCopyCurrentKeyboardLayoutInputSource();
    CFDataRef data = src ? (CFDataRef)TISGetInputSourceProperty(src, kTISPropertyUnicodeKeyLayoutData) : NULL;
    size_t n = 0u;
    if (data) {
        NSEventModifierFlags f = e.modifierFlags;
        UInt32 mods = ((f & NSEventModifierFlagShift) ? (UInt32)shiftKey : 0u)
            | ((f & NSEventModifierFlagOption) ? (UInt32)optionKey : 0u)
            | ((f & NSEventModifierFlagCapsLock) ? (UInt32)alphaLock : 0u);
        UniChar u[8] = { 0 };
        UniCharCount got = 0u;
        OSStatus st = UCKeyTranslate((const UCKeyboardLayout *)(const void *)CFDataGetBytePtr(data), e.keyCode,
            kUCKeyActionDown, (mods >> 8) & 0xFFu, LMGetKbdType(), 0u, &g_secure_dead, 8u, &got, u);
        for (UniCharCount i = 0; st == noErr && i < got; i++) {
            uint32_t c = u[i];
            if (c >= 0xD800u && c <= 0xDBFFu && i + 1u < got && u[i + 1u] >= 0xDC00u && u[i + 1u] <= 0xDFFFu) {
                c = 0x10000u + ((c - 0xD800u) << 10) + (u[++i] - 0xDC00u);
            }
            if (c < 32u || c == 127u || (c >= 0xD800u && c <= 0xF8FFu)) continue;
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
        ui_secret_wipe(u, sizeof u);
    }
    if (src) CFRelease(src);
    return n;
}

// --- Concealed copies ----------------------------------------------------------------------------
// The mark is a type of its own on the pasteboard item: asking for the types of a pasteboard is
// not reading it. The two org.nspasteboard types ask clipboard managers to keep out.
#define MAC_CLIP_MARK_PREFIX @"org.bloodlang.ui.secret."

// A pasteboard of its own instead of the user's, for tests: BLOOD_UI_TEST_PASTEBOARD=<name>.
static NSPasteboard *mac_secret_pasteboard(void) {
    const char *name = getenv("BLOOD_UI_TEST_PASTEBOARD");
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
