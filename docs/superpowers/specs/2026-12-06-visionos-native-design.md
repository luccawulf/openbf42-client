# Native Apple Vision Pro app — design

Agreed in chat on 2026-12-06: surround mode with head tracking like BFVR, an ultrawide mode, 3D in
both, gamepad; "Gun follows head to start, I just have a gamepad at the moment, no VR controllers";
approach 1 (draw the world once per eye) chosen.

## Intent

The user plays OpenBF42 on an Apple Vision Pro today as the iPad app in iPad mode: a flat window.
They want a native Vision Pro build where the battlefield surrounds them and turning the head looks
around, as the BFVR mod does for PC headsets
([JayBiggsGMG/BFVR-Battlefield-1942-VR-Mod](https://github.com/JayBiggsGMG/BFVR-Battlefield-1942-VR-Mod),
MIT). A second mode shows the game on a very wide screen with real depth. Both are played with a
gamepad (Xbox or PlayStation pad). Relaxed work in progress: phases land one at a time, each tested
on the headset.

## Goals

1. **Surround mode.** Full immersion. The game is drawn once per eye with the headset's per-eye
   view and projection, so it has true depth and fills the field of view. Head rotation and position
   move the view with no added delay.
2. **Gun follows head** (on foot). Where you look is where the soldier aims: head yaw and pitch
   drive the soldier's look. The right stick turns the body (adds yaw), so a seated player can turn
   around. Stick-aim ("decoupled") is a later setting, not in the first version.
3. **Ultrawide mode.** A wide flat screen floating about 3 m ahead, about 32:9, drawn in stereo with
   an off-axis projection per eye so the game has depth "through" the screen. The head does not move
   the game camera here; the gamepad aims exactly as on the iPad. A depth-strength setting scales
   the eye separation (0 = flat).
4. **Gamepad** in both modes with the existing iOS pad layout and rumble.
5. **Everything else carries over**: menus, singleplayer, online (CTF, Conquest), mods, weather,
   clouds, water, HD textures. The iPhone and iPad builds do not change.
6. **Credit BFVR** in the app's credits and the docs for any idea or code taken from it (MIT notice).

## Non-goals (first version)

- Tracked hand controllers (PS VR2 Sense) and hand tracking for aiming. The user has none.
- Single-pass stereo (vertex amplification). A later speed-up.
- Scope zoom in surround mode: the eyes' field of view is fixed by the headset. Zoom keys do
  nothing in surround mode at first; a picture-in-picture scope is a later idea.
- Curved ultrawide screen (flat first), a window that shares space with other apps.

## Anti-goals

- Anything that changes the iPhone/iPad builds' behaviour or frame rate.
- Head movement lagging behind the picture (sickness). Every eye's view must use the head pose
  Apple predicts for that frame's presentation time.
- Putting EA artwork into the public app, as before.

## Constraints

- **Frame rate**: aim for 90 fps on the Vision Pro (the user's iPhone target is 60+, dips OK; for a
  headset, dropped frames are worse, so lighter settings are preferable to stutter). Weather, cloud
  and reflection settings may need a Vision Pro profile like the iPad Pro 10.5's.
- **Build**: no Xcode project. The app is built by `ios/Makefile` on GitHub's macOS runner with clang.
  The visionOS build is a second Makefile target with the `xros` SDK
  (`-target arm64-apple-xros<min>`), its own Info.plist (UIDeviceFamily 7) and its own IPA artifact.
  Apple's immersive rendering (Compositor Services) is only reachable from a SwiftUI
  `ImmersiveSpace` with a `CompositorLayer`, so the visionOS app needs a small Swift entry file
  compiled with `swiftc` and linked with the Objective-C++ engine.
- **Headset**: the user's Vision Pro runs visionOS 27.2.1. The minimum target is visionOS 26.0
  (covers it; builder may raise it if an API needs 27).
- **Install**: by sideloading (Feather, or Apparition, which supports Vision Pro and free Apple IDs).
  Not confirmed yet; phase 0 proves it.
- **Game files** are never in the repo or IPA; the in-app importer stays the only way in.
- Downloaded repos (BFVR) are read, never run.

## Approaches considered

1. **Draw the world once per eye** (chosen). Drive the existing Metal renderer from Compositor
   Services' frame loop. Per-frame work that does not depend on the eye (simulation, shadow maps,
   cloud field, water reflection, particles update) runs once; the main scene, sky, water and
   transparent passes run twice, once into each eye's texture. Ultrawide mode uses the same loop and
   draws the game into the screen's rectangle. Reuses the whole renderer; costs the main pass twice.
2. **Single-pass stereo** (both eyes in one pass with vertex amplification): faster, but every
   shader pipeline changes before anything shows. Kept as a later optimisation on top of 1.
3. **Flat visionOS window for ultrawide**: cheap, but no depth. Dropped, since the user wants 3D.
4. **RealityKit renderer**: a new renderer. Dropped.

## Design

### Phase 0: install test (throwaway)
A minimal native visionOS app built on CI: SwiftUI app with one `ImmersiveSpace` + `CompositorLayer`,
a Metal frame loop that clears each eye to a colour and draws a cube 2 m ahead, posed with
`WorldTrackingProvider.queryDeviceAnchor`. The user installs it with Feather, else Apparition, and
reports whether the cube stays put as they move their head. Proves the toolchain, signing and
install before any real work. Separate bundle id `org.openbf42.visiontest`.

### Phase 1: the app runs natively, flat
The full app built for `xros`, running in a normal visionOS window like the iPad app does now, with
every feature. This settles the port (APIs missing on visionOS, gyro, haptics, the importer, memory
limit entitlement) before any 3D.

### Phase 2: surround mode
- The renderer gets an entry point "render one frame for these views": a list of (colour texture
  slice, depth texture slice, view matrix, projection, viewport) plus the frame's head transform,
  instead of an `MTKView`. The `MTKView` path calls it with one view, so iOS behaviour is unchanged.
- Compositor Services gives the per-eye textures, tangents/projections and view transforms; the
  device anchor at the frame's predicted presentation time gives the head. Each eye's view =
  game camera × head × eye offset.
- Game camera: on foot, the soldier's look yaw/pitch = body yaw (right stick) + head yaw, head pitch.
  Head roll and position only move the rendered eyes. In vehicles, the head is a free look inside
  the vehicle and the vehicle is driven exactly as on the iPad.
- **First person only around you** (user's choice, 2026-12-06): surround mode uses the first-person
  views of infantry and vehicles (cockpit, turret, seat). Any camera the player does not control
  (vehicle chase camera, infantry third person, death camera, spectating, spawn and map screens,
  movies) is shown on a fixed screen panel in front of the player, in stereo, until the game is
  back in a first-person view.
- HUD, menus, radio and chat are drawn into an offscreen texture and shown on a flat panel
  about 2 m ahead: the menu panel is fixed in the world when it opens; the in-game HUD panel follows
  the head with a short lag (BFVR's approach). Crosshair: drawn in the world at the aim point.
- Foveation off at first (simpler render passes); turn it on in a later phase if frame time needs it.
- A mode switch in the game's video settings and on a pad shortcut: Surround / Ultrawide.

### Phase 3: ultrawide mode
Same frame loop. The game camera is the flat game's camera; each eye gets an off-axis projection
through the screen rectangle (positioned in the room at mode start, recentre on a pad shortcut).
Outside the screen: black. Settings: screen size, distance, depth strength.

### Phase 4: comfort and speed
Measured on the headset: Vision Pro graphics profile, foveation, optional snap turning and a
vignette while turning, then single-pass stereo if still short of 90 fps.

## Calls I made (correct any)
- Same game, new Makefile target and IPA; nothing forks.
- Body turning on the right stick is smooth (like the flat game); snap turning is phase 4.
- Vehicles: head = free look, controls unchanged; third-person cameras go on a panel (user's pick).
- If phase 0 cannot be installed by Feather or Apparition, the project pauses; the user has no paid
  developer account, and the iPad-mode app keeps working meanwhile.
- The native app keeps the bundle id `org.openbf42.iostest`, so installing it over the iPad-mode app
  may keep the imported game files (to be confirmed in phase 1; if it doesn't, the user re-imports).
- Scope zoom off in surround mode for now.

- **App structure** (after review): a normal window plus an immersive space. The app opens in its
  window (importer, setup, everything that needs the system keyboard or file picker). Starting a
  game, or the mode switch, opens the immersive space; the game's own menus (drawn by the renderer)
  then show on the menu panel and are driven by the gamepad. Typing (player name, chat) happens in the
  window: the space closes while typing, or the text field is reached by leaving immersion.
- **Ultrawide follows the eyes** (after review): each frame uses the predicted head pose for the two
  eye positions, so leaning gives a window effect; the game camera itself stays put. Same frame
  loop as surround.
- **Ultrawide field of view** (after review): by default the screen's size and distance are set so
  it fills the game's normal horizontal field of view, so the view is as wide as on the iPad and the
  depth looks right. The size setting changes both together. Scope zoom narrows the game camera as
  usual (depth is not geometrically exact while zoomed; acceptable).
- Some passes the doc lists as once-per-frame are view-dependent in the code (temporal
  reprojection keeps last frame's view; water reflections are traced per view): those run per eye.

## Left to the builder
Exact Swift/Objective-C++ bridging, how the renderer's passes split into per-frame and per-eye work,
panel sizes, recentring details, the depth-strength range, which settings join the Vision Pro graphics
profile.

## Testing
Unit tests for the pure maths (eye view composition, gun-follows-head angles, off-axis projection,
mode settings) in the existing single-file test style. Each phase ends with one headset test by the user.
