# The rising sea, changing weather and snow (0.24.0)

The user asked for a water level that can change ("there could be weather events like a rainstorm that rises the
waves a bit and so the in game water level would then rise") and for more of ZaliaS's effects. Both were proposed
together and approved ("Build it all").

## The weather

- **Weather: Clear, Rain, Storm, Random, Changing, Snow** (saved 0 to 5, the last two new). Changing starts calm for
  one to two minutes, builds over four and a half, holds four to seven, eases off over three and a half, and comes
  round again after two to four (`weatherIntensity`): from the map's seed and the game's clock alone, so it stands
  still with the game. Clouds and wind come first, then the rain, then the lightning (`weatherLookAt`). On a map whose
  ground is painted snowy (`Terrain::winterGround`: the Bulge, Telemark, Hellendoorn, Eagle's Nest) it builds to a
  blizzard. Random's rain and storms change on about half the maps and are snow on a snowy one.
- The volumetric clouds are made for the weather's height and thinned until then by their clear share and fill.
- The ground is wet within a minute of rain and dries in three or so.
- **Snow** falls as soft flakes on the GPU, as the rain does, and lies on what faces up and never moves: the ground,
  roofs, walls' tops, trees (dusted). It fills the ground's hollows first, keeps the shade of what it lies on, lies
  deeper the longer it falls, stays in the cold and melts in rain. Not on vehicles or soldiers, not under the sea.
- **Roofs** (`shelter_map.hpp`): the tops of the buildings' collision shapes in a 384 m square round the player, 75 cm
  a cell, made again on another thread every 96 m. No rain, splashes, wet shine or snow under one, and the weather
  sounds duller there. Trees are no roof.
- **Rough air** for the player's plane in a cloud, and a little in a storm: its elevator and ailerons wander and take
  a bump every second or two (own games), and the view trembles.
- **Sounds**: light rain, rain close by, the wind's whistle and four more close strikes (CC0).

## The sea

- All the game's rules read the sea from one place, `Terrain::waterLevelAt`, so moving `Terrain::waterLevel` moves it
  for boats, swimmers, shots, effects and bots alike. Up to half a metre in rain, 1.5 m in a storm, 0.8 m in a
  blizzard, at about 50 cm a minute up and 40 down (`sea_state.hpp`).
- **Each map has its own limit** (`seaRiseLimit`): no dry flag, spawn point or land vehicle's place ends more than
  30 cm under. Of 50 maps with a sea 36 take the whole 1.5 m; Cedar Falls takes 34 cm, the Philippines and Iwo Jima 37,
  Lang Vei 48, Omaha 54, Irving 56. Aberdeen, Battleaxe, Gazala and Gothic Line have no sea.
- **A swell** of up to 50 cm each side (`sea_swell.inc`): two long waves, the same maths in the shader and for the
  boats, dying out in water under 4 m. A hull feels it by its size (`seaSwellShare`), so ships barely move and nothing
  slides off a carrier. A craft at rest wakes when the water under it has moved a centimetre.
- **Drawing**: the water's corners keep the colour, depth and distance to land they were made with; the shader works
  out the first two again for the new depth (`SeaRise`), and cells the sea can only reach when it has risen are made
  too and drawn once it does.
- **Only in games made on this device.** Online the server says where the water is: the level stays, and a lower swell
  is only drawn. Off with **Rising sea: Off**.
- **Recorded matches** replay the player's inputs, so they need the same water: a recording of a local match under any
  weather keeps its plan, its clock and where the sea stood (`demo::WeatherStart`, format version 5; the Mac client
  reads up to 4). A match without weather is recorded as before.

## ZaliaS's work

From WeatherSphere as published on 8 December 2026 (MIT or Apache 2.0). Its versions since 13 December are all rights
reserved, for Battlefield 1943 Reborn only: nothing here is from them.

## 0.24.1: after the first test on the iPad Pro 10.5

The log (0.24.0, Wake in a storm, 2224x1668): 10 ms a frame for the clouds wherever the player looked, and for the rest
11 ms on land but 40 to 60 with the sea in view; the same storm at sea took 18 in 0.13.0. The user: "the storm but more
specifically the water caused the lag". Each sine, exponent and division for every pixel of a sea that fills the view
costs that GPU about a millisecond, and 0.24.0 had added a dozen.

- The swell's slope and crests and the ground mist over the sea are worked out at the water's corners and drawn between
  them; the rain's rings only within the few metres where they can be seen.
- The sea bed 3 m or more under the surface is drawn plainly: no shadows, wet shine, snow or mist.
- A full storm has one shade under its closed deck: no cloud or shadow lookups, and no shadow maps drawn.
- **Hold 60 fps** (`steady_rate.hpp`; on at first only on the older GPUs, the iPad Pro 10.5's among them): when the GPU
  is busy over 15.8 ms a frame for two seconds the picture is drawn at 90, 80, 70 or 60% and the display scales it up;
  back up once the next size has fitted with room for five seconds. From the GPU's own busy time, which the `[frame]`
  line now gives ("busy"), so a slow processor never lowers it.
- `openbf42.profile` in the console: each effect off in turn for three seconds, and what it costs in the log.
- Battlefield Vietnam's `minGeneratedParticles` (its server's `Emitter::handleUpdate`): 18 of its effects, most
  explosions among them, came out with about half their smoke and dirt.
