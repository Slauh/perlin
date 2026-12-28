package io.perlin.client;

import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import org.libsdl.app.SDLActivity;

final class CapturedMouse {
    private static final int BUTTONS = MotionEvent.BUTTON_PRIMARY | MotionEvent.BUTTON_SECONDARY
            | MotionEvent.BUTTON_TERTIARY | MotionEvent.BUTTON_BACK | MotionEvent.BUTTON_FORWARD;
    private static final int SIDE_BUTTONS = MotionEvent.BUTTON_BACK | MotionEvent.BUTTON_FORWARD;
    private int buttons;
    // Side buttons held according to motion events and to key events. Android sends both for one
    // click on most devices, and only one of them on others, so a button is held while either says so.
    private int motionSide, keySide;

    // SDL compares the full mask with its previous state and handles one change per call.
    // Android can report both DOWN/UP and BUTTON_PRESS/RELEASE for the same click.
    private void updateButtons(int state) {
        int changed = buttons ^ (state & BUTTONS);
        while (changed != 0) {
            int bit = Integer.lowestOneBit(changed);
            buttons ^= bit;
            changed ^= bit;
            int action = (buttons & bit) != 0 ? MotionEvent.ACTION_DOWN : MotionEvent.ACTION_UP;
            SDLActivity.onNativeMouse(buttons, action, 0, 0, true);
        }
    }

    private void updateSideButtons() {
        updateButtons((buttons & ~SIDE_BUTTONS) | motionSide | keySide);
    }

    void release() {
        motionSide = keySide = 0;
        updateButtons(0);
    }

    void releaseSideButtons() {
        motionSide = keySide = 0;
        updateSideButtons();
    }

    private static int buttonState(MotionEvent event) {
        int state = event.getButtonState();
        // The specific button transition can arrive before the full mask catches up.
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_BUTTON_PRESS:
                return state | (event.getActionButton() & SIDE_BUTTONS);
            case MotionEvent.ACTION_BUTTON_RELEASE:
                return state & ~(event.getActionButton() & SIDE_BUTTONS);
            default:
                return state;
        }
    }

    // A captured mouse has SOURCE_MOUSE_RELATIVE, which SDL does not recognise as a mouse. It would
    // turn the back button into the Back key and open the pause menu.
    boolean forwardKey(KeyEvent event) {
        if ((event.getFlags() & KeyEvent.FLAG_FALLBACK) != 0
                || !(event.isFromSource(InputDevice.SOURCE_MOUSE)
                || event.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE)))
            return false;
        int bit;
        switch (event.getKeyCode()) {
            case KeyEvent.KEYCODE_BACK:
                bit = MotionEvent.BUTTON_BACK;
                break;
            case KeyEvent.KEYCODE_FORWARD:
                bit = MotionEvent.BUTTON_FORWARD;
                break;
            default:
                return false;
        }
        if (event.getAction() == KeyEvent.ACTION_DOWN)
            keySide |= bit;
        else
            keySide &= ~bit;
        updateSideButtons();
        return true;
    }

    // Without capture SDL handles the pointer and the main buttons but drops side button clicks.
    void observe(MotionEvent event) {
        if (event.getToolType(0) != MotionEvent.TOOL_TYPE_MOUSE)
            return;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_CANCEL:
                release();
                break;
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_UP:
                motionSide = event.getButtonState() & SIDE_BUTTONS;
                updateSideButtons();
                // SDL sends these itself. Remember them so a side button click does not release them.
                buttons = (buttons & SIDE_BUTTONS) | (event.getButtonState() & BUTTONS & ~SIDE_BUTTONS);
                break;
            case MotionEvent.ACTION_BUTTON_PRESS:
            case MotionEvent.ACTION_BUTTON_RELEASE:
                motionSide = buttonState(event) & SIDE_BUTTONS;
                updateSideButtons();
                break;
            default:
                break;
        }
    }

    boolean forward(MotionEvent event) {
        int action = event.getActionMasked();
        boolean relative = event.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE);
        if (!relative && event.getToolType(0) != MotionEvent.TOOL_TYPE_MOUSE)
            return false;

        switch (action) {
            case MotionEvent.ACTION_CANCEL:
                release();
                return true;
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_BUTTON_PRESS:
            case MotionEvent.ACTION_BUTTON_RELEASE:
                int state = buttonState(event);
                motionSide = state & SIDE_BUTTONS;
                updateButtons(state | keySide);
                return true;
            case MotionEvent.ACTION_MOVE:
            case MotionEvent.ACTION_HOVER_MOVE:
                break;
            default:
                return false;
        }

        // Android batches movement. Each historical sample is a delta, not a position.
        float dx = 0, dy = 0;
        for (int i = 0; i < event.getHistorySize(); ++i) {
            dx += relative ? event.getHistoricalX(i)
                           : event.getHistoricalAxisValue(MotionEvent.AXIS_RELATIVE_X, i);
            dy += relative ? event.getHistoricalY(i)
                           : event.getHistoricalAxisValue(MotionEvent.AXIS_RELATIVE_Y, i);
        }
        dx += relative ? event.getX() : event.getAxisValue(MotionEvent.AXIS_RELATIVE_X);
        dy += relative ? event.getY() : event.getAxisValue(MotionEvent.AXIS_RELATIVE_Y);
        if (dx != 0 || dy != 0)
            SDLActivity.onNativeMouse(event.getButtonState(), action, dx, dy, true);
        return true;
    }
}
