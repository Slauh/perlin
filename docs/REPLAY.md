# Perlin replays

* **Record**: pause menu -> *Start Replay* / *Stop Replay* (side by side; the inactive one is locked). Recording can start mid-game: the world, entities and players are reconstructed from a state cache. Files go to `<data dir>/replays/*.perlinreplay` (a zip: `metadata.json`, `chunk_N.bin`, optional `thumbnail.png`, `editor.json`). Drop a `.perlinreplay` on the window to import it.
* **Play**: title screen -> *Replays*. The replay opens to be watched and plays at once. See *Watching* below.
* **Films** (*Edit*): shots with moving cameras, playback speed (timelapse/slow motion), music, pictures, texts and the time of day. Stored in `editor.json` inside the replay; projects of older versions still open.
* **Export** (*Edit* -> *Export*): any resolution up to 16384, any frame rate (e.g. `23.976`, `30000/1001`, `144`), 1-4x supersampling, range (whole / in-out / custom), hide GUI, file name template, output folder, screenshot, queue. Video is encoded by FFmpeg libraries linked into Perlin. No separate executable is shipped or needed for normal video exports. Formats: MP4, MKV, WebM, MOV, AVI, MXF, TS, FLV, OGV, GIF, WebP, APNG and PNG/JPEG/BMP/TIFF/EXR/WebP sequences, plus *Custom* where any ffmpeg encoder/muxer/extension/extra arguments can be typed in. PNG sequences work without ffmpeg.

## Watching

The world fills the window. The controls lie at the bottom and go away after three seconds without the mouse; Esc, a click or any of the keys below brings them back.

- **Track**: click or drag to go somewhere else. The two green handles mark the clip; without a choice it is the whole replay. Kills and deaths of the recorded player show as skulls, other markers as small ticks.
- **View**: *Player* (through their eyes), *Behind* (from behind them), *Free* (WASD flies, hold the right mouse button to look around), and *Film* once the replay has cameras of its own.
- **Save clip** opens a small window: shape (16:9, 9:16, 1:1), 720p, 1080p or 4K, 30, 60 or 120 frames per second, game sound and HUD. It shows about how large the file gets and saves an MP4 of the view one is looking at. The other settings of an export are under *Edit* > *Export*.
- **Edit** opens the editor, for films with moving cameras, music and text.
- **Keys**: Space plays and pauses, J/L or the arrow keys move five seconds (with Shift one second), I and O set the start and end of the clip, 1/2/3 or C change the view, H shows the HUD, comma and period change the speed, M adds a marker, E opens the editor, Esc leaves.

While recording, Perlin sets a *Kill* marker when another player dies within five seconds of a hit by the recorded player, and a *Death* marker when the recorded player dies. Servers that never tell the client about a death leave no marker.

### On a phone

The controls are larger, keep out of rounded corners and answer to fingers. A tap on the world brings them back. *Free*, or a tap on the world in that view, brings the sticks of the game to fly; the pause button ends the flight. In the Studio a tap on the picture does the same. A finished video goes into the gallery (*Movies/Perlin* on Android, the photo library on iOS), and *Show* opens it.

## FFmpeg and platform encoders

Every release target uses the pinned FFmpeg 7.1.6 library-only SDK. No `ffmpeg`, `ffmpeg.exe`, `ffprobe`, or `ffplay` is built or packaged. The build cache is keyed by target ABI, SDK, compiler, runtime and configuration. End users do not compile FFmpeg. Use a clean installation directory when replacing a release that previously bundled an executable. Windows builds use the matching MSVC developer environment plus MSYS2 (`make`, `diffutils` and optionally NASM; set `PERLIN_MSYS2_ROOT` if needed); a prebuilt matching static SDK can be supplied through `FFMPEG_ROOT`. Visual Studio multi-configuration builds also prepare a separate Debug CRT SDK (`FFMPEG_ROOT_DEBUG` if supplied manually). Use a Release Ninja preset to build just one SDK.

The native CI jobs restore the most recent compatible FFmpeg SDK cache, independently of game source changes. A new SDK is saved only after its build and link preflight succeed. The builder serializes simultaneous requests for the same SDK and source download. Android's static FFmpeg archives are localized inside `libmain.so` to permit direct NEON transform relocations without exporting FFmpeg internals or disabling ARM SIMD. All Android ABIs undergo a shared-library link probe before the SDK can be cached.

Desktop Windows enables Media Foundation encoding; Apple uses VideoToolbox and Android uses MediaCodec where supported. Xbox uses a minimal WindowsStore software encoder build. The encoder list depends on the compiled SDK; not all codecs are available on every device. If an encoder cannot initialize, choose another supported encoder or format. PNG sequences and explicitly selected legacy AVI work without FFmpeg. The compact SDK does not include GPL or nonfree encoders.

The current multi-input media graph still uses an **optional** external FFmpeg installation on desktop (`<data dir>/ffmpeg/ffmpeg(.exe)` or PATH). Only exports with imported image, video or audio tracks use it; normal replay exports do not even probe for the external program when built-in FFmpeg is present. The Windows Advanced tab offers an explicit optional download. Imported media is not supported by the embedded encoder yet; exports report that limitation instead of dropping layers.

FFmpeg is LGPL 2.1 or later. When distributing statically linked Perlin releases, provide the corresponding FFmpeg source, its build configuration, license notices, and a practical way to relink Perlin against a modified FFmpeg (e.g. compatible relinkable objects or another LGPL-compliant method). See https://ffmpeg.org/legal.html. The SDK contains license and build-recipe notices; these alone are not a complete release compliance package.

## Sound in exported videos

An export records the game sound along with the picture (Export > Output > *Game sound*, on by default; `sound` in an export settings file). While it runs the sounds are mixed for the time of each video frame, so they stay in step however long a frame takes to draw, and nothing plays on the speakers. The volume settings of the game apply. MP4, MOV, MKV, TS and FLV carry AAC, WebM and OGV carry Opus, AVI carries PCM. GIF, WebP, APNG, MXF, image sequences and the legacy AVI stay silent. With imported media the external FFmpeg adds the game sound to the finished video. A recording holds the sounds the server sent; steps and other sounds that the recording client made up for its own player are not in it.

## Smooth rewinding, skins and server packs

- **Rewinding never rebuilds terrain.** While a replay plays, the world keeps a per-second undo log (up to 768 MB). Seeking backwards rolls the loaded chunks back to that second and keeps every chunk already meshed; chunks that only exist later in the replay are simply kept. Only if the undo log no longer reaches that far (very long replays) or the dimension changed does Perlin fall back to rebuilding the world from the nearest snapshot.
- **Seeking forwards** just applies the packets in between faster; there is no restart.
- **Recorded player**: drawn standing on the ground (recorded positions are eye height) with movement and rotation interpolated between samples, wearing the skin from their PlayerList entry (updated by skin-change packets).
- **Server resource packs** in use when recording are stored inside the `.perlinreplay` (`packs/` + `packs.json`, including the pack content key) and are mounted when the replay opens, so it looks the same on any computer. Replays recorded before this change have no stored packs.
- **Mouse**: stays free in the replay; hold the right button or press Tab to capture it, Esc/Tab to release.

## Export speed and progress

- Frames are captured without waiting: the renderer keeps drawing the next frame while finished frames are scaled and encoded on a separate thread (memory is capped, so a slow encoder just throttles the renderer).
- VSync is switched off while exporting, and only the first frame waits for the world to be fully drawn; later frames wait one step.
- The default x264/x265 preset is now `veryfast` (change it under Advanced > Encoder preset).
- While the video is written the window of the game stands still. A small window of its own shows the percentage, the speed and the time left, with a Cancel button; Esc cancels too. On Android and iOS the same shows over the game.
- Replay camera: WASD flies the free camera with smooth acceleration. Hold the right mouse button (or press Tab) to look with the mouse; then Space/Shift go up and down, arrow keys turn and scroll changes speed. The game HUD and HUD mods are hidden during replays unless *Hide HUD* is off. The crosshair belongs to the HUD and only shows in the view of the recorded player.

## Editing a film

*Edit* on the watch screen opens the editor. The back arrow and Esc save the project and lead back to the watch screen; *Watch* does the same and plays the film from its start. Esc first ends what is under way: looking around, a drag, an open list, the choice of a shot.

The picture shows the film, the free camera or the view of the player. The list to the left of the play button switches between them, hides the settings and shows the picture on the full screen (P; a click or Esc leads back). WASD flies at any time, and holding the right mouse button over the picture looks around. Playing shows the film again.

- **Shots**: *Add* > *Shot* makes a shot from the current view at the white line. A shot lasts until the next one begins. Click a shot to see it and its settings, drag its left edge to change where it begins. The pictures appear once a shot was on the screen.
- **Camera**: *Fly* moves from its view to the next shot, *Circle* goes around the player or a spot, *Follow* stays behind the player, *Still* does not move, *Player* looks through the eyes of the player. The keys 1 to 5 add them directly. *Look at* keeps a flying or still camera turned to the player. *Next* cuts to the next shot or glides over to it: a flying camera takes the whole shot for that, all others the last second.
- **Settings of a shot**: speed, zoom (1x is the usual view of the game), distance, height, turn and tilt are sliders. Hold Shift for small changes. *Use this view* gives the shot the view one has flown to; K does the same at the start of a shot and adds a new shot elsewhere.
- **Rows**: speed, music, text, daylight, videos and pictures take a row once they hold something. Drag them, or their edges. Parts of the speed and of the daylight begin where the one before ends.
- **Text** is drawn into the picture, in the editor and in every kind of video. Music, videos and pictures are added when the video is saved, need the optional external FFmpeg, and are copied into the `.media` folder next to the project. Keep that folder with the replay.
- **Settings** without a choice have four pages: *Film* (preview speed, the part to save, saving, game settings), *World* (HUD, players, mobs, names, weather, fog, daylight), *Music and files* and the list of *Keys*.
- **Time line**: the wheel zooms, Shift and the wheel or the middle mouse button move it, F shows all of it. Shift switches snapping off. Skulls are kills and deaths, small ticks are markers. I and O set the start and end of the video.
- **Undo** (Ctrl+Z) and **Redo** (Ctrl+Y) cover everything but markers. Ctrl+S saves.

The editor has a GUI scale of its own that leaves room for all parts, whatever the scale of the game is.

## Client-side actions (swings, mining, hotbar)

Besides the player's position, recordings now store the serverbound packets that show what the player *did*: arm swings (Animate), block actions inside PlayerAuthInput and PlayerAction (start / crack / continue / predict / stop / abort) and hotbar changes (MobEquipment). During playback they are decoded and acted out: the first-person hand swings, break cracks grow on the block being mined, hit particles and hit/break sounds play, a mined block disappears when the player broke it instead of when the server answered, and the selected hotbar slot follows the recording. Older replays only contain the position packets, so they show none of this. Seeking discards these events until the target time is reached.

Limits: mining speed is recomputed from the held item (haste, enchantments and effects are not known), and place/use animations rely on the recorded swing packets.

## Offscreen export

While exporting, the game is rendered into an offscreen target (the frame-generation target is reused) and that target is what gets captured. The window shows a copy of it with the progress panel drawn on top in its own last view, so the panel stays on screen the whole time and never appears in the video. Set `PERLIN_EXPORT_DIRECT=1` to go back to capturing the window directly (the panel then hides on captured frames).
