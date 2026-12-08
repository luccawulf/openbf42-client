# Replay Table 0.22.9: fixes from the headset test of 0.22.8, camera views, and Quit to the app's menu

The user tested 0.22.8 on the Vision Pro ("it was good") and asked for five things. This is a short design: the
work is split by files so three builders and the integrator can work at the same time. Version 0.22.9, build 46.

## What the user asked for

1. **Trees that should sway don't.**
2. **Flags** are sized better but don't show the game's flag texture or its waving.
3. **First person as on Skandia's site:** more detail, the camera a bit lower, and the player's weapon shown.
4. **Camera views** after selecting a player, starting with a rear chase camera like the game's.
5. **In-game Quit → OK doesn't quit.** It should return to the app's own main menu (the launcher with Play,
   Replays…), so the user can go and watch replays.

## What was found

- **Trees (done in 9c47dca).** RealityKit keeps uv2..uv7 as four floats (the SDK's `UV2`..`UV7` geomprops
  are `vector4`, read by `ND_texcoord_vector4` in the geometry modifier). 0.22.8 wrote the sway as pairs and
  read it with `ND_texcoord_vector2`, so every move came out as zero. The sway now rides in uv2 (move, rate)
  and uv3 (origin, phase), and the leaf card's corner in uv4. The node list comes from the Xcode 26.6
  ShaderGraph library (`realitykit_defs.mtlx`, `apple_defs.mtlx`), dumped by the `vision-sdk-headers`
  workflow on branch `vr-sdk-dump`.
- **The eye is about 1 m too high.** A soldier's recorded position is his body's origin, about 1 m above his
  feet (`replay_models.mm`: the soldier's positions are relative to the soldier object). The window added
  another 1.55 m to it. The game's eye heights from the feet are 1.65 / 1.12 / 0.30 m standing, crouching and
  prone (`player.cpp` setPoseCameraPos). Skandia's viewer uses the same values, as origin + 0.65 / 0.12 / −0.70
  along the body's up.
- **The game's flag** (Battle of the Bulge `Conquest/ControlPointTemplates.con`, `Objects/Items/Flag`):
  - The pole is the ControlPoint's own geometry (`flagbase_m1`, a StandardMesh).
  - `addTemplate AnimatedFlag` sits at (0, 8.2, 0). It's an AnimatedBundle with `animations/flag.ske`, in
    state `FlagBlow`.
  - Team meshes come from `setTeamGeometry 1 flagge_m1` / `setTeamGeometry 2 flagus_m1`, per level and mod.
    They're AnimatedMeshes skinned by `animations/flag.skn`.
  - Pole and flags share the texture `texture/flags_o`; the nation is chosen by swapping the mesh.
  - The flags are two-sided and lit (materialDiffuse 0.784).
  - `FlagBlow` (`AnimationStatesMisc.con`) plays `FlagBlow.baf` at rate 0.8, looping (1.25 s a loop), from a
    random start. After 4–7 s it plays an idle, `FlagIdle1` or `FlagIdle2`, once, then returns.
  - A neutral point (team 0) shows the pole only, with no cloth. The flag never rises or lowers; it just
    swaps.
  - Code: `conquest_flag.cpp` (ConquestFlagModel::selectTeam, updateVisual), `vehicle_model.cpp:1118-1154`,
    `animation_state.cpp`. `replay_models.mm:539` already calls VehicleModels::load, which fills
    `controlPoints`. The desktop viewer matches a level's points by position (`viewer.mm:5806`).
- **The game's chase camera** (vehicles only; BF1942 has none on foot):
  - `vehicle_seat.cpp:221-237`, mode 12: distance d = root bounding radius × 1.2.
  - Target offset = −forward·d + up·0.3·d − velocity·0.6, eased by 1 − exp(−2·dt).
  - Eye = the vehicle's Camera node in the world + offset, kept ≥ terrain + 1 m. It looks at the Camera node
    with world up.
  - Front chase (mode 13) negates forward and velocity.
  - Fly-by (`:238-257`) parks the eye at (forward·1.2R + v·0.3)·3.2 ahead and holds it until the vehicle has
    passed (the game holds 480 s at most).
  - Each vehicle's Camera child (e.g. `WillyCamera` at −0.38/0.95/−1.25) is also its first-person seat view.
- **Skandia's first person** (`tools/bf1942-models/viewer/replay-camera.js`, `replay-viewmodel.js`,
  `arms-rig.js`; three.js; read only):
  - **Eye:** as above. Look = the body's turn, plus the recorded torso twist × 3 for yaw and the recorded aim
    pitch × 2.5, in the body's own frame. Within ±0.25 s of the player's own recorded shot, the view aims
    along the shot, unless it is more than 30° yaw or 20° pitch off.
  - **Lens:** FOV 57.3° vertical, near 0.2 m on foot and 0.1 m in a seat. The zoom bit (0x20) eases the FOV
    toward the weapon's zoom FOV.
  - **The weapon:** the game's first-person arms (in the nation's sleeves) with the weapon, placed from the
    camera by `center1pHands` (vanilla −0.12, −1.56, 0.1) plus the weapon's hip or zoom position. It is drawn
    with the 1p FOV (`set1pFov`, vanilla 0.47) over the world.
  - **Animation:** the recorded upper-body state picks idle, walk, run, crouch, prone, crawl, reload,
    deploy or bolt; recorded shots play the fire clip.
  - **Hidden** when swimming, on a ladder, under a parachute, or for a scoped rifle while zoomed.
  - **In vehicles:** the seat's Camera node, with the vehicle's cockpit interior.
  - **No special detail settings.** The detail comes from being close: nearer LODs, full trees, the arms
    and cockpit.
  - **Camera modes:** orbit (soldier 6 m, looking 1.2 m above the feet; a vehicle 2.4 × radius, clamped to
    8–400 m; starts 0.35 rad up, behind), first person, free, and auto.

## Approaches (decided here; the user asked for the work, not a choice)

- **Flags.**
  - (a) A textured box: no wave.
  - (b) **The game's own flag:** pole + nation mesh + `flags_o`, skinned to `flag.ske` and posed by the
    game's `FlagBlow` animation, GPU-skinned like the soldiers (their joint API exists). The CPU re-skin
    (`ConquestFlagModel::updateVisual` plus a LowLevelMesh update) is the fallback if the joints don't fit.
  - Chosen: (b).
- **Where the views live.** The table is seen from the wearer's own head, so the camera views go in the
  first-person window, which becomes a camera window with a view picker. Chosen.
- **The weapon in first person.**
  - (a) The third-person weapon floating in front of the eye.
  - (b) **The game's first-person arms and weapon with its 1p animations, driven by the recording.**
  - Chosen: (b), as Skandia's site does, with (a) only as the fallback for a weapon that has no 1p rig.
- **Quit.**
  - (a) Tear the engine down and start it fresh on the next Play: the console is set up once per process
    and would point at the old view.
  - (b) **Leave the round by the game's own path** (`returnToFrontAfterRound`, which already runs at
    every round's end on iOS), then park the game behind the launcher. Play brings it back.
  - Chosen: (b).

## The design

### 1. Trees (done)
See above. On the table, trees still sway only near the followed player when zoomed in far enough to see it
(a metre of the map ≥ 2 mm), as the game sways only within 40 m of its camera.

### 2. Flags (builder "flags")
- Each Conquest control point shows the game's pole, with the owning team's flag mesh at (0, 8.2, 0), at
  true size. Neutral shows the pole only.
- The model comes from the control point template whose position matches the recorded flag. If nothing
  matches, use the level's first ControlPoint template.
- Texture: `flags_o` from the user's own files, HD when the Look tab says so.
- Lighting: the models' material (ReplayMeshLighting, as vehicles) and two-sided.
- Waving: `FlagBlow` at the game's rate with a random start, the idles every 4–7 s, all in real time. It
  keeps waving while the replay is paused, as wind does.
- A team change swaps the mesh at once, as the game does.
- CTF keeps its own flags.
- The first-person window mirrors flags the way it mirrors soldiers (their joints copied each frame).
- Falls back to 0.22.8's pole and cloth if the files lack the flag.

### 3. First person (builder "eyes")
- **Eye:** origin + 0.65 / 0.12 / −0.70 m along the body's up, for standing / crouching / prone. Stance
  comes from the recorded lower state (its `anim` name), eased over about 0.2 s.
- **Look:** the body's yaw + twist × 3 and pitch × 2.5, plus the shot snap, as above. Credit Skandia's
  replay viewer for these factors.
- **Lens:** 57.3° vertical; near 0.2 m on foot, 0.1 m in a seat. The zoom bit eases toward the weapon's
  zoom FOV when known.
- **In a vehicle:** the eye is at the seat's Camera node (exposed from VehicleModels; the vehicle's own
  Camera child when the seat's isn't known). The driver's view shows the cockpit alternative where the model
  has one.
- **Detail:**
  - The picture is drawn at the window's real size in pixels, capped at 2560×1440 (the game's own cap on
    the headset), at up to 60 frames a second while playing.
  - The far plane is max(the level's view distance, fogEnd) × 1.05.
  - The level's own sky, if the engine's sky can be drawn as a dome. Otherwise keep the sky colour.
  - The nearest LOD of every building and model (check the table already uses LOD 0).
- **Views:** a picker in the window: First person · Chase · Orbit · Fly-by. The choice is remembered.
  - **Chase:** the game's mode 12 above. For a soldier, use the same maths with d = 3.6 m, looking at his
    eye.
  - **Orbit:** Skandia's orbit. Drag on the picture to turn and tilt it, pinch to zoom; it starts behind. A
    soldier is 6 m away, looking 1.2 m above his feet; a vehicle 2.4 × its radius (8–400 m). Pitch −0.25 to
    1.52 rad, at least 0.6 m above ground or water.
  - **Fly-by:** the game's fly-by for vehicles. On foot it uses a point 8 m ahead and to the side, renewed
    when the soldier has passed 20 m beyond it.
  - In every view but first person, the followed player's own model shows.
- Velocity comes from consecutive recorded positions.

### 4. The weapon (builder "viewmodel")
- A module that builds the game's first-person rig for a soldier template and held item: the arms and the
  weapon, from the game's 1p meshes, skeleton and clips. It places the rig under the eye as the game's own
  first-person render does (soldier_model.hpp first-person root, handheld_model.cpp, the template's
  center1pHands and hip/zoom position, set1pFov). The FOV difference is made up by scaling the rig across the
  view by tan(world FOV/2) / tan(1p FOV/2), so it looks as it does in the game.
- Clips: the recorded upper state and shots, as above. It is hidden by the cases above, and in any view but
  first person on foot.
- API, for the eyes integration, done by the integrator after both land:
  `ReplayViewModel.shared`, with `prepare(models:replay:) async`, `root: Entity` (parent it under the camera),
  `update(pid: Int32, t: Double, now: Double, worldFov: Float, visible: Bool)` and `reset()`.

### 5. Quit (integrator)
On iOS and visionOS, `Exit/Exit` (`client_front_menu.inc:1041`) no longer calls `[NSApp terminate:]`. On the
next main-queue turn:
- leave the round if one is running (`returnToFrontAfterRound`);
- close the Exit dialog;
- pause the display link and silence the sound;
- close the surround;
- hide the game view and show the setup screen.

A "parked" flag keeps activation, pointer lock and keys from waking it. Play un-parks it: the game view
shows again, the link and sound resume, and the game's Home page opens. The Mac keeps quitting.

### Also
Models stand on their recorded origin: the 0.1 m lift was for 0.22.8's ring, now gone.

## Global constraints
- Only the user's own game files, read on the device. No game files, CD keys or certificates in the repo or
  the IPA. No EA artwork in a public app.
- Skandia's clone is read only. Credit Skandia's replay viewer for the first-person factors, and BFVR (MIT)
  for anything taken from it.
- Commits as luccawulf <285139540+luccawulf@users.noreply.github.com>, ending
  "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>".
- Version 0.22.9, build 46. No merge into ios-clouds; the iOS-port session does that.
