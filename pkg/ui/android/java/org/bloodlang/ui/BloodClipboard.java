package org.bloodlang.ui;

import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;

import java.nio.charset.StandardCharsets;

/** The phone's clipboard for pkg/ui: what the fields and `Cmds.copy_secret` put there and read. */
final class BloodClipboard {
    private static final Handler main = new Handler(Looper.getMainLooper());
    /** Counts copies: a secret goes when its time is over only if nothing was copied here since. */
    private static int last;
    private static boolean secretThere;

    private BloodClipboard() {}

    private static ClipboardManager of(Context c) { return c.getSystemService(ClipboardManager.class); }

    /**
     * Empty text clears it. `ms` over 0: a secret. Android is told not to show it, and it is cleared after that
     * time: whatever is there then, for an app in the background may not look (API 29).
     */
    static synchronized boolean write(Context c, byte[] text, long ms) {
        try {
            Context app = c.getApplicationContext();
            int mine = ++last;
            secretThere = false;
            if (text.length == 0) { of(app).clearPrimaryClip(); return true; }
            ClipData clip = ClipData.newPlainText("", new String(text, StandardCharsets.UTF_8));
            if (ms > 0) {
                PersistableBundle told = new PersistableBundle();
                // ClipDescription.EXTRA_IS_SENSITIVE, a constant since API 33.
                told.putBoolean("android.content.extra.IS_SENSITIVE", true);
                clip.getDescription().setExtras(told);
            }
            of(app).setPrimaryClip(clip);
            secretThere = ms > 0;
            if (ms > 0) main.postDelayed(() -> { synchronized (BloodClipboard.class) { if (mine == last) forget(app); } }, ms);
            return true;
        } catch (RuntimeException e) { return false; }
    }

    /** Clears a secret put there by {@link #write} and not replaced here since. */
    static synchronized boolean forget(Context c) {
        if (!secretThere) return false;
        try { of(c.getApplicationContext()).clearPrimaryClip(); } catch (RuntimeException e) { return false; }
        secretThere = false;
        last++;
        return true;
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
