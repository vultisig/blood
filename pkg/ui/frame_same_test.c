// Judges ui_sig_mix (ui_frame_same.h) and the tick that is let pass (ui_queue_drain.h) against a
// display that takes one frame a refresh, in order. Driven by frame_same_tests.blood.
#include <stdio.h>
#include <stdlib.h>
#include "ui_frame_same.h"
#include "ui_queue_drain.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "frame_same_test: line %d\n", __LINE__); return 1; } } while (0)

static int same_checks(void) {
    uint8_t a[203], b[203];
    for (size_t i = 0; i < sizeof a; i++) a[i] = b[i] = (uint8_t)(i * 37u);
    for (size_t len = 0; len <= sizeof a; len++) {
        uint64_t h = ui_sig_mix(1u, a, len);
        CHECK(h == ui_sig_mix(1u, b, len) && h != ui_sig_mix(2u, a, len));
        // Every bit counts, and so does what is not there: a zero more is another frame.
        for (size_t i = 0; i < len; i++) {
            b[i] ^= (uint8_t)(1u << (i % 8u));
            CHECK(ui_sig_mix(1u, b, len) != h);
            b[i] = a[i];
        }
    }
    static const uint8_t zeros[32];
    for (size_t len = 1; len <= sizeof zeros; len++) CHECK(ui_sig_mix(1u, zeros, len) != ui_sig_mix(1u, zeros, len - 1u));
    CHECK(ui_sig_mix(ui_sig_mix(1u, a, 8u), a + 8, 8u) != ui_sig_mix(ui_sig_mix(1u, a + 8, 8u), a, 8u));
    return 0;
}

typedef struct { uint32_t passed, blank, last, most; } Run;

// `n` refreshes. A frame can be shown `best` refreshes after its tick at the earliest. The display
// misses its turn at refresh `miss`; `extra` frames more go out at the first tick. A frame waits for a
// drawable when it has to queue, or `always`.
static Run play(uint32_t n, uint32_t best, uint32_t miss, uint32_t extra, bool always, bool drain) {
    Run r = { 0 };
    UiQueueDrain d = { 0 };
    static uint32_t queue[1u << 15];
    uint32_t head = 0, tail = 0;
    bool pass = false, begun = false;
    for (uint32_t k = 0; k < n; k++) {
        if (pass) { r.passed++; pass = false; }
        else for (uint32_t i = 0; i <= (k == 0u ? extra : 0u); i++) queue[tail++] = k;
        if (k == miss) { r.blank += 1u; continue; }
        if (head < tail && k >= queue[head] + best) {
            uint32_t came = k - queue[head++];
            begun = true;
            r.last = came;
            if (came > r.most) r.most = came;
            pass = drain && ui_drain_note(&d, came, always || came > best);
        } else if (begun) r.blank++;
    }
    return r;
}

static int drain_checks(void) {
    const uint32_t never = UINT32_MAX;
    // Without it, one refresh missed or one frame too many is paid for by every frame after it.
    CHECK(play(5000u, 3u, 400u, 0u, false, false).last == 4u);
    CHECK(play(5000u, 3u, never, 1u, false, false).last == 4u);
    for (uint32_t best = 1u; best <= 4u; best++) {
        Run fine = play(5000u, best, never, 0u, false, true);
        CHECK(fine.last == best && fine.passed == 0u && fine.blank == 0u);
        // One tick is let pass, and the only refresh without a new frame is the one that was missed.
        Run missed = play(5000u, best, 400u, 0u, false, true);
        CHECK(missed.last == best && missed.passed == 1u && missed.blank == 1u);
        // Also when it never was better: the wait for a drawable tells.
        Run full = play(5000u, best, never, 1u, false, true);
        CHECK(full.last == best && full.passed == 1u && full.blank == 0u);
        Run fuller = play(5000u, best, never, 2u, false, true);
        CHECK(fuller.last == best && fuller.passed == 2u && fuller.blank == 0u);
        // Where every frame waits, it is tried twice and then left alone.
        Run slow = play(30000u, best, never, 0u, true, true);
        CHECK(slow.last == best && slow.passed == 2u);
    }
    // The way to the display got longer for good: no more than two ticks go into finding out.
    UiQueueDrain d = { 0 };
    uint32_t passed = 0;
    for (uint32_t i = 0; i < 30000u; i++) if (ui_drain_note(&d, i < 100u ? 3u : 4u, false)) passed++;
    CHECK(passed == 2u);
    // Reports that make no sense, and a pause in the middle.
    d = (UiQueueDrain){ 0 };
    CHECK(!ui_drain_note(&d, 0u, true) && !ui_drain_note(&d, 17u, true) && d.best == 0u);
    CHECK(!ui_drain_note(&d, 3u, false) && !ui_drain_note(&d, 4u, false) && !ui_drain_note(&d, 4u, false));
    ui_drain_rest(&d);
    CHECK(d.best == 3u && !ui_drain_note(&d, 4u, false) && !ui_drain_note(&d, 4u, false) && ui_drain_note(&d, 4u, false));
    return 0;
}

int main(void) { return same_checks() || drain_checks(); }
