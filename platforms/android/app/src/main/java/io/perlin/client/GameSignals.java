package io.perlin.client;

import android.app.GameManager;
import android.app.GameState;
import android.content.Context;
import android.os.Build;
import android.os.PowerManager;
import android.util.Log;

// One instance per SDL activity. The UI thread owns lifecycle changes and
// the SDL thread supplies scene transitions. Never retain an Activity statically.
final class GameSignals {
    private boolean resumed;
    private int phase = 1; // 0 menu, 1 loading, 2 local, 3 online, 4 replay
    private int sent = -1;
    private int mode;

    synchronized void resume(Context context) {
        resumed = true;
        sent = -1;
        mode = 0;
        if (Build.VERSION.SDK_INT >= 31) {
            try {
                mode = Api31.mode(context);
            } catch (RuntimeException failure) {
                Log.w("Perlin", "Game mode unavailable", failure);
            }
        }
        Log.i("Perlin", "Android game mode " + mode);
        publish(context);
    }

    synchronized void pause(Context context) {
        resumed = false;
        publish(context);
    }

    synchronized boolean batteryMode() {
        return mode == 3; // GameManager.GAME_MODE_BATTERY
    }

    private void publish(Context context) {
        int next = resumed ? phase : 0;
        if (Build.VERSION.SDK_INT < 33 || sent == next) return;
        sent = -1;
        try {
            if (Api33.send(context, next)) {
                sent = next;
                Log.i("Perlin", "Android game phase " + next);
            }
        } catch (RuntimeException failure) {
            Log.w("Perlin", "Game state unavailable", failure);
        }
    }

    // Called on scene changes and at low frequency for power telemetry.
    synchronized int[] update(Context context, int next) {
        phase = next;
        publish(context);
        int thermal = -1;
        boolean saver = false;
        try {
            PowerManager power = context.getSystemService(PowerManager.class);
            if (power != null) {
                saver = power.isPowerSaveMode();
                if (Build.VERSION.SDK_INT >= 29) thermal = power.getCurrentThermalStatus();
            }
        } catch (RuntimeException ignored) {
            // Optional telemetry must never interrupt the game.
        }
        return new int[]{Build.VERSION.SDK_INT, mode, resumed && sent == phase ? 1 : 0,
                         saver ? 1 : 0, thermal};
    }

    private static final class Api31 {
        static int mode(Context context) {
            GameManager games = context.getSystemService(GameManager.class);
            return games == null ? 0 : games.getGameMode();
        }
    }

    private static final class Api33 {
        static boolean send(Context context, int phase) {
            GameManager games = context.getSystemService(GameManager.class);
            if (games == null) return false;
            int state = GameState.MODE_NONE;
            if (phase == 2 || phase == 4) state = GameState.MODE_GAMEPLAY_INTERRUPTIBLE;
            if (phase == 3) state = GameState.MODE_GAMEPLAY_UNINTERRUPTIBLE;
            games.setGameState(new GameState(phase == 1, state));
            return true;
        }
    }
}
