// Shared per-window IME helpers for the macOS and Linux native UI shells:
// forward RFC-3629 UTF-8 prefix validation/clamping and a fixed-capacity zero-allocation FIFO
// queue for committed IME text (paired 1:1 with UI_EV_COMMIT HostEvents).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef UI_IME_BUF_CAP
#define UI_IME_BUF_CAP 1024u
#endif
#ifndef UI_IME_COMMIT_MAX
#define UI_IME_COMMIT_MAX 16u
#endif

_Static_assert(UI_IME_BUF_CAP >= 5u, "UI_IME_BUF_CAP must hold at least one 4-byte scalar + NUL");
_Static_assert(UI_IME_COMMIT_MAX >= 1u, "UI_IME_COMMIT_MAX must be positive");

// Forward RFC-3629 UTF-8 validator/clamper: returns the largest prefix length <= min(len, max_len)
// whose bytes are all well-formed UTF-8 (rejects overlongs, UTF-16 surrogates, > U+10FFFF, stray
// continuations, interior invalid bytes, and truncated trailing scalars; idempotent).
static inline size_t ui_utf8_clamp(const uint8_t *buf, size_t len, size_t max_len) {
    if (!buf || len == 0u || max_len == 0u) return 0u;
    size_t limit = len < max_len ? len : max_len;
    size_t i = 0u;
    while (i < limit) {
        uint8_t b0 = buf[i];
        if (b0 < 0x80u) {
            i += 1u;
        } else if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (limit - i < 2u || (buf[i + 1u] & 0xC0u) != 0x80u) break;
            i += 2u;
        } else if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (limit - i < 3u) break;
            uint8_t b1 = buf[i + 1u];
            uint8_t b2 = buf[i + 2u];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) break;
            if ((b0 == 0xE0u && b1 < 0xA0u) || (b0 == 0xEDu && b1 >= 0xA0u)) break;
            i += 3u;
        } else if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (limit - i < 4u) break;
            uint8_t b1 = buf[i + 1u];
            uint8_t b2 = buf[i + 2u];
            uint8_t b3 = buf[i + 3u];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) break;
            if ((b0 == 0xF0u && b1 < 0x90u) || (b0 == 0xF4u && b1 >= 0x90u)) break;
            i += 4u;
        } else {
            break;
        }
    }
    return i;
}

// Decodes the first valid RFC-3629 Unicode scalar in `buf[0..len]`, or 0 when empty/invalid.
static inline uint32_t ui_utf8_first_scalar(const uint8_t *buf, size_t len) {
    size_t valid = ui_utf8_clamp(buf, len, len < 4u ? len : 4u);
    if (valid == 0u) return 0u;
    uint8_t b0 = buf[0];
    if (b0 < 0x80u) return (uint32_t)b0;
    if (b0 <= 0xDFu) return (((uint32_t)(b0 & 0x1Fu)) << 6) | (uint32_t)(buf[1] & 0x3Fu);
    if (b0 <= 0xEFu) {
        return (((uint32_t)(b0 & 0x0Fu)) << 12)
             | (((uint32_t)(buf[1] & 0x3Fu)) << 6)
             | (uint32_t)(buf[2] & 0x3Fu);
    }
    return (((uint32_t)(b0 & 0x07u)) << 18)
         | (((uint32_t)(buf[1] & 0x3Fu)) << 12)
         | (((uint32_t)(buf[2] & 0x3Fu)) << 6)
         | (uint32_t)(buf[3] & 0x3Fu);
}

// Decodes one RFC-3629 Unicode scalar at byte offset `i` of `s[0..len]`, returning 0 when
// `!s || i >= len` and U+FFFD on malformed UTF-8.
static inline uint32_t ui_utf8_scalar_at(const uint8_t *s, size_t len, size_t i) {
    if (!s || i >= len) return 0u;
    uint32_t cp = ui_utf8_first_scalar(s + i, len - i);
    return (cp != 0u || s[i] == 0u) ? cp : 0xFFFDu;
}

// Whether text from the input method is to replace [loc, loc + len) of the field, in UTF-16 units,
// before it goes in: the accents under a held key, or a word taken back for conversion. Not while
// something is composed, which the text replaces by itself, and not when the field's selection
// (`sel_start..sel_end`) is that range already.
static inline bool ui_ime_replaces(uint64_t loc, uint64_t len, bool cursor_active, uint32_t preedit_len,
                                   uint32_t sel_start, uint32_t sel_end, int32_t *from, int32_t *to) {
    if (!cursor_active || preedit_len > 0u || loc > (uint64_t)INT32_MAX || len > (uint64_t)INT32_MAX - loc) return false;
    if (loc == sel_start && loc + len == sel_end) return false;
    *from = (int32_t)loc;
    *to = (int32_t)(loc + len);
    return true;
}

// The focused field's text, for an input method that asks what is there. Zeroed when it changes.
#define UI_IME_DOC_CAP 4096u
typedef struct UiImeDoc { uint8_t bytes[UI_IME_DOC_CAP]; uint32_t len; } UiImeDoc;

static inline void ui_ime_wipe(uint8_t *bytes, size_t len) {
    volatile uint8_t *p = bytes;
    for (size_t i = 0u; i < len; i++) p[i] = 0u;
}

static inline void ui_ime_doc_set(UiImeDoc *d, const uint8_t *text, size_t len) {
    ui_ime_wipe(d->bytes, d->len);
    d->len = 0u;
    if (!text || len > UI_IME_DOC_CAP) return;
    d->len = (uint32_t)ui_utf8_clamp(text, len, len);
    memcpy(d->bytes, text, d->len);
}

// UTF-16 units `loc..loc + len` of what the field shows: its text, with `mark` in place of units
// `sel_start..sel_end` while something is composed. Whole characters only. Copies up to `cap`
// bytes, gives their number, and the range they are in `*got_loc`, `*got_len`.
static inline size_t ui_ime_substring(const UiImeDoc *d, uint32_t sel_start, uint32_t sel_end, const uint8_t *mark, size_t mark_len,
                                      uint64_t loc, uint64_t len, uint8_t *out, size_t cap, uint64_t *got_loc, uint64_t *got_len) {
    size_t n = 0u;
    uint64_t shown = 0u, field = 0u, first = 0u, units = 0u;
    uint64_t end = len > UINT64_MAX - loc ? UINT64_MAX : loc + len;
    bool marked = mark_len == 0u;
    size_t i = 0u, m = 0u;
    // Without its text (secure, or too long) only what is composed can be told.
    bool known = d->len > 0u;
    if (!known) { shown = sel_start; field = sel_start; }
    for (;;) {
        const uint8_t *c;
        size_t left;
        bool in_mark = !marked && field >= sel_start;
        if (in_mark && m == mark_len) { marked = true; continue; }
        if (in_mark) { c = mark + m; left = mark_len - m; }
        else { if (i >= d->len) break; c = d->bytes + i; left = d->len - i; }
        size_t step = *c < 0x80u ? 1u : *c < 0xE0u ? 2u : *c < 0xF0u ? 3u : 4u;
        if (step > left) break;
        uint64_t wide = step == 4u ? 2u : 1u;
        if (in_mark) m += step;
        else {
            i += step;
            field += wide;
            if (mark_len > 0u && field > sel_start && field <= sel_end) continue;  // under the composition
        }
        if (shown >= loc && shown + wide <= end) {
            if (n + step > cap) break;
            if (n == 0u) first = shown;
            memcpy(out + n, c, step);
            n += step;
            units += wide;
        }
        shown += wide;
        if (shown >= end) break;
    }
    if (got_loc) *got_loc = first;
    if (got_len) *got_len = units;
    return n;
}

// Fixed-capacity FIFO queue of NUL-terminated UTF-8 IME commit payloads (zero-init is empty).
typedef struct UiImeCommitQueue {
    char     slots[UI_IME_COMMIT_MAX][UI_IME_BUF_CAP];
    uint32_t lens[UI_IME_COMMIT_MAX];
    uint32_t head;
    uint32_t tail;
    uint32_t count;
} UiImeCommitQueue;

// Clamps `buf[0..len]` to a valid RFC-3629 UTF-8 prefix within UI_IME_BUF_CAP - 1 and enqueues it.
// Returns the stored byte length, or 0 if empty, invalid at byte 0, or full (leaving queue intact).
static inline uint32_t ui_ime_commit_queue_push(UiImeCommitQueue *q, const uint8_t *buf, size_t len) {
    if (!q || !buf || q->count >= UI_IME_COMMIT_MAX) return 0u;
    size_t n = ui_utf8_clamp(buf, len, UI_IME_BUF_CAP - 1u);
    if (n == 0u) return 0u;
    uint32_t slot = q->tail;
    memcpy(q->slots[slot], buf, n);
    q->slots[slot][n] = '\0';
    q->lens[slot] = (uint32_t)n;
    q->tail = (slot + 1u) % UI_IME_COMMIT_MAX;
    q->count++;
    return (uint32_t)n;
}

// Reverts the most recently pushed commit (e.g. if pushing the paired UI_EV_COMMIT failed).
static inline void ui_ime_commit_queue_unpush(UiImeCommitQueue *q) {
    if (!q || q->count == 0u) return;
    uint32_t slot = (q->tail + UI_IME_COMMIT_MAX - 1u) % UI_IME_COMMIT_MAX;
    ui_ime_wipe((uint8_t *)q->slots[slot], q->lens[slot]);
    q->lens[slot] = 0u;
    q->tail = slot;
    q->count--;
}

// Returns the valid UTF-8 byte length of the oldest queued commit without popping, or 0 if empty.
static inline size_t ui_ime_commit_queue_peek_len(const UiImeCommitQueue *q) {
    if (!q || q->count == 0u) return 0u;
    uint32_t slot = q->head % UI_IME_COMMIT_MAX;
    size_t slen = (size_t)q->lens[slot];
    if (slen >= UI_IME_BUF_CAP) slen = UI_IME_BUF_CAP - 1u;
    return ui_utf8_clamp((const uint8_t *)q->slots[slot], slen, slen);
}

// Non-destructive pop: copies the oldest queued commit into `out[0..out_cap]` only when `out_cap`
// fits the entire valid UTF-8 entry. When `out_cap < valid_len`, returns 0 and leaves the queue
// intact so the caller can retry with a buffer of at least `ev.a` / `peek_len()` bytes.
// NUL-terminates `out[n]` when `n < out_cap`.
static inline size_t ui_ime_commit_queue_pop(UiImeCommitQueue *q, uint8_t *out, size_t out_cap) {
    if (!q || !out || out_cap == 0u || q->count == 0u) return 0u;
    uint32_t slot = q->head % UI_IME_COMMIT_MAX;
    size_t slen = (size_t)q->lens[slot];
    if (slen >= UI_IME_BUF_CAP) slen = UI_IME_BUF_CAP - 1u;
    size_t valid = ui_utf8_clamp((const uint8_t *)q->slots[slot], slen, slen);
    if (out_cap < valid) return 0u;
    if (valid > 0u) memcpy(out, q->slots[slot], valid);
    if (valid < out_cap) out[valid] = 0u;
    ui_ime_wipe((uint8_t *)q->slots[slot], slen);
    q->lens[slot] = 0u;
    q->head = (slot + 1u) % UI_IME_COMMIT_MAX;
    q->count--;
    return valid;
}
