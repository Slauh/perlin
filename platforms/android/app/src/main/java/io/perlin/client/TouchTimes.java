package io.perlin.client;

import android.os.Build;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;

// Tells the game where the fingers were and when. SDL passes on only the last place of each event.
final class TouchTimes {
    private final int[] corner = new int[2];
    private boolean available = true;

    private static native void moved(int pointer, float x, float y, long nanoseconds);

    void pass(MotionEvent event, View surface) {
        if (!available || event.getActionMasked() != MotionEvent.ACTION_MOVE)
            return;
        float width = surface.getWidth() - 1, height = surface.getHeight() - 1;
        if (width < 1 || height < 1)
            return;
        surface.getLocationInWindow(corner);
        int history = event.getHistorySize(), pointers = event.getPointerCount();
        try {
            for (int sample = 0; sample <= history; ++sample) {
                boolean last = sample == history;
                long time = last ? timeOf(event) : timeOf(event, sample);
                for (int i = 0; i < pointers; ++i) {
                    int tool = event.getToolType(i);
                    if (tool != MotionEvent.TOOL_TYPE_FINGER && tool != MotionEvent.TOOL_TYPE_UNKNOWN)
                        continue;
                    float x = last ? event.getX(i) : event.getHistoricalX(i, sample);
                    float y = last ? event.getY(i) : event.getHistoricalY(i, sample);
                    moved(event.getPointerId(i), (x - corner[0]) / width, (y - corner[1]) / height, time);
                }
            }
        } catch (UnsatisfiedLinkError e) {
            available = false;
            Log.w("Perlin", "touches come without their times", e);
        }
    }

    private static long timeOf(MotionEvent event) {
        return Build.VERSION.SDK_INT >= 34 ? event.getEventTimeNanos() : event.getEventTime() * 1_000_000L;
    }

    private static long timeOf(MotionEvent event, int sample) {
        return Build.VERSION.SDK_INT >= 34 ? event.getHistoricalEventTimeNanos(sample)
                : event.getHistoricalEventTime(sample) * 1_000_000L;
    }
}
