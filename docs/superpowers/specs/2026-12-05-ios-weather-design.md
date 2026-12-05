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
- **Drops on the lens** while out in the rain (`weather_lens.inc`): squares with drops that swell, sit 7 to 20 s and
  dry, two sizes, and running drops in columns; a darker rim, a little light and a glint, over the world and the gun
  and under the crosshair; the middle kept clear; gathering over the first 12 s. Not refracted: the frame is drawn
  straight to the screen, and keeping a copy to bend would cost too much on the A10X.
- **Storm wind**: the trees sway further and faster (about 2.3 and 1.5 times in a storm), and sway in a storm even on
  maps that keep them still.
- **Rain rings on the Enhanced water** (`waterRainRings`), near enough to see.
- **The rain muffled** in a cockpit or a tank (its first-person view).
- **The credit**: `licenses/ZaliaS-BF1943-Reborn.txt` (what comes from ZaliaS's work, his permission, the MIT licence
  of the renderer it lives in, the CC0 of his sounds), bundled and shown under **Credits and licences** on the first
  screen; the version line credits him.
