package android.view;

// Only the KeyEvent fields consumed by CapturedMouse.
public final class KeyEvent {
    public static final int ACTION_DOWN = 0, ACTION_UP = 1, FLAG_FALLBACK = 0x400;
    public static final int KEYCODE_BACK = 4, KEYCODE_FORWARD = 125;
    public int action, code, source, flags;

    public KeyEvent(int action, int code, int source) {
        this.action = action;
        this.code = code;
        this.source = source;
    }

    public int getAction() { return action; }
    public int getKeyCode() { return code; }
    public int getFlags() { return flags; }
    public boolean isFromSource(int mask) { return (source & mask) == mask; }
}
