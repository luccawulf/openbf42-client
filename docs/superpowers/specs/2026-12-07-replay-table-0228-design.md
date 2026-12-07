# Replay Table 0.22.8: fixes from the first headset test of 0.22.7, and what 0.22.7 left out

The user tested 0.22.7 on the Vision Pro and asked for five fixes, plus everything the 0.22.7 notes listed
as not done. Short design; the work is split by files so three builders and the integrator can work at once.

## What the user asked for

1. **Team circles.** The grey, red or blue ring under every model goes. Empty vehicles and stationary
   weapons show no circle at all; a player's team colour moves into their name tag, as a dot beside the name.
2. **Dark vehicles and square propellers.** Vehicles and stationary weapons are as dark as the buildings
   were in 0.22.6. Planes' spinning propellers show as an opaque square instead of a see-through disc.
3. **Effects.** Some effects look square; some never show.
4. **Wheels** wobble about in any direction instead of rolling.
5. **Ground** looks very low resolution in some replays, in the first-person window too.
6. **What 0.22.7 didn't do:** trees sway (at least in the first-person window), shots hit soldiers,
   grenades bounce, a server recording's shell paths are used, turrets and wheels move in the first-person
   window, soldiers' skins pinch less at the joints, and soldiers never hold a pose while a clip loads.

## Approaches (decided here, the user asked for the work, not a choice)

- **Lighting the models.** (a) Turn up the room lighting on a PhysicallyBasedMaterial: not the game's look,
  and the room still decides. (b) **The game's StandardMesh lighting as an unlit shader-graph material**
  (texture × clamp(ambient + diffuse·N·L) from the level's own sun, ambient and diffuse colours), as 0.22.7
  did for buildings with their lightmaps. Chosen: (b), the same way the buildings were fixed. The sun is
  given in room coordinates and follows the table as it turns.
- **Ground detail.** (a) A bigger colour atlas only: sharper from above, still blurry up close. (b) **The
  game's own way: colour map × its detail texture tiled across the ground × 2**, with the colour map kept at
  the tiles' native resolution. Chosen: (b); it is what the game draws and fixes the first-person window too.
- **Tree sway.** (a) One entity per tree, moved on the CPU: thousands of entities on a forest map.
  (b) **Sway in the material's vertex stage**, each tree vertex carrying its tree's base and sway weight,
  fading out 40 m from the camera as the game does. Chosen: (b), cheap per frame.
- **Clips.** Decode every clip the recording can need while the map loads, instead of two a frame.

## Who does what

| Part | Files | Items |
|---|---|---|
| Models | replay_models.*, vision_replay_models.swift, a new mesh material | 2, 4, skins, clips |
| Effects | replay_effects.*, vision_replay_effects.swift, replay_effects_math.hpp | 3, shots, grenades, shells |
| Ground, trees, eyes | replay_bridge.*, vision_replay_material.swift, vision_replay_eyes.swift, terrain and statics in vision_replay.swift | 5, trees, first-person parts |
| Integrator | markers and name tags in vision_replay.swift, Makefile, CI | 1, wiring, review, IPA |

## Constraints

- Nothing from the game files goes in the repo or the IPA: everything is read on the headset.
- The headset keeps its frame rate: heavy work happens while the map loads.
- Every new shader-graph material has a fallback, so a refused material never leaves the map dark or bare.
- Credits as before: Skandia's BattleView replays; BFVR (MIT) for anything taken from it.

## Added after the first message

7. **Soldiers on foot:** the run animation never showed, and nothing to do with weapons played (aiming,
   firing, reloading, throwing). The models builder traces each recorded state to the clips it picks, as the
   engine's networked soldiers do, fixes the misses, and logs once per model what each state resolves to.
