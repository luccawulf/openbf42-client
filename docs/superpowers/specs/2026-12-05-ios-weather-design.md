# Weather on iOS (0.13.0)

The user asked for weather after reading through Battlefield 1943 Reborn's (TekRantGaming's project; the weather and
sky by ThatZaliaSGuy, ZaliaS, who gave the user explicit permission to use his graphics work). Its code is desktop
Vulkan GLSL tuned for strong PCs; this is a light rewrite for Metal and the iPad Pro 10.5. The user approved the first
batch: weather sounds, cloud shadows, rain, lightning and storm clouds, with a Weather setting.

## What the player gets

- **Weather (from the next map): Clear, Rain, Storm, Random**, on the first screen and on the in-game More page.
  Clear is the default and changes nothing but the cloud shadows, which come with the volumetric clouds in any
  weather. Random picks per map: about half clear, three in ten rain, the rest a
  storm. BF1942's maps have no weather, so it is this client's own and shows only on this screen.
- **Rain and storms darken the world and its fog**: everything drawn through the world's fog (terrain, lightmapped
  buildings, soldiers, vehicles, water, particles) to 73% (rain) or 55% (storm) (`weatherDim`, as `fogColor.w`), the
  fog nearer and greyer when the map loads (again after an online level's own settings), the clouds' sun to 61% or
  35% and their shade a little. A grey veil covers the painted sky (up to 75%).
- **More cloud**: with Volumetric clouds, rain makes them for a 75% cover and a storm a full one, on every map.
- **Rain**: up to 6,000 streaks falling round the eye, leaning with the clouds' drift, each placed on the GPU by its
  number and the clock in a box that wraps round the eye; none above the cloud base.
- **Lightning** in storms, timed by the clock alone (Reborn's FlashInSlot): 8 s slots, nearly every slot a strike
  0.3 to 7 km off of one to four strokes; seven in ten bolts to the ground (a jagged 129-point channel with three to
  five branches, a white core in a blue glow, hidden by hills in front), the rest flashes in the clouds. Each flash
  lights the view blue-white and the volumetric clouds from inside.
- **Sounds**: ZaliaS's CC0 recordings, each loop's end faded into its start as Reborn does, as AAC (2.9 MB): rain,
  storm rain, wind and a distant rumble as loops by the weather; a close, distant or in-cloud thunder for each strike
  after the time sound takes (343 m/s), panned to it; at the game's effects volume.
- **Cloud shadows** (with Shadows on and Volumetric clouds): where each point's ray to the sun crosses the middle of
  the cloud layer, the clouds' own picture and clear stretches there take up to 85% of the sun, drifting with them.
  One picture lookup and one noise lookup per pixel in the sun-shadow shaders.

## Not in this batch

Rain on the lens, wet weapons and vehicles, ground ripples, rain sound under cover, planes punching holes in clouds,
high cloud layers, a day and night cycle: possible later, each measured against the 60 fps baseline.

## 0.14.0: the second batch

After the user's 0.13.0 test ("It looks amazing! Performance is good too, lets keep going"):

- **Planes punch holes through the clouds** (after Reborn's D234): each aircraft's path kept every half second for
  45 s (`CloudWakes`); the 16 pieces in the layer nearest the eye carve holes, 12 m either side growing 0.6 m a
  second, held 15 s and closed by 45. A ray tests the pieces once; its samples only those it passes.
- **Drops on the lens** (in 0.14.0 only): squares with drops that swelled, sat and dried, and running drops. Taken
  out again after the user's 0.14.0 test ("I dont like the raindrops that appear on the screen").
- **Storm wind**: the trees sway further and faster (about 2.3 and 1.5 times in a storm), and sway in a storm even on
  maps that keep them still.
- **Rain rings on the Enhanced water** (`waterRainRings`), near enough to see.
- **The rain muffled** in a cockpit or a tank (its first-person view).
- **The credit**: `licenses/ZaliaS-BF1943-Reborn.txt` (what comes from ZaliaS's work, his permission, the MIT licence
  of the renderer it lives in, the CC0 of his sounds), bundled and shown under **Credits and licences** on the first
  screen; the version line credits him.

## 0.15.0: the sun, the wet and the dawn

After the user's 0.14.0 test ("Everything else is really good though"), the drops on the lens are gone and the user
chose, from a list of ideas: a lens flare like Desert Combat Neo's, sun rays, a wet world in rain, a thunder shake, the
0.14.0 finishing touches, and dawn with ground mist. Not grass and bushes ("I don't need grass and small bushes").

- **Lens flare on every map.** The client already draws Desert Combat Neo's flare (`ModSkyEffects`, `drawModFlare`):
  each map's own sun `LensFlare` (Wake: five rings and two coronas, their sizes, colours and places along the line
  through the middle of the view), hidden behind anything solid (five depth probes round the sun), dimmed under the
  map's cloud layer. Neo brings its own picture for the parts; for the other maps the client now makes one (an atlas
  of a glow, an aura, rings, discs and a dot, drawn by the client, no art from anyone else), and a map with no flare
  of its own (Aberdeen) gets a standard one after Wake's. Also dimmed behind the volumetric clouds, and none in rain or
  storms. A setting: **Lens flare** (on by default).
- **Sun rays** through gaps in the clouds, trees and buildings. While the world is drawn, a triangle at the far
  plane marks the pixels where the sky shows (the depth test leaves only those); after the frame a quarter-size pass
  walks from each pixel toward the sun through that mask (and the volumetric clouds' light), and the next frame adds
  the result, moved by how far the sun moved on screen. Only by day with the sun in or near the view. A setting:
  **Sun rays** (on by default). The mask's texture write is checked when the app starts: without it, no rays.
- **A wet world in rain.** The fog pass of every world shader (`worldFog`) gets the pixel's place: wet surfaces darken
  and the ones facing up shine with the sky's light at grazing angles, more in a storm.
- **Thunder shake.** A close strike shakes the view a little when its thunder arrives, less the further it was.
- **Dawn with ground mist** (after Reborn's Daybreak). A setting: **Time of day**: Day (the map's own), Dawn or
  Random. Dawn warms and lowers the light, warms the fog and the sky near the horizon, and lays mist in the low
  ground (thickest at the water, thinning with height). The sun stays where the map has it: its lightmaps and
  shadows are baked from there.
- **Finishing touches.** Planes' holes in the clouds now work: aircraft were never found (they are kept apart from
  the other vehicles). The holes also clear the clouds' light toward the sun and the in-cloud fog, and planes cut
  them online too. The rain is muffled only in the game's closed seats (its "seat is outside" flag), online as well.
- **The in-game console** (asked for during this batch: "I just want the same functionality from the game
  ported over"). ~ (or the key left of 1) opens it in a round, as the original's; a typed line runs through the
  game's own console language (`AiStartupConsole`: run, include, alias, var, const, if, echo); Tab completes, twice
  lists (the objects on an empty line); Up and Down the history; Page Up and Down the output; Escape or ~ closes it.
  The engine had no live commands (its consoles all read a map's scripts while it loads), so the ones the original's
  players use are written for it: `console.showFPS` (`fps`), `console.showStats`, `renderer.fieldOfView`,
  `game.setViewDistance`, the map's light and fog (`renderer.*Color`, `fogStart`, `fogEnd`, `vertexFogEnable`), the
  mouse (`game.set{Inf,Air,LandSea}Mouse{Sensitivity,Invert}`), `admin.restartMap`, `admin.changeMap`,
  `admin.runNextLevel` (local games). Given no value, a command shows its own. A map's building commands
  (ObjectTemplate.*, Object.* and the like) say they work while a map loads; anything else, as the original:
  "Unknown object or method".

## 0.16.0: smoother, cheaper, and rays on the A10X

After the user's 0.15.0 test ("I like everything you did"), and its logs:

- **The cloud holes cost less.** 0.15.0's log (El Alamein, clear) had the clouds' pass at 21 ms against 0.14.0's
  15, the holes having started to work with 10 planes about; the frame rate's median fell from 61 to 41. Each ray
  now works out once the stretch of it each hole can touch (`cloudWakeWindow`), and its steps look only at the
  holes whose stretch they're in; the light toward the sun reuses the step's own cut; 8 pieces at most.
- **Holes half a second behind the plane** (the user's idea), opening over a quarter of a second.
- **The wet ground's shine follows the hills.** It showed each triangle of the rough heightmaps (each pixel's slope
  was its triangle's); the terrain's shaders now read a smooth slope from a texture made once a map from the
  heightmap, with a halving for each distance. **Wet look in rain** is a setting (the user: "it can be kept as an
  extra setting").
- **Sun rays on the A10X.** It can't write a texture from a fragment shader, so 0.15.0's rays never ran there.
  Where the sky can't be marked, the rays come through the gaps in the volumetric clouds alone and are laid over
  the open sky (the depth test leaves only it); none without those clouds. Newer GPUs keep the full rays.
