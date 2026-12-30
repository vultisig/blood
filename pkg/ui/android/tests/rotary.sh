#!/bin/sh
# Exercise the real generic motion handler against a recording host on a JVM.
# No Android SDK or emulator needed. Requires JDK 17 or later.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
view=$here/../java/org/bloodlang/ui/BloodView.java
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat > "$d/RotaryTest.java" <<'JAVA'
class InputDevice {
    static final int SOURCE_ROTARY_ENCODER = 0x00400000, SOURCE_MOUSE = 0x2002;
}
record MotionEvent(int action, int source, float axis, float horizontal, float vertical) {
    static final int ACTION_SCROLL = 8, AXIS_SCROLL = 26, AXIS_HSCROLL = 10, AXIS_VSCROLL = 9;
    int getActionMasked() { return action; }
    long getEventTime() { return 7; }
    boolean isFromSource(int s) { return (source & s) == s; }
    float getX() { return 13; }
    float getY() { return 21; }
    float getAxisValue(int a) {
        return switch (a) {
            case AXIS_SCROLL -> axis;
            case AXIS_HSCROLL -> horizontal;
            case AXIS_VSCROLL -> vertical;
            default -> throw new AssertionError(a);
        };
    }
}
class Parent {
    boolean delegated;
    public boolean onGenericMotionEvent(MotionEvent e) { delegated = true; return false; }
}
class RotaryTest extends Parent {
    static final int MOVE = 3, SCROLL = 6;
    final RotaryTest config = this;
    float getScaledHorizontalScrollFactor() { return 12; }
    float getScaledVerticalScrollFactor() { return 20; }
    int getWidth() { return 401; }
    int getHeight() { return 351; }
    final float density = 2;
    String sent = "";
    void send(int kind, int mods, int x, int y, long ns, byte[] data) {
        if (ns != 7000000L || mods != 0 || data != null) throw new AssertionError();
        sent += kind + ":" + x + "," + y + " ";
    }
JAVA
sed -n '/^    private int dp(float px)/p; /^    @Override public boolean onGenericMotionEvent(/,/^    }/p' "$view" >> "$d/RotaryTest.java"
cat >> "$d/RotaryTest.java" <<'JAVA'
    static void check(MotionEvent event, String expected) {
        RotaryTest view = new RotaryTest();
        boolean handled = view.onGenericMotionEvent(event);
        if (handled == expected.isEmpty() || view.delegated != expected.isEmpty() || !expected.equals(view.sent))
            throw new AssertionError(event + " produced " + view.sent);
    }
    public static void main(String[] args) {
        int crown = InputDevice.SOURCE_ROTARY_ENCODER;
        check(new MotionEvent(8, crown, 1, 0, 0), "3:1604,1404 6:0,160 ");
        check(new MotionEvent(8, crown, -0.5f, 0, 0), "3:1604,1404 6:0,-80 ");
        // Some encoders also report wheel axes. Consume a tick only once.
        check(new MotionEvent(8, crown | 1, 2, 3, -4), "3:1604,1404 6:0,320 ");
        check(new MotionEvent(8, crown, 0, 0, -2), "3:1604,1404 6:0,-320 ");
        check(new MotionEvent(8, InputDevice.SOURCE_MOUSE, 3, 2, 1), "3:104,168 6:-192,160 ");
        check(new MotionEvent(8, 0, 0, -1, 0), "3:104,168 6:96,0 ");
        check(new MotionEvent(2, crown, 1, 0, 0), "");
        System.out.println("rotary, wheel and delegation: 7 passed");
    }
}
JAVA
java -m jdk.compiler/com.sun.tools.javac.Main -source 17 -target 17 -nowarn -d "$d" "$d/RotaryTest.java"
java -cp "$d" RotaryTest
