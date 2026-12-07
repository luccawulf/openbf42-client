# Replay Table 0.22.7: the game's effects, projectiles, true lighting and more

2026-12-07. The user tested 0.22.6 ("everything seemed to work fine") and asked, then went to sleep
asking for as much as possible to be built for a morning test. Their list, in their words, condensed:

1. Recordings button and the one next to it cut off: open the window wider.
2. Some jeeps and soldiers showed, a lot of vehicles were missing completely.
3. Lightmaps made objects darker (they started too dark), almost black; not how the game looks.
4. CTF: show where the flags are (the game's CTF flag icons), and the flag icon next to the carrier's name.
5. A label saying whether a recording is a client or a server recording.
6. Animations for soldiers, vehicles, trees.
7. A Fog toggle that shows the map's fog as in game, off by default.
8. Projectiles on the map (a plane dropping a bomb on a player).
9. A first-person view of the selected player in a second window, beside the table.
10. When following, zoom in until about 10 ft from the player.
11. (Earlier) the game's own effects, the mod's own for mod rounds, at true scale.

Approval: the user asked to research, decide the best way and build; decisions below are the builder's.

## Done first (8e21fff)

Items 1, 5 and 10: the panel is 880 points wide; each recording is labelled "Player recording" or
"Server recording" (the listing's `source`); following can zoom to life size (Zoom −/+ and
"10 ft away", about 3 m from the player at the table's centre).

## Lighting and fog (items 3, 7)

The game draws a lit building as texture × 2 × palette colour of its lightmap shade, with no sun term
(viewer.mm lightmapFragment/bakedLight); unlit statics as texture × vertex light; terrain as colour map
× light × detail × 2; fog linear from start to end in eye depth with the map's colour (init.con).
RealityKit's lit material added the room's dim light and the ambient-occlusion slot only darkens, so
everything went dark. Instead: a ShaderGraphMaterial made at run time from USDA text (unlit; texture
(uv0) × lightmap colour (uv1) × LightScale; cut-outs by opacity threshold; fog mixed in from a centre
point with the map's start, end and colour, scaled to table metres; FogAmount 0 or 1). The atlas keeps
the palette colours at half as the game stores them (tile 0 plain light = 128), uploaded as colour, and
LightScale 2^2.2 matches the game's gamma-space doubling. If the material fails to load on the headset,
the buildings fall back to an unlit texture (brighter than 0.22.6) and the log says why. The fog's centre
is the followed player, else the table's centre: the map fades as a soldier there would see it. Fog off
by default (Look tab).

## The game's effects and projectiles (items 8, 11)

Export, per effect name, each emitter's parameters (a new `ParticleEffects::describe`), and map them
onto ParticleEmitterComponent (rates, lifetimes, sizes and size curves, speeds and spread, gravity
−9.82×modifier, drag as damping, colour and alpha start/end, frame grids, additive or alpha blend,
the mod's own sprite textures). Which effect plays, as the engine decides: a weapon's barrel effect and
children at each muzzle for each `f`; a projectile's flight simulated from the shot with the weapon's own
projectile (velocity, vehicle's speed added, gravity modifier, drag, lifetime) in the engine's 1/30 s
point-physics steps until the terrain ray hits (`originalPointProjectileTerrainRay`), then the material
manager's collision effect, or its end effect at time-out; networked grenades and the server recorder's
shells keep their recorded paths; vehicles' armor stages (`addArmorEffect`, absolute hit points,
`originalArmorEffectStage`) for smoke, fire and the death explosion. Projectiles in flight are drawn with
their own meshes where they have them (bombs, shells, rockets), tracers as the game scales them.

## First-person window (item 9)

RealityRenderer renders a clone of the table's world (shared meshes and materials) from the selected
player's eye into a DrawableQueue texture shown on a plane in a second window, at 30 Hz. The eye: on foot,
the soldier's camera height (setPoseCameraPos, defaults 1.65 m) and first-person field of view; in a
vehicle, the seat's camera node and vehiclefov. A "First person" toggle, enabled while following.

## Capture the Flag (item 4)

A recording knows each CTF flag as a networked object named after its nation (GermanFlag,
BrittishFlag...): `o`/`s` while it stands or lies somewhere, `d` while a player carries it. Client
(bf42plus) files keep the game's flag-holder event 0x1E as `{"e":"raw","type":30,"raw":"<taken><pid>"}`;
server files drop it, so the score events (kind 1 took, 0 captured, 2 returned) and the carrier's death
carry the story there. `src/replay_ctf.hpp` follows each flag (home, carried, dropped, home again after its
time-out) and writes the took/dropped/returned/captured lines into the battle log in place of "captured a
flag". The table shows the game's own map flag icon (the team soldier's `setMinimapIcon`, flag_<nation>,
read from the user's game files through SpawnMapProfile; nothing bundled) over each flag at a readable
size. Retail BF1942 draws no icon beside a carrier's name tag; it pulses the tag towards light yellow
(255,255,127). The table does both: the pulse, and the icon the game's HUD shows its own carrier
(`setTeamFlagIcon`, Icon_flag_<nation>) beside the name, as the user asked.

## Missing vehicles and their moving parts (items 2, 6)

The reader drew only objects someone entered, keyed single-seat vehicles as soldiers, and the models
knew only the mode's spawners. Now it tells a vehicle from a soldier by all the evidence a recording has
(soldier animation records, being entered or crewed, moving parts, a driver leaving his body, the
template, kits) and draws parked vehicles nobody used; every vehicle template the round names gets a
model (VehicleModels::load with extra template names). Models are split into their moving groups: turrets
and guns turn as the server recorder's `j` part rotations say, wheels roll with the speed, propellers turn
with the engine's revs (`g`) and show the game's level for them.

## Soldiers' animations (item 6)

GPU skinning: each soldier model is one skinned RealityKit mesh (MeshResource skeleton + joint
influences); every frame the bridge runs the engine's networked-soldier path
(RemoteActorWorld143::updateThirdPersonSoldier): the recorded `st` lower/upper states through the
recording's `anim` name table onto the engine's state machines, its clips, then the body aim from the
recorded pitch and twist. Kit items ride their bones; the held item (recorded) shows in the right hand.
Without `st` (client files): idle, walk or run, backwards and strafing, by speed relative to heading.
Death clips only when a state says so.

## Trees (item 6, deferred)

The game sways a tree only within about 40 m of the camera (tree_sway.hpp: lodDistance 40, faded), so
seen from above the table they stand still, as in the game. The first-person window is the one place
sway would show; it is left for a later build.
