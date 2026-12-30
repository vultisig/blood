#!/bin/sh
# Exercise BloodView's actual key routing on JDK 17 without an emulator.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
view=$here/../java/org/bloodlang/ui/BloodView.java
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat > "$d/Navigation.java" <<'JAVA'
record KeyEvent(int getKeyCode, int getAction, int getRepeatCount, boolean isShiftPressed, int options) {
    static final int FLAG_SOFT_KEYBOARD = 2, KEYCODE_FORWARD_DEL = 112;
    KeyEvent(int code, int action, int repeat, boolean shift) { this(code, action, repeat, shift, 0); }
    int getFlags() { return options & FLAG_SOFT_KEYBOARD; }
    static final int ACTION_DOWN = 0, ACTION_UP = 1, KEYCODE_HOME = 3, KEYCODE_BACK = 4,
        KEYCODE_DPAD_UP = 19, KEYCODE_DPAD_DOWN = 20, KEYCODE_DPAD_LEFT = 21,
        KEYCODE_DPAD_RIGHT = 22, KEYCODE_DPAD_CENTER = 23, KEYCODE_V = 50, KEYCODE_TAB = 61,
        KEYCODE_SPACE = 62, KEYCODE_ENTER = 66, KEYCODE_DEL = 67, KEYCODE_PAGE_UP = 92,
        KEYCODE_PAGE_DOWN = 93, KEYCODE_BUTTON_A = 96, KEYCODE_ESCAPE = 111,
        KEYCODE_MOVE_HOME = 122, KEYCODE_MOVE_END = 123, KEYCODE_NUMPAD_ENTER = 160,
        KEYCODE_PASTE = 279, KEYCODE_F10 = 140, META_SHIFT_ON = 1;
    boolean hasModifiers(int mask) { return mask == META_SHIFT_ON && isShiftPressed && (options & ~7) == 0; }
    KeyEvent(KeyEvent e) { this(e.getKeyCode, e.getAction, e.getRepeatCount, e.isShiftPressed); }
    boolean isCanceled() { return (options & 4) != 0; }
    boolean isCtrlPressed() { return (options & 8) != 0; }
    boolean isAltPressed() { return (options & 16) != 0; }
    boolean isMetaPressed() { return (options & 32) != 0; }
    int getUnicodeChar() { return 0; }
    long getEventTime() { return 9; }
}
class Parent {
    public boolean dispatchKeyEvent(KeyEvent e) { return false; }
}
class Navigation extends Parent {
    final java.util.Deque<KeyEvent> pendingKeys = new java.util.ArrayDeque<>();
    boolean changingFocus, backDown, focused;
    String composing = "";
    int typing, backMode, kind, modifiers, wire, code, sent;
    final Navigation editor = this;
    boolean hasFocus() { return focused; }
    boolean forwardsArrows() { return true; }
    void back(int which) { throw new AssertionError(); }
    void navigate(int mods, long time) { throw new AssertionError(); }
    void paste() { throw new AssertionError(); }
    void commit(String text, boolean done) { throw new AssertionError(); }
    void send(int k, int mods, int a, int b, long time, byte[] bytes) {
        assert time == 9000000L && bytes == null;
        kind = k; modifiers = mods; wire = a; code = b; sent++;
    }
JAVA
sed -n '/^    @Override public boolean dispatchKeyEvent(KeyEvent e) {/,/^    }$/p' "$view" >> "$d/Navigation.java"
cat >> "$d/Navigation.java" <<'JAVA'
    void check(int keyCode, int expected) {
        focused = false;
        int before = sent;
        assert dispatchKeyEvent(new KeyEvent(keyCode, 0, 0, false));
        assert kind == 7 && wire == expected && code == keyCode && modifiers == 0;
        assert dispatchKeyEvent(new KeyEvent(keyCode, 0, 1, true));
        assert kind == 7 && wire == expected && code == keyCode && modifiers == 18;
        assert dispatchKeyEvent(new KeyEvent(keyCode, 1, 0, false));
        assert kind == 18 && wire == expected && code == keyCode && modifiers == 0;
        focused = true;
        assert !dispatchKeyEvent(new KeyEvent(keyCode, 0, 0, false));
        assert !dispatchKeyEvent(new KeyEvent(keyCode, 1, 0, false));
        assert sent == before + 3;
    }
    void contextMenu() {
        int f10 = KeyEvent.KEYCODE_F10, before = sent;
        KeyEvent press = new KeyEvent(f10, 0, 0, true);
        focused = false;
        for (int mode : new int[] {1, 2}) {
            typing = mode;
            assert !dispatchKeyEvent(press);
        }
        typing = 0;
        focused = true;
        assert !dispatchKeyEvent(press);
        focused = false;
        composing = "abc";
        assert !dispatchKeyEvent(press);
        composing = "";
        changingFocus = true;
        assert !dispatchKeyEvent(press) && pendingKeys.isEmpty();
        changingFocus = false;
        for (int option : new int[] {2, 4, 8, 16, 32, 64})
            assert !dispatchKeyEvent(new KeyEvent(f10, 0, 0, true, option));
        assert !dispatchKeyEvent(new KeyEvent(f10, 0, 0, false));
        assert !dispatchKeyEvent(new KeyEvent(f10, 2, 0, true));
        assert sent == before;
        assert dispatchKeyEvent(press);
        assert kind == 7 && wire == 63245 && code == f10 && modifiers == 2;
        assert dispatchKeyEvent(new KeyEvent(f10, 0, 1, true));
        assert sent == before + 1;
        assert dispatchKeyEvent(new KeyEvent(f10, 1, 0, true));
        assert kind == 18 && wire == 63245 && code == f10 && modifiers == 2;
        assert sent == before + 2;
    }
    void forwardDelete() {
        int del = KeyEvent.KEYCODE_FORWARD_DEL, before = sent;
        KeyEvent press = new KeyEvent(del, 0, 0, false);
        focused = false;
        for (int mode : new int[] {0, 2}) {
            typing = mode;
            assert !dispatchKeyEvent(press);
        }
        typing = 1;
        focused = true;
        assert !dispatchKeyEvent(press);
        focused = false;
        composing = "abc";
        assert !dispatchKeyEvent(press);
        composing = "";
        for (int option : new int[] {2, 4, 8, 16, 32})
            assert !dispatchKeyEvent(new KeyEvent(del, 0, 0, false, option));
        assert !dispatchKeyEvent(new KeyEvent(del, 0, 0, true));
        assert !dispatchKeyEvent(new KeyEvent(del, 2, 0, false));
        assert sent == before;
        assert dispatchKeyEvent(press);
        assert kind == 7 && wire == 63272 && code == del && modifiers == 0;
        assert dispatchKeyEvent(new KeyEvent(del, 0, 1, false));
        assert kind == 7 && wire == 63272 && code == del && modifiers == 16;
        assert dispatchKeyEvent(new KeyEvent(del, 1, 0, false));
        assert kind == 18 && wire == 63272 && code == del && modifiers == 0;
        assert sent == before + 3;
    }
    public static void main(String[] args) {
        Navigation v = new Navigation();
        assert !v.dispatchKeyEvent(new KeyEvent(KeyEvent.KEYCODE_HOME, 0, 0, false));
        assert !v.dispatchKeyEvent(new KeyEvent(KeyEvent.KEYCODE_HOME, 1, 0, false));
        assert v.sent == 0;
        v.check(KeyEvent.KEYCODE_MOVE_HOME, 63273);
        v.check(KeyEvent.KEYCODE_MOVE_END, 63275);
        v.check(KeyEvent.KEYCODE_PAGE_UP, 63276);
        v.check(KeyEvent.KEYCODE_PAGE_DOWN, 63277);
        v.typing = 1;
        v.check(KeyEvent.KEYCODE_DEL, 127);
        v.forwardDelete();
        v.contextMenu();
        System.out.println("BloodView navigation, Shift+F10, forward Delete, editor focus and system Home: ok");
    }
}
JAVA
java -m jdk.compiler/com.sun.tools.javac.Main -d "$d" "$d/Navigation.java"
java -ea -cp "$d" Navigation
