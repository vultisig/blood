// The display takes one frame a refresh. If it misses one, or gets two at once, a frame stays queued
// behind the others for as long as frames follow: every one of them comes a refresh late, and
// nothing else shows it. Letting one tick pass without a frame empties the queue, and no refresh is
// without a picture, as the queued one is shown in it. How many refreshes a frame needs at best
// depends on the machine, so that is learnt here. Fed by the thread of the display link only.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t best;     // least refreshes from a tick to the display so far; 0: none known
    uint32_t from;     // what they were when the last tick was let pass
    uint8_t  late;     // frames in a row that might come sooner
    uint8_t  settling; // frames still on their way when a tick was let pass
    uint8_t  failed;   // ticks let pass in vain, in a row
    bool     trying;
    bool     deaf;     // waiting for a drawable turned out to be the rule here
} UiQueueDrain;

#define UI_DRAIN_LATE     3u
#define UI_DRAIN_SETTLING 4u

// A frame came to the display `refreshes` after its tick; `waited`: there was no free drawable for
// it at first. True when the next tick should pass without a frame.
static inline bool ui_drain_note(UiQueueDrain *d, uint32_t refreshes, bool waited) {
    if (refreshes == 0u || refreshes > 16u) return false;
    if (d->settling > 0u) { d->settling--; return false; }
    if (d->trying) {
        d->trying = false;
        if (refreshes < d->from) {
            d->failed = 0u;
        } else if (++d->failed >= 2u) {
            // It is as good as it gets, whatever it once was.
            d->failed = 0u;
            d->best = refreshes;
            d->deaf = true;
        }
    }
    if (d->best == 0u || refreshes < d->best) d->best = refreshes;
    if (refreshes <= d->best && (!waited || d->deaf)) { d->late = 0u; return false; }
    if (++d->late < UI_DRAIN_LATE) return false;
    d->late = 0u;
    d->from = refreshes;
    d->trying = true;
    d->settling = UI_DRAIN_SETTLING;
    return true;
}

// Refreshes from the time that a frame is drawn for, which is the one after its tick, to the one that
// shows it. Before any frame told: three from the tick, as measured on a Mac at 120 Hz.
static inline uint32_t ui_drain_behind(const UiQueueDrain *d) {
    return d->best == 0u ? 2u : d->best - 1u;
}

// The frames stopped: the display takes what is queued. What was learnt stays.
static inline void ui_drain_rest(UiQueueDrain *d) {
    d->late = 0u;
    d->settling = 0u;
    d->trying = false;
}
