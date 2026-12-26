// Runs the clipboard guard of ui_secret.h against a file in place of a clipboard. Every way a
// program can end is tried with a real process. Built and run by secret_guard_tests.blood; with
// -DUI_SECRET_BREAK=<n> one line is wrong, and that same run must fail.
#define _GNU_SOURCE 1
#include "ui_secret.h"

extern char **environ;

// The clipboard: line one the mark, line two the text. BLOOD_UI_TEST_CLIP names the file.
static void clip_put(const char *mark, const char *text) {
    char tmp[512];
    const char *path = getenv("BLOOD_UI_TEST_CLIP");
    (void)snprintf(tmp, sizeof tmp, "%s.%d", path, (int)getpid());
    FILE *f = fopen(tmp, "w");
    if (!f) exit(90);
    (void)fprintf(f, "%s\n%s\n", mark, text);
    (void)fclose(f);
    (void)rename(tmp, path);
}
bool ui_clip_has_mark(const char *mark) {
    char line[128] = { 0 };
    FILE *f = fopen(getenv("BLOOD_UI_TEST_CLIP"), "r");
    if (!f) return false;
    bool ok = fgets(line, sizeof line, f) != NULL;
    (void)fclose(f);
#if UI_SECRET_BREAK == 1
    (void)mark;
    return ok; // Takes any copy for its own.
#else
    return ok && strncmp(line, mark, strlen(mark)) == 0;
#endif
}
void ui_clip_clear(void) {
#if UI_SECRET_BREAK == 3
    (void)usleep(60000); // Holds the old guard between its look and its clear.
#endif
    clip_put("", "");
}

static bool clip_holds(const char *text) {
    char line[128] = { 0 };
    FILE *f = fopen(getenv("BLOOD_UI_TEST_CLIP"), "r");
    if (!f) return false;
    bool ok = fgets(line, sizeof line, f) && fgets(line, sizeof line, f);
    (void)fclose(f);
    return ok && strncmp(line, text, strlen(text)) == 0 && line[strlen(text)] == '\n';
}
static bool clip_gone_within(const char *text, int ms) {
    for (int i = 0; i < ms; i += 10) {
        if (!clip_holds(text)) return true;
        (void)usleep(10000);
    }
    return !clip_holds(text);
}

static const char *g_exe;
static void copy(const char *text, uint64_t ms) {
    char mark[UI_CLIP_MARK_CAP];
    if (!ui_clip_new_mark(mark) || !ui_clip_guard_start(g_exe, mark, ms, environ)) exit(91);
#if UI_SECRET_BREAK == 2
    (void)fcntl(g_clip_next.fd, F_SETFD, 0);
    if (fork() == 0) { (void)sleep(5); _exit(0); } // Another child that holds the pipe open.
#endif
#if UI_SECRET_BREAK == 3
    ui_clip_guard_settle(mark);
    (void)usleep(20000);
#endif
    clip_put(mark, text);
#if UI_SECRET_BREAK == 3
    (void)usleep(20000);
#else
    ui_clip_guard_settle(mark);
#endif
}

#define CHECK(c, n) do { if (!(c)) { fprintf(stderr, "ui_secret_test: line %d: %s\n", __LINE__, #c); return n; } } while (0)

// Copies in a child that then ends in one of several ways.
static int ends(const char *how) {
    pid_t pid = fork();
    if (pid == 0) {
        copy("child-secret", 60000);
        if (!clip_holds("child-secret")) _exit(92);
        if (strcmp(how, "return") == 0) exit(0);
        if (strcmp(how, "trap") == 0) _exit(101); // What a Blood trap does.
        if (strcmp(how, "abort") == 0) { (void)close(2); abort(); }
        (void)raise(SIGKILL);
    }
    int st = 0;
    (void)waitpid(pid, &st, 0);
    CHECK(!(WIFEXITED(st) && WEXITSTATUS(st) >= 90 && WEXITSTATUS(st) <= 92), 10);
    CHECK(clip_gone_within("child-secret", 1500), 11);
    return 0;
}

int main(int argc, char **argv) {
    (void)argc;
    g_exe = argv[0];
    char clip[512];
    (void)snprintf(clip, sizeof clip, "%s.clip", g_exe);
    (void)setenv("BLOOD_UI_TEST_CLIP", clip, 1); // The guards inherit it.
    const char *ways[] = { "return", "trap", "abort", "kill" };
    for (int i = 0; i < 4; i++) {
        int r = ends(ways[i]);
        if (r != 0) { fprintf(stderr, "ui_secret_test: program ended by %s\n", ways[i]); return r; }
    }

    copy("short", 300);
    CHECK(clip_holds("short"), 20);
    (void)usleep(100000);
    CHECK(clip_holds("short"), 21);
    CHECK(clip_gone_within("short", 1500), 22);

    // Something else was copied: neither the time nor `forget` may touch it.
    copy("first", 300);
    clip_put("", "mail");
    (void)usleep(700000);
    CHECK(clip_holds("mail"), 30);
    CHECK(!ui_clip_forget(), 31);
    CHECK(clip_holds("mail"), 32);

    // A second secret within the time of the first: the first guard must leave it alone.
    copy("one", 400);
    copy("two", 60000);
    (void)usleep(800000);
    CHECK(clip_holds("two"), 40);
    CHECK(ui_clip_forget(), 41);
    CHECK(!clip_holds("two"), 42);
    CHECK(!ui_clip_forget(), 43);

    // Bad marks and times never start a process.
    CHECK(!ui_clip_guard_start(g_exe, "no", 1000, environ), 50);
    CHECK(!ui_clip_guard_start(g_exe, "0123456789abcdef0123456789abcdef", 0, environ), 51);
    CHECK(!ui_clip_guard_start(g_exe, "0123456789abcdef0123456789abcdef", UI_CLIP_MAX_MS + 1, environ), 52);
    CHECK(!ui_clip_guard_start("/nonexistent", "0123456789abcdef0123456789abcdef", 1000, environ), 53);

    uint8_t key[64];
    memset(key, 'K', sizeof key);
    ui_secret_wipe(key, sizeof key);
    for (size_t i = 0; i < sizeof key; i++) CHECK(key[i] == 0u, 60);
    return 0;
}
