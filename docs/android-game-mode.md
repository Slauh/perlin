# Android game mode in Perlin 99

The package remains io.perlin.client. The application declares the game category and legacy game flag in its manifest. The same code runs on store installs and sideloads. No additional permissions are required. Samsung controls its own Gaming Hub classification.

GameSignals reads GameManager on resume on Android 12 and newer. Android 13 and newer also receive GameState transitions for initial loading, loading and asset screens, menus, pause, local gameplay, live multiplayer and replays. Backgrounding clears the active state. The JNI bridge checks for changes in the client loop and polls power telemetry every two seconds. Unchanged states are suppressed.

Battery game mode temporarily caps real frames at 60 FPS, retains lower caps, requests the closest available same-resolution mode to 60 Hz and suspends frame generation. Other modes retain the existing fastest same-resolution refresh request and user settings. No options are rewritten. The app does not opt out of manufacturer interventions. The OS can override display preferences.

## Device checks

Install with the same signing identity to preserve app data. Open Perlin, join a world, pause, background the app and resume. Inspect logcat while testing.

```sh
adb logcat -s Perlin:I
```

Look for Android game mode on resume and Android game phase on changes. Phase values and plugin calls are in [the SDK guide](https://github.com/theperlinproject/perlin-api/blob/main/docs/REVISION19.md). Test Battery mode and return to Standard via the device game dashboard if available. Verify the configured limit is unchanged. On Samsung, check Game Booster separately. If recognition is missing and Good Lock is available, use Game Booster+ and Change Game Category for Perlin.

[Android GameManager](https://developer.android.com/reference/android/app/GameManager) · [GameState](https://developer.android.com/reference/android/app/GameState)
