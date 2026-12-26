// A key may only be interpreted once the focus is where the keys before it put it: with a secret
// field ahead, the wrong moment takes a letter through the input method and leaves it in an event.
// Any key can move the focus: a field that is full, a letter that is a command. So after each key,
// click or command a host leaves the later ones where they are, in the system's queue, until the app has had
// it and asks for more. It also keeps a text typed by a program from overrunning the queue of
// committed texts, which has UI_IME_COMMIT_MAX places. Under the window's lock.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { UI_KEY_FREE = 0, UI_KEY_QUEUED = 1, UI_KEY_TAKEN = 2 };

typedef struct {
    uint8_t  state;
    // The app says that a change of focus is still under way (ImeCursor.pad).
    bool     moving;
    // A key was taken since the app polled last.
    bool     had_one;
    // Polls since then, of any window. A window that nobody polls, or a change that never ends, must
    // not lock the keyboard: then its keys come again, but as for a secret (ui_key_hold_blind).
    uint32_t polls;
} UiKeyHold;

#define UI_KEY_HOLD_POLLS 240u

// Such an event is on its way into the window's inbox.
static inline void ui_key_hold_begin(UiKeyHold *h) {
    if (h->state == UI_KEY_FREE && !h->moving) h->polls = 0u;
    h->state = UI_KEY_QUEUED;
    h->had_one = true;
}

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
    h->had_one = false;
    if ((h->state != UI_KEY_FREE || h->moving) && h->polls < UI_KEY_HOLD_POLLS) h->polls++;
}

// The app has yet to handle a key it was given, or is to be given.
static inline bool ui_key_hold_due(const UiKeyHold *h) {
    return h->state != UI_KEY_FREE && h->polls < UI_KEY_HOLD_POLLS;
}

static inline bool ui_key_hold_on(const UiKeyHold *h) {
    return h->had_one || ((h->state != UI_KEY_FREE || h->moving) && h->polls < UI_KEY_HOLD_POLLS);
}

// The wait has gone on for too long, and where the focus is is still not known.
static inline bool ui_key_hold_blind(const UiKeyHold *h) {
    return (h->state != UI_KEY_FREE || h->moving) && h->polls >= UI_KEY_HOLD_POLLS;
}
