#!/bin/sh
# The real BloodClipboard and ClipboardExpiry against a made-up clipboard, clock, alarm and disk, on a JVM: a copied secret goes when its time is
# over, in a process that lives, is gone or was force stopped, and what somebody else copied stays wherever the app may look.
# No Android SDK or emulator needed. Requires JDK 17 or later.
set -eu
src=$(cd "$(dirname "$0")/../java/org/bloodlang/ui" && pwd)
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
put() { mkdir -p "$d/$(dirname "$1")"; cat > "$d/$1"; }
put android/app/AlarmManager.java <<'J'
package android.app;
public class AlarmManager {
    public static final int ELAPSED_REALTIME_WAKEUP = 2;
    public static PendingIntent set; public static long at; public static boolean broken;
    public void setAndAllowWhileIdle(int type, long when, PendingIntent p) { if (broken) throw new IllegalStateException("too many"); set = p; at = when; }
    public void cancel(PendingIntent p) { set = null; }
}
J
put android/app/PendingIntent.java <<'J'
package android.app;
import android.content.*;
public class PendingIntent {
    public static final int FLAG_UPDATE_CURRENT = 1, FLAG_IMMUTABLE = 2;
    public Intent intent;
    public static PendingIntent getBroadcast(Context c, int n, Intent i, int flags) { PendingIntent p = new PendingIntent(); p.intent = i; return p; }
}
J
put android/content/Intent.java <<'J'
package android.content;
public class Intent {
    public static final int FLAG_RECEIVER_FOREGROUND = 4;
    public String extra; public Class<?> to;
    public Intent(Context c, Class<?> k) { to = k; }
    public Intent putExtra(String k, String v) { extra = v; return this; }
    public Intent addFlags(int f) { return this; }
    public String getStringExtra(String k) { return extra; }
}
J
put android/content/BroadcastReceiver.java <<'J'
package android.content;
public abstract class BroadcastReceiver { public abstract void onReceive(Context c, Intent i); }
J
put android/content/SharedPreferences.java <<'J'
package android.content;
import java.util.*;
public class SharedPreferences {
    public static final Map<String, Object> disk = new HashMap<>();
    public boolean contains(String k) { return disk.containsKey(k); }
    public String getString(String k, String or) { return (String) disk.getOrDefault(k, or); }
    public long getLong(String k, long or) { return (Long) disk.getOrDefault(k, or); }
    public Editor edit() { return new Editor(); }
    public static class Editor {
        public Editor putString(String k, String v) { disk.put(k, v); return this; }
        public Editor putLong(String k, long v) { disk.put(k, v); return this; }
        public Editor clear() { disk.clear(); return this; }
        public boolean commit() { return true; }
        public void apply() { }
    }
}
J
put android/content/Context.java <<'J'
package android.content;
public class Context {
    public static final int MODE_PRIVATE = 0;
    public Context getApplicationContext() { return this; }
    public SharedPreferences getSharedPreferences(String n, int m) { return new SharedPreferences(); }
    @SuppressWarnings("unchecked") public <T> T getSystemService(Class<T> k) { return k == ClipboardManager.class ? (T) new ClipboardManager() : (T) new android.app.AlarmManager(); }
}
J
put android/content/ClipDescription.java <<'J'
package android.content;
public class ClipDescription { android.os.PersistableBundle e; public void setExtras(android.os.PersistableBundle b) { e = b; } public android.os.PersistableBundle getExtras() { return e; } }
J
put android/content/ClipData.java <<'J'
package android.content;
public class ClipData {
    public String text; ClipDescription d = new ClipDescription();
    public record Item(String t) { public CharSequence coerceToText(Context c) { return t; } }
    public static ClipData newPlainText(CharSequence l, CharSequence t) { ClipData c = new ClipData(); c.text = t.toString(); return c; }
    public ClipDescription getDescription() { return d; }
    public int getItemCount() { return 1; }
    public Item getItemAt(int i) { return new Item(text); }
}
J
put android/content/ClipboardManager.java <<'J'
package android.content;
public class ClipboardManager {
    public static ClipData there; public static boolean focus = true;
    public void setPrimaryClip(ClipData c) { there = c; }
    public void clearPrimaryClip() { there = null; }
    public ClipData getPrimaryClip() { return focus ? there : null; }
    public ClipDescription getPrimaryClipDescription() { return focus && there != null ? there.d : null; }
}
J
put android/os/PersistableBundle.java <<'J'
package android.os;
public class PersistableBundle { java.util.Map<String, Object> m = new java.util.HashMap<>(); public String all() { return m.toString(); } public void putBoolean(String k, boolean v) { m.put(k, v); } public boolean getBoolean(String k) { return m.get(k) == Boolean.TRUE; } public void putString(String k, String v) { m.put(k, v); } public String getString(String k) { return (String) m.get(k); } }
J
put android/os/SystemClock.java <<'J'
package android.os;
public class SystemClock { public static long now = 1000; public static long elapsedRealtime() { return now; } }
J
put android/os/Looper.java <<'J'
package android.os;
public class Looper { public static Looper getMainLooper() { return new Looper(); } }
J
put android/os/Handler.java <<'J'
package android.os;
import java.util.*;
public class Handler {
    public static final TreeMap<Long, List<Runnable>> due = new TreeMap<>();
    public Handler(Looper l) { }
    public boolean postDelayed(Runnable r, long ms) { due.computeIfAbsent(SystemClock.now + ms, k -> new ArrayList<>()).add(r); return true; }
}
J
mkdir -p "$d/org/bloodlang/ui"; cp "$src/BloodClipboard.java" "$d/org/bloodlang/ui/"; [ ! -f "$src/ClipboardExpiry.java" ] || cp "$src/ClipboardExpiry.java" "$d/org/bloodlang/ui/"
put org/bloodlang/ui/Clip.java <<'J'
package org.bloodlang.ui;
import android.app.AlarmManager;
import android.content.*;
import android.os.*;
public class Clip {
    static final Context c = new Context();
    static void is(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    static void copy(String t, long ms) { is(BloodClipboard.write(c, t.getBytes(), ms), "copied"); }
    static void other(String t) { new ClipboardManager().setPrimaryClip(ClipData.newPlainText("", t)); }
    static String there() { return ClipboardManager.there == null ? null : ClipboardManager.there.text; }
    /** Time goes by. `alive`: the process and its timers with it. The alarm wakes either, up to 45 s late. */
    static void pass(long s, boolean alive) throws Exception {
        long end = SystemClock.now + s * 1000;
        while (true) {
            long t = alive && !Handler.due.isEmpty() ? Handler.due.firstKey() : Long.MAX_VALUE, a = AlarmManager.set == null ? Long.MAX_VALUE : AlarmManager.at + 45000;
            if (Math.min(t, a) > end) break;
            SystemClock.now = Math.max(SystemClock.now, Math.min(t, a));
            if (t <= a) for (Runnable r : Handler.due.pollFirstEntry().getValue()) r.run();
            else { var i = AlarmManager.set.intent; AlarmManager.set = null; ((BroadcastReceiver) i.to.getDeclaredConstructor().newInstance()).onReceive(c, i); }
        }
        SystemClock.now = end;
    }
    /** The process is gone: what it had in memory with it. */
    static void die() throws Exception {
        Handler.due.clear();
        for (String f : new String[] { "last", "secretThere" }) { var x = BloodClipboard.class.getDeclaredField(f); x.setAccessible(true); if (x.getType() == int.class) x.setInt(null, 0); else x.setBoolean(null, false); }
    }
    static void afresh() throws Exception { die(); AlarmManager.set = null; AlarmManager.broken = false; SharedPreferences.disk.clear(); ClipboardManager.there = null; ClipboardManager.focus = true; }
    public static void main(String[] a) throws Exception {
        afresh(); copy("one", 60000);
        is(ClipboardManager.there.getDescription().getExtras().getBoolean("android.content.extra.IS_SENSITIVE"), "it is marked sensitive");
        is(!ClipboardManager.there.getDescription().getExtras().all().contains("blood"), "what others may read of it names nobody");
        is(!SharedPreferences.disk.toString().contains("one"), "nothing of it is on the disk");
        ClipboardManager.focus = false; pass(59, true); is("one".equals(there()), "it is there for its time"); pass(2, true); is(there() == null, "a process that lives clears it");
        is(AlarmManager.set == null && SharedPreferences.disk.isEmpty(), "and leaves nothing behind");
        afresh(); copy("two", 60000); ClipboardManager.focus = false; die(); pass(106, false); is(there() == null, "gone or frozen: the alarm clears it");
        afresh(); copy("three", 60000); die(); AlarmManager.set = null; pass(300, false); is("three".equals(there()), "force stopped: nothing can");
        BloodClipboard.focused(c); is(there() == null, "but its next focus does");
        afresh(); copy("four", 60000); die(); pass(20, false); BloodClipboard.focused(c); is("four".equals(there()), "started again within the minute: it stays"); ClipboardManager.focus = false; pass(41, true); is(there() == null, "until the minute is over");
        afresh(); SystemClock.now = 90000000; copy("again", 60000); die(); SystemClock.now = 5000; BloodClipboard.focused(c); pass(61, true); is(there() == null, "the clock begun anew: no more than its minute");
        afresh(); SystemClock.now = 1000; copy("five", 60000); other("theirs"); BloodClipboard.focused(c); ClipboardManager.focus = false; pass(200, true); is("theirs".equals(there()), "somebody else's, once seen, stays");
        afresh(); copy("six", 60000); other("theirs"); pass(200, true); is("theirs".equals(there()), "and where the app may look when the time is over");
        afresh(); copy("seven", 60000); pass(50, true); copy("eight", 60000); ClipboardManager.focus = false; pass(58, true); is("eight".equals(there()), "a second secret has its own minute"); pass(3, true); is(there() == null, "and no more");
        afresh(); copy("nine", 60000); copy("plain", 0); ClipboardManager.focus = false; pass(300, true); is("plain".equals(there()), "a plain text stays");
        afresh(); AlarmManager.broken = true; copy("ten", 60000); is("ten".equals(there()), "no alarm to be had: it is copied all the same"); pass(61, true); is(there() == null, "and the timer clears it");
        System.out.println("BloodClipboard: a copied secret goes, alive, gone, stopped or started again; what others copied stays where it may look: ok");
    }
}
J
cd "$d"; find . -name '*.java' > all; javac -nowarn -d out @all; java -XX:ActiveProcessorCount=1 -ea -cp out org.bloodlang.ui.Clip
