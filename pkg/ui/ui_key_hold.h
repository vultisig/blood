// A key may only be interpreted once the focus is where the keys before it put it: with a secret
// field ahead, the wrong moment takes a letter through the input method and leaves it in an event.
// After an event that can move the focus a host leaves later keys and clicks where they are, in the
// system's queue, until the app has had the event and asks for more. Main thread only.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { UI_KEY_FREE = 0, UI_KEY_QUEUED = 1, UI_KEY_TAKEN = 2 };

typedef struct {
    uint8_t  state;
    // The app says that a change of focus is still under way (ImeCursor.pad).
    bool     moving;
    // Polls since then, of any window. A window that nobody polls, or a change that never ends, must
    // not lock the keyboard.
    uint32_t polls;
} UiKeyHold;

#define UI_KEY_HOLD_POLLS 240u

// An event that can move the focus went into the window's inbox.
static inline void ui_key_hold_begin(UiKeyHold *h) { h->state = UI_KEY_QUEUED; h->polls = 0u; }

// The app took events from the inbox; `empty`: all that were there.
static inline void ui_key_hold_taken(UiKeyHold *h, bool empty) {
    if (h->state == UI_KEY_QUEUED && empty) h->state = UI_KEY_TAKEN;
}

// The app asks this window for more: it has handled what it took, and has said where the focus is.
static inline void ui_key_hold_asked(UiKeyHold *h) {
    if (h->state == UI_KEY_TAKEN) h->state = UI_KEY_FREE;
    if (h->state == UI_KEY_FREE && !h->moving) h->polls = 0u;
}

// The app polls some window.
static inline void ui_key_hold_turn(UiKeyHold *h) {
    if ((h->state != UI_KEY_FREE || h->moving) && h->polls < UI_KEY_HOLD_POLLS) h->polls++;
}

static inline bool ui_key_hold_on(const UiKeyHold *h) {
    return (h->state != UI_KEY_FREE || h->moving) && h->polls < UI_KEY_HOLD_POLLS;
}
