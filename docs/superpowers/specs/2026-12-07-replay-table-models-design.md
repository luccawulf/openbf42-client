# Replay Table, part 2: a real battlefield on the table

2026-12-07. Follows `2026-12-07-vision-replay-design.md`. Branch `vision-replay`, on top of
`ios-clouds`.

## Intent

The first slice works on the headset (0.22.2): the map lies in the room and players are dots.
The user wants it to look and feel like the battle: the map stays level and can be moved, turned
and resized; buildings, flags, vehicles, soldiers with their weapons, and sounds; views from each
side; and a mode where you stand inside the battlefield with its sky.

## Goals, in three builds (one headset test after each)

1. **Handling and the battlefield (next build).**
   - The map is always level. One-hand pinch and drag moves it anywhere in the room; a two-hand
     twist turns it like a turntable (around the vertical axis only); a two-hand pinch makes it
     bigger or smaller. Tilting is gone, and so is tap-to-centre (moving the table replaces it).
   - Four buttons, North, East, South and West, turn the map so that side faces the wearer (the
     side toward where the map first appeared); Recenter puts it back in front at its first size.
   - Buildings, bridges, walls and trees: the level's static objects with their textures.
   - Flags: a pole and a cloth in the owner's colour, with the control point's name above it.
   - Water: the level's water texture on the water sheet.
2. **Vehicles and soldiers.** Real vehicle models, with turrets and guns turned where the recording
   has them (`jn`/`j`, server recordings). Soldiers with their kit and weapon, in a standing pose
   at first. Player names (added in build 1) gain kills and deaths so far (from `score` events).
   Tapping a player highlights them and shows a panel with their name, team, vehicle and stats;
   the map then grows and slides so that player stays in the middle of the table as they move
   (zoom and follow, the user's choice), until another tap or Recenter lets go.
3. **Sounds, the inside mode and the app's enhanced visuals.** HD Remaster textures when the user has
   them (the same archives the game mounts); a moving, rippled water surface closer to the game's
   (its Metal water shader cannot run in RealityKit on visionOS).
   **Sounds and the inside mode.** Engine, gunfire and explosion sounds placed where they happen.
   A full mode at real size inside the battlefield with the level's sky, with a view from each side.

## Non-goals (for now)

Soldier animation (walking, crouching, lying) beyond a standing pose; the game's own shaders, clouds,
weather and water effects; destroyed-building states; Battlefield Vietnam.

## Anti-goals

No game files or anything made from them in the repo or the app: every model, texture and sound is
read from the game data the user imported, on the headset. Nothing is downloaded but the recordings.

## Approaches considered

- **A. The user's game files, drawn by RealityKit (chosen by the user).** The engine already reads
  every model, texture and sound; the bridge hands them to RealityKit. One renderer for both modes,
  Apple's gestures, works for every installed mod, nothing from anyone's server. RealityKit's
  lighting, not the game's shaders.
- **B. Skandia's converted models from play.bfstats.io.** Fastest to look like his viewer, but needs a
  glTF loader, his server, only the mods he converted, and his OK for EA-derived models.
- **C. The OpenBF42 Metal engine drawing the table and the inside view.** The exact game look, but the
  engine would have to play replays, gestures would be hand-built, and it rests on the per-eye path
  not yet working on the headset. Kept for a later "jump into the battle".

## Design of build 1

### Statics (C++ bridge)

`openbf42ReplayLoadMap` also loads `Scene::load(assets, terrain.prefix, &terrain)` and merges every
non-moving instance's mesh parts into one buffer per texture (as the game's own renderer does), in BF
world metres: position = instance matrix × vertex, normal likewise. Each batch carries its texture
path, whether it is alpha-tested and its threshold, and whether it is two-sided. Textures are decoded
with the engine's DDS reader at most 512 pixels a side. New C calls hand Swift the batch count, each
batch's vertices (position, normal, uv), indices and texture RGBA.

### Coordinates

As the terrain: BF x → x, BF z → −z, y up, heights above the lowest terrain point. Flipping z mirrors
the mesh, so each triangle's index order is reversed to keep its front face outward; normals flip z.

### Drawing (Swift)

One `ModelEntity` per batch under the map's world entity. Buildings use a lit material
(`PhysicallyBasedMaterial`, base colour texture, roughness 1), so the room's light falls on them;
alpha-tested batches (trees, fences) use its opacity threshold; two-sided batches set
`faceCulling = .none`. The terrain stays unlit (its colour map already holds the light).

### Handling (Swift)

The table's root holds a yaw and a scale; its position is free in the room. Gestures target the map:
`DragGesture` (one hand) moves the root by the hand's movement in the scene's coordinates;
`RotateGesture3D(constrainedToAxis: .y)` adds to the yaw; `MagnifyGesture` scales the root between
0.3× and 8×. Side buttons animate the yaw to 0°, 90°, 180° or 270°.

### Flags

A thin pole 70 m tall and a 40 × 26 m cloth panel at its top in the owner's colour (neutral white),
and the control point's name as a small SwiftUI label (a RealityView attachment) above each pole.

## Testing

- Reader tests stay green. The bridge's batch building is pure C++ over `Scene` and is tested with a
  small hand-made mesh: two instances of one mesh merge into one batch, z is flipped, winding is
  reversed, alpha and two-sided flags carry over.
- CI builds iOS and visionOS. Headset test: buildings sit on the terrain where the game puts them,
  textures right way round, trees cut out, handling as described, side buttons, flag names.

## Left to the builder

Exact texture size limits, label styling, animation timing of the side buttons, how statics with an
unknown texture are coloured, and memory limits (log the statics' triangle and texture totals).
