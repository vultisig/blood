package org.bloodlang.ui;

import android.app.AlarmManager;
import android.app.PendingIntent;
import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import android.os.SystemClock;

import java.nio.charset.StandardCharsets;
import java.util.UUID;

/**
 * The phone's clipboard for pkg/ui: what the fields and `Cmds.copy_secret` put there and read.
 *
 * A secret goes when its time is over by a timer here; by an alarm, which {@link ClipboardExpiry} hears, when the process is gone or frozen by then;
 * and else when the app has the focus again (after a force stop, which takes the alarm too). The alarm is inexact and needs no permission: for a
 * minute Android takes up to three quarters of a minute more, and while the phone dozes, for a second secret, up to nine minutes. The clip has a random mark, and what is kept on the disk is that mark and the time,
 * nothing of the text.
 *
 * Where the app may look, only a clip with the mark is cleared. In the background it may not (API 29), so what another app has put there since is
 * cleared too.
 */
final class BloodClipboard {
    private static final Handler main = new Handler(Looper.getMainLooper());
    /** Counts copies: a secret goes when its time is over only if nothing was copied here since. */
    private static int last;
    private static boolean secretThere;

    private BloodClipboard() {}

    private static final String MARK = "org.bloodlang.ui.clip";
    /** Under what the clip has its mark: every app may read it, so it names nobody. */
    private static final String TOLD = "mark";

    private static SharedPreferences kept(Context app) { return app.getSharedPreferences(MARK, Context.MODE_PRIVATE); }

    private static PendingIntent alarm(Context app, String mark) {
        return PendingIntent.getBroadcast(app, 0, new Intent(app, ClipboardExpiry.class).putExtra(MARK, mark).addFlags(Intent.FLAG_RECEIVER_FOREGROUND),
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }

    /** Of the clip that is there: 1, the one with this mark; 0, another; -1, none, or the app may not look. */
    private static int whose(Context app, String mark) {
        ClipDescription d = of(app).getPrimaryClipDescription();
        if (d == null) return -1;
        PersistableBundle told = d.getExtras();
        return told != null && mark != null && mark.equals(told.getString(TOLD)) ? 1 : 0;
    }

    /** Nothing of ours is there to be cleared any more. */
    private static void settled(Context app) {
        secretThere = false;
        last++;
        app.getSystemService(AlarmManager.class).cancel(alarm(app, ""));
        kept(app).edit().clear().apply();
    }

    private static boolean clear(Context app) {
        if (whose(app, kept(app).getString(MARK, null)) != 0) of(app).clearPrimaryClip();
        settled(app);
        return true;
    }

    /** The alarm: only for the secret that was copied last. */
    static synchronized void expired(Context c, String mark) {
        Context app = c.getApplicationContext();
        try { if (mark != null && mark.equals(kept(app).getString(MARK, null))) clear(app); } catch (RuntimeException e) { }
    }

    /** With the focus, so that it may look: a secret of ours that outlived its time goes, one that has some left gets its timer again. */
    static synchronized void focused(Context c) {
        try {
            Context app = c.getApplicationContext();
            String mark = kept(app).getString(MARK, null);
            if (mark == null) return;
            int there = whose(app, mark);
            if (there < 0) return;
            // The time is counted from the phone's start: after another start it may lie far ahead.
            long left = Math.min(kept(app).getLong("due", 0) - SystemClock.elapsedRealtime(), kept(app).getLong("ms", 0));
            if (there == 0 || left <= 0) clear(app);
            else if (!secretThere) { secretThere = true; after(app, ++last, left); }
        } catch (RuntimeException e) { }
    }

    private static void outlive(Context app, String mark, long ms) {
        long due = SystemClock.elapsedRealtime() + ms;
        kept(app).edit().putString(MARK, mark).putLong("due", due).putLong("ms", ms).commit();
        app.getSystemService(AlarmManager.class).setAndAllowWhileIdle(AlarmManager.ELAPSED_REALTIME_WAKEUP, due, alarm(app, mark));
    }

    private static void after(Context app, int mine, long ms) {
        main.postDelayed(() -> { synchronized (BloodClipboard.class) { if (mine == last) forget(app); } }, ms);
    }

    private static ClipboardManager of(Context c) { return c.getSystemService(ClipboardManager.class); }

    /**
     * Empty text clears it. `ms` over 0: a secret. Android is told not to show it, and it is cleared after that time.
     */
    static synchronized boolean write(Context c, byte[] text, long ms) {
        try {
            Context app = c.getApplicationContext();
            if (kept(app).contains(MARK)) settled(app);
            int mine = ++last;
            secretThere = false;
            if (text.length == 0) { of(app).clearPrimaryClip(); return true; }
            ClipData clip = ClipData.newPlainText("", new String(text, StandardCharsets.UTF_8));
            if (ms > 0) {
                PersistableBundle told = new PersistableBundle();
                // ClipDescription.EXTRA_IS_SENSITIVE, a constant since API 33.
                told.putBoolean("android.content.extra.IS_SENSITIVE", true);
                String mark = UUID.randomUUID().toString();
                told.putString(TOLD, mark);
                clip.getDescription().setExtras(told);
                // Before the clip: a process that ends right after it leaves nothing that nobody clears. Without it there is still the timer.
                try { outlive(app, mark, ms); } catch (RuntimeException e) { }
            }
            of(app).setPrimaryClip(clip);
            secretThere = ms > 0;
            if (ms > 0) after(app, mine, ms);
            return true;
        } catch (RuntimeException e) { return false; }
    }

    /** Clears a secret put there by {@link #write} and not replaced here since. */
    static synchronized boolean forget(Context c) {
        if (!secretThere) return false;
        try { return clear(c.getApplicationContext()); } catch (RuntimeException e) { return false; }
    }

    /** Its text, or null: there is none, or Android gives none to an app without the focus. */
    static byte[] read(Context c) {
        try {
            ClipData clip = of(c).getPrimaryClip();
            if (clip == null || clip.getItemCount() == 0) return null;
            CharSequence text = clip.getItemAt(0).coerceToText(c);
            return text == null ? null : text.toString().getBytes(StandardCharsets.UTF_8);
        } catch (RuntimeException e) { return null; }
    }
}
