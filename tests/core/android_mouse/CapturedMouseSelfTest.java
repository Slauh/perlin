package io.perlin.client;

import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import org.libsdl.app.SDLActivity;

public final class CapturedMouseSelfTest {
    public static void main(String[] args) {
        CapturedMouse mouse = new CapturedMouse();
        MotionEvent e = new MotionEvent();
        if (!mouse.forward(e) || SDLActivity.calls != 1 || SDLActivity.dx != 5 ||
                SDLActivity.dy != -2 || SDLActivity.buttons != 1 || SDLActivity.action != MotionEvent.ACTION_MOVE)
            throw new AssertionError("captured drag must sum the relative samples exactly once");
        e.action = MotionEvent.ACTION_SCROLL;
        if (mouse.forward(e) || SDLActivity.calls != 1)
            throw new AssertionError("scroll belongs to SDL");
        e.action = MotionEvent.ACTION_HOVER_MOVE;
        e.source = 0x2002;
        e.xs = new float[]{1024};
        e.ys = new float[]{600};
        e.axisY = -3;
        if (!mouse.forward(e) || SDLActivity.calls != 2 || SDLActivity.dx != 0 ||
                SDLActivity.dy != -3 || SDLActivity.action != MotionEvent.ACTION_HOVER_MOVE)
            throw new AssertionError("absolute coordinates became camera movement");
        e.tool = 2;
        if (mouse.forward(e) || SDLActivity.calls != 2)
            throw new AssertionError("pen input belongs to SDL");
        e = new MotionEvent();
        e.action = MotionEvent.ACTION_DOWN;
        if (!mouse.forward(e) || SDLActivity.calls != 3 || SDLActivity.action != MotionEvent.ACTION_DOWN
                || SDLActivity.buttons != 1 || SDLActivity.dx != 0 || SDLActivity.dy != 0)
            throw new AssertionError("left click must start mining without moving the camera");
        e.action = MotionEvent.ACTION_BUTTON_PRESS;
        if (!mouse.forward(e) || SDLActivity.calls != 3)
            throw new AssertionError("duplicate press repeated the attack");
        e.buttons = 3;
        if (!mouse.forward(e) || SDLActivity.calls != 4 || SDLActivity.buttons != 3
                || SDLActivity.action != MotionEvent.ACTION_DOWN)
            throw new AssertionError("right click while mining was lost");
        e.buttons = 2;
        e.action = MotionEvent.ACTION_BUTTON_RELEASE;
        if (!mouse.forward(e) || SDLActivity.buttons != 2 || SDLActivity.action != MotionEvent.ACTION_UP)
            throw new AssertionError("releasing attack must preserve use");
        e.buttons = 0;
        e.action = MotionEvent.ACTION_UP;
        if (!mouse.forward(e) || SDLActivity.buttons != 0 || SDLActivity.calls != 6)
            throw new AssertionError("use remained held");
        e.action = MotionEvent.ACTION_BUTTON_PRESS;
        e.buttons = 2;
        mouse.forward(e);
        mouse.release();
        if (SDLActivity.calls != 8 || SDLActivity.buttons != 0 || SDLActivity.action != MotionEvent.ACTION_UP)
            throw new AssertionError("losing pointer capture must release use");
        e.buttons = 3;
        mouse.forward(e);
        e.action = MotionEvent.ACTION_CANCEL;
        if (!mouse.forward(e) || SDLActivity.calls != 12 || SDLActivity.buttons != 0)
            throw new AssertionError("cancel must release each held button");
        sideButtons();
        System.out.println("Android captured mouse checks passed");
    }

    private static void expect(int calls, int buttons, int action, String message) {
        if (SDLActivity.calls != calls || SDLActivity.buttons != buttons || SDLActivity.action != action
                || SDLActivity.dx != 0 || SDLActivity.dy != 0)
            throw new AssertionError(message);
        SDLActivity.calls = 0;
    }

    private static MotionEvent motion(int action, int buttons) {
        MotionEvent e = new MotionEvent();
        e.action = action;
        e.buttons = buttons;
        return e;
    }

    private static void sideButtons() {
        final int down = MotionEvent.ACTION_DOWN, up = MotionEvent.ACTION_UP;
        final int press = MotionEvent.ACTION_BUTTON_PRESS, lift = MotionEvent.ACTION_BUTTON_RELEASE;
        final int back = MotionEvent.BUTTON_BACK, forward = MotionEvent.BUTTON_FORWARD;
        final int left = MotionEvent.BUTTON_PRIMARY;
        CapturedMouse mouse = new CapturedMouse();
        SDLActivity.calls = 0;

        // Android sends the key around the motion event for the same click.
        for (int source : new int[]{InputDevice.SOURCE_MOUSE, InputDevice.SOURCE_MOUSE_RELATIVE}) {
            if (!mouse.forwardKey(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK, source)))
                throw new AssertionError("side button became the Back key");
            mouse.forward(motion(press, back));
            expect(1, back, down, "one side click must press once");
            mouse.forward(motion(lift, 0));
            mouse.forwardKey(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK, source));
            expect(1, 0, up, "one side click must release once");
        }

        // Some devices send only the key. Mining must continue through it.
        mouse.forward(motion(down, left));
        expect(1, left, down, "left press lost");
        mouse.forwardKey(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_FORWARD, InputDevice.SOURCE_MOUSE_RELATIVE));
        expect(1, left | forward, down, "key-only side press lost");
        mouse.forward(motion(up, 0));
        expect(1, forward, up, "left release must keep the side button held");
        mouse.release();
        expect(1, 0, up, "losing capture must release the side button");

        // In menus SDL sends the main buttons itself.
        mouse.observe(motion(down, left));
        expect(0, 0, up, "SDL already sends the left button in menus");
        mouse.observe(motion(press, left | forward));
        expect(1, left | forward, down, "side press in a menu lost");
        mouse.observe(motion(lift, left));
        expect(1, left, up, "side release in a menu lost");
        mouse.observe(motion(up, 0));
        mouse.observe(motion(press, back));
        expect(1, back, down, "side press after a menu click lost");
        mouse.releaseSideButtons();
        expect(1, 0, up, "losing focus must release the side button");

        for (int bit : new int[]{back, forward}) {
            MotionEvent event = motion(press, 0);
            event.actionButton = bit;
            mouse.observe(event);
            expect(1, bit, down, "binding a side button must work with a delayed mask");
            mouse.observe(motion(MotionEvent.ACTION_CANCEL, 0));
            expect(1, 0, up, "cancelling a menu click must release the side button");
            mouse.forward(motion(down, left));
            expect(1, left, down, "left press lost");
            event.buttons = left;
            mouse.forward(event);
            expect(1, left | bit, down, "side press while mining lost");
            event.action = lift;
            event.buttons = left | bit;
            mouse.forward(event);
            expect(1, left, up, "delayed side release interrupted mining");
            mouse.release();
            expect(1, 0, up, "left release lost");
        }

        KeyEvent fallback = new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK, InputDevice.SOURCE_MOUSE);
        fallback.flags = KeyEvent.FLAG_FALLBACK;
        if (mouse.forwardKey(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK, 0x101))
                || mouse.forwardKey(fallback) || SDLActivity.calls != 0)
            throw new AssertionError("the phone's Back key must stay a key");
        MotionEvent finger = motion(press, back);
        finger.tool = 1;
        mouse.observe(finger);
        if (SDLActivity.calls != 0)
            throw new AssertionError("touch became a mouse button");
    }
}
