# Battle Royale (last one alive)

Asked for by the user on 2026-12-17, with the BF1942 mod PUBF as the reference. Chosen: everyone for
himself, against bots first, against real players later.

## Why and what

A match like PUBG's inside the original games' maps: everybody parachutes in with one life, finds weapons and
vehicles, is pushed together by a shrinking circle, and the last one alive wins. PUBF showed the idea works in
this game, but it is made of tricks in the object files (a parked object losing health as the clock, two teams
with tickets), and none of its maps get through a bot match in OpenBF42. So the mode is part of the engine and needs
no mod: it runs on the player's own maps that have co-op data, because bots need those maps' navigation.

**Not now:** online play, new maps, attachments, squads (the code allows them). (Armour and an inventory came in 0.28.0.)
**Never:** PUBG's name, catchphrases, art or sounds.

## Approaches

1. Make PUBF run. Needs the engine to accept its broken parts, and stays two teams with tickets.
2. Two teams, last one standing. Quick, but that is PUBF again.
3. **Everyone for himself, native (chosen).** The original AI knows each bot's *side* and treats every other side
   as the enemy. DICE made the number of sides a setting and stored two. Storing more gives every player a side of
   his own, with the original seeing, hearing and aiming untouched. The *team* (1 or 2) stays what it was for
   uniforms and level data.

## Online later: what that asks of the code now

- `src/royale.hpp` holds the whole match: phase, circle, who is alive, loot, placing. It knows nothing of drawing,
  sound, menus or the local player, takes a seed and 30 steps a second, and gives the same match for the same seed
  and events. One machine (the host) runs it.
- What everyone else needs is one small plain struct, `RoyaleView` (phase, the two circles, time left, alive count,
  own place, the winner). The screen draws from that struct only, so it cannot tell whether it came from the
  match on the same device or over a network.
- Players are numbered; the human is not a special case in the rules.
- BF1942's own network protocol cannot carry this, so online needs our own host and messages. That is its own design.

## The match

| Stage | What happens |
|---|---|
| Drop | Everyone starts under a parachute, spread over the map, with a knife and pistol. |
| Loot | Kits lie in and near houses and at the level's own spawn places. Taking one swaps yours, as in the original. The level's vehicles stand where they always do. |
| Circle | Waits, then shrinks, in seven stages. The next circle lies inside the last one and is shown on the map. Being outside costs health, more each stage. |
| Weather | If weather is set to Changing, it builds with the stages: clear at the drop, storm at the end. |
| End | One life each. Dead players watch. When one player is left the round ends and shows your place. |

Sizes follow the map: the first circle holds the playable area. A match lasts about 12 minutes on a 2 km map and
8 on a 1 km one.

Bots: seeing, aiming, cover and driving are the original's. New is only where they go: to loot while they have just
a pistol, then to a place in the next circle, earlier the further away they are.

## Checks

Headless bot matches on every co-op map: bots of one team fight each other, the number alive only falls, exactly one
is left or the circle has closed, the same seed gives the same match, and an ordinary co-op match is bit for bit what
it was. Then the user plays it.

## After the first tests (0.25.1 and 0.26.0)

- **Plane.** Everybody starts aboard one of the game's own aircraft (AC-47, C-47 or B-17) that crosses the map in a straight line, 450 m over the ground. Aboard nobody is in the world: `RoyaleFlight` in `RoyaleView` is all anyone needs to show it. Who jumps comes in at his own spawn point and is put under the plane; the fall, the glide and the parachute are the original's.
- **First stage.** After the flight two to four minutes for loot, with no circle on the map and no wall. Then the seven circles.
- **Loot** lies only in rooms that can be reached on foot, by stairs or by ladder (`royale_rooms`), 1.25 weapons a player.
- **Bots** jump when they are abreast of the weapon they want, keep out of each other's way while everybody loots, and hunt once the circles begin.
- **0.27.0.** Everybody jumps with a knife and nothing else. The level's vehicles are its cars only, with a car where an armoured vehicle would stand. Eight circles and a last closing in place, after PUBG's published table: each stage shorter and deadlier, the wall itself slower. The wall is 420 m high and seen from everywhere.

## The inventory (0.28.0)

The user asked for "an actual inventory system like the actual PUBG game has". Two ways were open: a mod with its own
kits, or single things in the engine. A mod can only swap whole kits, as the original does; so it is the engine.

- **Rules alone** in `royale_pack.hpp`: two guns, a pistol, one kind of thing to throw, rounds by four kinds, bandages,
  first aid kits, a vest and a helmet (two grades each). What is better is taken, what gives way is put back. No world,
  no screen; tested by itself.
- **In the world** (`royale_host_things.cpp`): every weapon of the level's kits lies about as the game's own model of it
  from afar, supplies as models the games have (ammunition box, medic's bag, helmets, a canvas bag as the vest). They are
  kits of nothing in the world's eyes, so drawing and lifetime are the game's. Each soldier's kit is built from his pack
  whenever that changes (`equipSoldierPack`), through the game's own way of handing out a kit, so bots notice.
- **Rounds** are loose and shared by all guns of a kind; the magazines behind the one in the gun only show them, and
  reloading tops up (`carryRounds`). Guns made for another key get a twin for keys 3 and 5; bots keep the game's own keys.
- **Armour** takes a share off bullets, knives and blasts only (30 % or 45 %, helmets for the head's material), and wears
  out. Falls, the sea and the zone go past it.
- **Requests** (`RoyaleAsk`) are part of the recorded input, so replays hold them and one day the network can carry them.
  `RoyaleMine` is all the screen needs, as with `RoyaleView`.
- Walking over supplies picks them up if they are of use; weapons only on request. What one has put down oneself stays.
- Left out: weight, attachments, splitting by number, dragging.
