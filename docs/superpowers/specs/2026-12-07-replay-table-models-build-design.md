# Replay Table 0.22.6: real models, HD textures, lightmaps, Look settings

2026-12-07. Build 2 and part of build 3 of `2026-12-07-replay-table-models-design.md` (approved),
plus the user's requests after testing 0.22.5 on the headset.

## The user's words (0.22.5 test)

Effects, smoke and following look good; radio glow and stats are readable. They want: every
player's stats (not only the top players); soldiers and vehicles on the map; the HD textures they
installed and the upgraded water built into OpenBF42; settings to keep the original look or use the
upgraded visuals, like OpenBF42's graphics settings; lightmaps; and the map to move only when they
pinch and drag (it moved when a hand was near it).

## Done before this doc (in the branch)

- Every player on the scoreboard, in a scrolling list per team.
- The map and markers accept look-and-pinch only (`InputTargetComponent(allowedInputTypes: .indirect)`),
  so a hand near the table no longer moves it; a drag needs 8 points of movement to start.
- Water after the app's Enhanced water: glossy, the level's deep colour, the Enhanced water's own
  64-wave tile (`bf::waterWaveTile`) as a drifting normal map; the Original water kept beside it.
- A **Look** tab (Scoreboard | Battle log | Look): Textures Original/HD, Water Original/Enhanced,
  Effects On/Off, starting from the game's `iosTextureSet` and `iosWater`; changing textures rebuilds
  the map and carries on at the same moment.

## Design

### Which model a marker shows

The reader learns each player's kit from `pickupKit` (`pid`, the kit object's net id → its `o`
template, e.g. `GB_Assault`). It lists the models a recording needs as keys:
`vehicle:<template>` for every object ever used as a vehicle and `soldier:<template>:<kit>` for each
soldier template and kit seen together. Each marker carries the index of its key (−1 none).

### Building the models (bridge, `ios/replay_models.mm`)

From the level, on the headset, once per recording, for every key:
- **Vehicles:** `VehicleModels::load(assets, prefix, modeDir, ConquestCatalog{}, true)`; the template's
  `spawnTemplates` entry (the recording's mode directory, then `conquest`). Nodes parent-first; only
  the highest level of detail, no destroyed, distance or cockpit alternatives; each node's mesh placed
  by `node.model` with `meshScale`. Moving parts are left at rest (turning them from `jn`/`j` is later).
- **Soldiers:** `SoldierVisualDefinition::load`, the skeleton posed with the game's standing clips
  (`Lb_Stand`, `Ub_StandAim`), skinned on the CPU (`SkinnedMesh`), normals recomputed; the kit's parts
  (`SoldierKitVisualModel`) and its primary weapon (`HandheldModel` on `Bip01 R Hand`).
- Each model becomes batches per texture in the table's handedness, with the object's origin at 0,
  by the same `addStaticPart` the buildings use. Textures shared across models, with cut-out masks.

### Drawing (Swift)

A "Players and vehicles: Dots | Models" switch in the Look tab (Models by default). Each key gets one
prototype entity; markers clone it and take the marker's pose. Everything is at true scale (the
user: "all of this stuff needs to be scaled properly"): models 1:1, effects at the game's own sizes,
flags a 10 m pole; zooming or following brings them close. Dots remain for keys without a model.
Team colour stays as a thin ring under a model so sides read at a glance.

### Effects: the game's own, from the round's mod

The user: "use the exact effects from the game and if it's a replay from a mod, the exact effects from
that mod". The bridge reads the mod's own effect templates (the engine's particle import) and, for
each event, the effect the game would play: the projectile's detonation effect, the weapon's firing
effect, the vehicle's destruction and damage effects. Each emitter becomes a RealityKit emitter with
the game's sprite texture and its own sizes, lifetimes, speeds, gravity, colours and fades. RealityKit
draws particles its own way, so the look is the game's effect, not its renderer pixel for pixel.

### HD textures

`openbf42ReplayLoadMap` takes the replay's texture choice, sets `bf::setTextureArchiveChoice` with
`Documents/HD Textures` while it mounts, and restores the game's choice afterwards, so the game is
untouched. Texture size stays capped (512 for buildings, models alike).

### Lightmaps

The level's object lightmaps (the game's "49 layers for 49 buildings") are packed into one atlas; each
building's lightmap coordinates become a second texture-coordinate set (`uv1`) pointing into its tile,
and buildings without a lightmap point at a white tile. The statics are built as `LowLevelMesh` with
`uv1`, and the atlas is the material's ambient-occlusion map (which RealityKit reads through the
secondary coordinates); in the room's image-based light this darkens surfaces as the lightmap does.
A **Lightmaps On/Off** switch in the Look tab, starting from the game's `iosLightmaps`.

## Not in this build

Turrets and wheels turning, soldier animation beyond standing, sounds, the inside mode.

## Testing

Reader tests for kits per player and the model keys; the merger's tests cover the model batches;
CI compiles the bridge and Swift; headset check: tanks, planes, jeeps, ships and soldiers with weapons
on the map, HD textures on buildings when chosen, darker building interiors and shadows with
lightmaps, the Look switches.

## Order (decided 2026-12-07)

The game's own effects need a public reader on the engine's particle data (`ParticleEffects` keeps its
definitions private), effect events that name their source (the projectile's `endEffect` or the
material manager's collision effect, the weapon's `barrelEffect` and children per muzzle, the vehicle's
`addArmorEffect` stages by absolute hit points via `originalArmorEffectStage`), and a translation of each
emitter (lifetime, intensity, speeds per axis, gravity −9.82×modifier, drag, size and size curve, colour
and alpha curves, frames grid, additive or alpha blend) into `ParticleEmitterComponent`. That is 0.22.7,
straight after this build; 0.22.6 keeps the stand-in effects at true scale.
