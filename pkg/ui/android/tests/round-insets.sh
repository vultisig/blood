#!/bin/sh
# Exercise the actual edge encoder, queue and render-thread drain with a JVM host.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
view=$here/../java/org/bloodlang/ui/BloodView.java
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat > "$d/InsetsTest.java" <<'JAVA'
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

class InsetsTest {
    static class Build { static class VERSION { static int SDK_INT; } }
    static class Handler {
        Runnable pending;
        void post(Runnable action) { pending = action; }
    }
    static class Insets {
        int left, top, right, bottom;
        Insets(int top, int bottom) { this.top = top; this.bottom = bottom; }
    }
    static class DisplayCutout {
        int getSafeInsetLeft() { return 0; }
        int getSafeInsetTop() { return 0; }
        int getSafeInsetRight() { return 0; }
        int getSafeInsetBottom() { return 28; }
    }
    record WindowInsets(boolean isRound) {
        static class Type {
            static int statusBars() { return 1; }
            static int navigationBars() { return 2; }
            static int displayCutout() { return 4; }
            static int ime() { return 8; }
        }
        Insets getInsets(int type) {
            return switch (type) {
                case 1 -> new Insets(8, 0);
                case 2 -> new Insets(0, 16);
                case 4 -> new Insets(0, isRound ? 28 : 0);
                case 8 -> new Insets(0, 0);
                default -> throw new AssertionError(type);
            };
        }
        int getStableInsetTop() { return 8; }
        int getStableInsetLeft() { return 0; }
        int getStableInsetRight() { return 0; }
        int getStableInsetBottom() { return 16; }
        int getSystemWindowInsetBottom() { return 16; }
        DisplayCutout getDisplayCutout() { return isRound ? new DisplayCutout() : null; }
    }
    static final int EDGES = 257, IME = 268;
    Handler worker = new Handler();
    long token = 1;
    int lastEmittedImeHoldPx, count, shape, font;
    byte[] payload;
    float density = 2, fontScale = 1.25f;
    InsetsTest getResources() { return this; }
    InsetsTest getConfiguration() { return this; }
    void dispatch(Handler h, int kind, int mods, int a, int b, long ns, byte[] data, boolean request) {
        if (h != worker || kind != EDGES || mods != 0 || !request) throw new AssertionError();
        count++;
        font = a;
        shape = b;
        payload = data;
    }
JAVA
sed -n '/private final Object insetsLock = /,/private byte\[\] pendingImeUpper;/p
        /^    private int dp(float px)/p
        /^    private void emitEdges(/,/^    }/p
        /^    private void queueEdges(/,/^    }/p
        /^    private int drainInsets(/,/^    }/p
        /^    private void putLegacyEdges(/,/^    }/p
        /^    private void putEdges(/,/^    }/p
        /^    private void put(ByteBuffer /,/^    }/p' "$view" >> "$d/InsetsTest.java"
cat >> "$d/InsetsTest.java" <<'JAVA'
    void check(int api, boolean round) {
        Build.VERSION.SDK_INT = api;
        // Newest insets win. The shape must be taken from that same snapshot.
        emitEdges(new WindowInsets(!round), 0);
        Runnable first = worker.pending;
        emitEdges(new WindowInsets(round), 0);
        first.run();
        worker.pending.run();
        ByteBuffer expected = ByteBuffer.allocate(64).order(ByteOrder.LITTLE_ENDIAN);
        expected.putInt(4, 64).putInt(28, 128).putInt(44, round ? 224 : 0);
        if (count != 1 || font != 1250 || shape != (round ? 1 : 0) ||
                !java.util.Arrays.equals(payload, expected.array()))
            throw new AssertionError("API " + api + ", round=" + round + ", shape=" + shape);
    }
    public static void main(String[] args) {
        for (int api : new int[]{28, 30, 35})
            for (boolean round : new boolean[]{true, false}) new InsetsTest().check(api, round);
        System.out.println("round and rectangular edge events: 6 passed");
    }
}
JAVA
java -m jdk.compiler/com.sun.tools.javac.Main -source 17 -target 17 -nowarn -d "$d" "$d/InsetsTest.java"
java -cp "$d" InsetsTest
