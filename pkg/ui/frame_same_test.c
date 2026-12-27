// Judges ui_sig_mix (ui_frame_same.h) and the tick that is let pass (ui_queue_drain.h) against a
// display that takes one frame a refresh, in order. Driven by frame_same_tests.blood.
#include <stdio.h>
#include <stdlib.h>
#include "ui_frame_same.h"
#include "mac/ui_frame_sig.h"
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
    d = (UiQueueDrain){ 0 };
    CHECK(ui_drain_behind(&d) == 2u);
    (void)ui_drain_note(&d, 4u, false);
    CHECK(ui_drain_behind(&d) == 3u);
    (void)ui_drain_note(&d, 1u, false);
    CHECK(ui_drain_behind(&d) == 0u);
    // Reports that make no sense, and a pause in the middle.
    d = (UiQueueDrain){ 0 };
    CHECK(!ui_drain_note(&d, 0u, true) && !ui_drain_note(&d, 17u, true) && d.best == 0u);
    CHECK(!ui_drain_note(&d, 3u, false) && !ui_drain_note(&d, 4u, false) && !ui_drain_note(&d, 4u, false));
    ui_drain_rest(&d);
    CHECK(d.best == 3u && !ui_drain_note(&d, 4u, false) && !ui_drain_note(&d, 4u, false) && ui_drain_note(&d, 4u, false));
    return 0;
}

// Ten seconds at 120 Hz, of which the first `move` refreshes in every `cycle` change the picture. How
// many frames are not handed over in the last five, and the longest time without one, in refreshes.
static uint32_t held_back(uint32_t cycle, uint32_t move, uint32_t *longest) {
    UiFrameHold h = { 0 };
    uint32_t n = 0, row = 0;
    *longest = 0;
    for (uint32_t k = 0; k < 1200u; k++) {
        bool held = ui_frame_hold(&h, k % cycle >= move, 100.0 + k / 120.0);
        row = held ? row + 1u : 0u;
        if (k < 600u) continue;
        n += held;
        if (row > *longest) *longest = row;
    }
    return n;
}

static int hold_checks(void) {
    uint32_t longest;
    // A page that slides for half a second and rests for a tenth, a fifth, half a second.
    for (uint32_t rest = 12u; rest <= 60u; rest += 12u) CHECK(held_back(60u + rest, 60u, &longest) == 0u);
    // A long rest costs nothing but its first 0.8 s.
    CHECK(held_back(600u, 60u, &longest) == 600u - 60u - 95u);
    // A letter every 60 ms, a digit every second: all but the frames that change are held back.
    CHECK(held_back(7u, 1u, &longest) >= 600u * 6u / 7u - 1u && longest == 6u);
    CHECK(held_back(120u, 1u, &longest) == 595u && longest == 119u);
    // The frames begin again after a rest without any: the display is kept awake at once.
    UiFrameHold h = { 0 };
    for (uint32_t k = 0; k < 200u; k++) (void)ui_frame_hold(&h, k > 0u, 1.0 + k / 120.0);
    CHECK(ui_frame_hold(&h, true, 1.0 + 200.0 / 120.0));
    CHECK(!ui_frame_hold(&h, false, 5.0) && !ui_frame_hold(&h, true, 5.05) && !ui_frame_hold(&h, false, 5.06));
    // One a second with nothing new, as an app sends that looks at its clock: none.
    for (uint32_t k = 0; k < 20u; k++) CHECK(ui_frame_hold(&h, true, 10.0 + k));
    return 0;
}

// The Mac's renderer as far as it decides whether to hand a frame over, and what the display then shows.
typedef struct { uint64_t sig; UiFrameHold hold; char shown[8]; double now; } Screen;

// A line of text, and a secret of seven characters in the same place each time. `lost`: there was no
// drawable. True when the frame reached the display.
static bool show(Screen *s, const char *line, const char *secret, bool told_same, bool lost) {
    char text[16];
    memcpy(text, line, 8u);
    memcpy(text + 8, secret, 8u);
    TextRun runs[2];
    memset(runs, 0, sizeof runs);
    runs[0].byte_len = 8u;
    runs[1].byte_off = 8u;
    runs[1].byte_len = 7u;
    runs[1].align = UI_RUN_SECRET;
    s->now += 1.0;
    ui_shown_secrets(&s->sig, frame_has_secret(runs, 2u), told_same);
    uint64_t sig = ui_frame_sig(NULL, 0u, NULL, 0u, NULL, 0u, runs, 2u, (const uint8_t *)text, 16u, NULL, 0u, NULL, 0u, NULL, 0u, 0.0f);
    if (ui_frame_hold(&s->hold, sig != 0u && sig == s->sig, s->now) || lost) return false;
    s->sig = sig;
    memcpy(s->shown, secret, 8u);
    return true;
}

static int secret_checks(void) {
    Screen s = { 0 };
    CHECK(show(&s, "a line.", "one two", false, false));
    // Nothing changed: not again. Something beside it changed: again.
    CHECK(!show(&s, "a line.", "one two", true, false));
    CHECK(show(&s, "a word.", "one two", true, false) && !show(&s, "a word.", "one two", true, false));
    // Another secret of the same length, and nothing else: it goes out, and the old one is gone.
    const uint64_t before = s.sig;
    CHECK(show(&s, "a word.", "two one", false, false) && strcmp(s.shown, "two one") == 0);
    // The number that is kept is the same for both: there is nothing of the secret in it.
    CHECK(s.sig == before);
    // The frame with the new one got lost. The next has the same secret as that, and must go out all the same.
    CHECK(!show(&s, "a word.", "six ten", false, true) && strcmp(s.shown, "two one") == 0);
    CHECK(show(&s, "a word.", "six ten", true, false) && strcmp(s.shown, "six ten") == 0);
    CHECK(!show(&s, "a word.", "six ten", true, false));
    return 0;
}

static uint64_t sig_of(const char *text, uint32_t run_at, uint32_t run_len, uint32_t icon_at) {
    TextRun run;
    IconRun icon;
    memset(&run, 0, sizeof run);
    memset(&icon, 0, sizeof icon);
    run.byte_off = run_at;
    run.byte_len = run_len;
    icon.byte_off = icon_at;
    icon.byte_len = 4u;
    return ui_frame_sig(NULL, 0u, NULL, 0u, &icon, 1u, &run, 1u, (const uint8_t *)text, strlen(text), NULL, 0u, NULL, 0u, NULL, 0u, 0.0f);
}

// A line, a text that only a screen reader gets, and the name of a mark.
static int unseen_checks(void) {
    const uint64_t h = sig_of("a line.10 leftlock", 0u, 7u, 14u);
    // The unseen text says something else, or is shorter, so that all behind it lies elsewhere.
    CHECK(sig_of("a line.17 leftlock", 0u, 7u, 14u) == h && sig_of("a line.9 leftlock", 0u, 7u, 13u) == h);
    CHECK(sig_of("10 lefta line.lock", 7u, 7u, 14u) == h && sig_of("9 lefta line.lock", 6u, 7u, 13u) == h);
    // What is seen counts: the line, its length, the mark; and so does which of them says what.
    CHECK(sig_of("a word.10 leftlock", 0u, 7u, 14u) != h && sig_of("a line.10 leftlock", 0u, 6u, 14u) != h);
    CHECK(sig_of("a line.10 leftopen", 0u, 7u, 14u) != h);
    CHECK(sig_of("lineopen", 0u, 4u, 4u) != sig_of("openline", 0u, 4u, 4u));
    return 0;
}

// Two of all that a frame is made of, one of the texts a secret, told as unchanged. Whatever else is another
// (colour, place, clip, size, picture, a line, how many there are), it is another frame.
static int part_checks(void) {
    static struct { QuadInst q[2]; TriInst t[2]; IconRun i[2]; TextRun r[2]; StrokeInst s[2]; ImageInst m[2]; ClipRect c[2]; } f;
    const uint8_t *text = (const uint8_t *)"linelockopendots";
    for (uint32_t k = 0; k < 2u; k++) {
        f.r[k].byte_off = 12u * k; f.r[k].byte_len = 4u;
        f.i[k].byte_off = 4u + 4u * k; f.i[k].byte_len = 4u;
    }
    f.r[1].align = UI_RUN_SECRET;
    #define SIG(n, w) ui_frame_sig(f.q, 2u, f.t, 2u, f.i, 2u, f.r, (n), text, 16u, f.s, 2u, f.m, 2u, f.c, 2u, (w))
    const uint64_t h = SIG(2u, 0.0f);
    CHECK(h != 0u && SIG(2u, 1.0f) != h && SIG(1u, 0.0f) != h);
    uint8_t *raw = (uint8_t *)&f;
    for (size_t at = 0; at < sizeof f; at++) {
        bool off = false;
        for (uint32_t k = 0; k < 2u; k++) {
            const size_t r = (size_t)((uint8_t *)&f.r[k].byte_off - raw), i = (size_t)((uint8_t *)&f.i[k].byte_off - raw);
            off = off || (at >= r && at < r + 4u) || (at >= i && at < i + 4u);
        }
        if (off) continue; // where a text lies says nothing by itself: unseen_checks
        raw[at] ^= 0x20u;
        CHECK(SIG(2u, 0.0f) != h);
        raw[at] ^= 0x20u;
    }
    CHECK(SIG(2u, 0.0f) == h);
    // A picture that others draw to: never the same.
    f.m[1].image = UI_IMAGE_EXTERNAL | 1u;
    CHECK(SIG(2u, 0.0f) == 0u);
    #undef SIG
    return 0;
}

int main(void) { return part_checks() || unseen_checks() || same_checks() || drain_checks() || hold_checks() || secret_checks(); }
