# Volumetric clouds on iOS: design

Date: 2026-12-04.

Status: approach approved by the user ("I like your idea, lets do it"). The look was chosen from
five rounds of PC previews (see "The look the user chose" below).

Branch: `ios-clouds`, from 0.10.0. It goes into the version after 0.10.0.

## Why

This is part of the optional enhanced graphics, next to Enhanced water. The user's idea: wherever
BF1942's cloud system uses a cloud texture, draw volumetric clouds instead, as a toggle like the
water one. They want to try it on the iPad Pro 10.5 too: "it shouldnt be limited by video memory
right? The iPad Pro I have does have a decent GPU".

## What the game provides

Every map's `Init/SkyAndSun.con` sets up the sky. Wake's looks like this:

```
GeometryTemplate.create StandardMesh SkyBox
GeometryTemplate.file Sky_Wake_m1
Sky.initSky
Sky.addCloud
Cloud.setName cloud_0
Cloud.setSrcBlend BMSourceAlpha
Cloud.setDstBlend BMInvSourceAlpha
Cloud.setTexScale 8
Cloud.setSpeed -0.03 0.015
Cloud.setHeight 3500
Sky.changeOfsCloudHeight 2500
Sky.changeOfsCloudDist 333
Sky.setCloudFog 0
```

- **The cloud layer:** one horizontal layer at the given height, drifting at the given speed, with
  its picture tiled `TexScale` times.
- **The picture:** the base maps don't name one, so they use the shared `texture/cloud1.dds`.
- **What the client draws today:** only the sky box. The cloud layer is drawn only when the Desert
  Combat Neo mod supplies its own cloud picture (`ModSkyEffects`, `drawModClouds`). On the base
  maps the game's drifting cloud layer is missing.
- **Sun and fog:** the map's sun direction and colours and its fog are already loaded
  (`standardMeshLighting`, `fog`).

## Approaches

1. **Chosen: real volumetric clouds.** A layer of 3D cloud at the map's cloud height, shaped by the
   map's cloud picture, with 3D noise for detail, lit by the map's sun. Planes can fly over, under
   and through it. It is the heaviest on the GPU, but not on memory.
2. Layered clouds: stacked copies of the picture with parallax. Cheap, but flat up close.
3. Cloud sprites: soft billboards scattered by the picture. They look like cards up close.

## Goals

### The Clouds choice

- **Clouds: Original / Volumetric** on the first screen, from the next map on.
- Volumetric can be chosen on **every** device; it is never greyed out. It needs little memory
  (a 64³ noise texture of about 1 MB, and a cloud buffer of a few MB). Its cost is GPU work.
- **Automatic** turns it on only for the strong class, as with Enhanced water. Choosing it by hand
  marks the settings Custom.
- **Only maps that use the cloud system get clouds**, in either mode: a map whose sky files add a
  cloud layer (`Sky.addCloud`). A map without one has a clear sky, as today; nothing is invented
  for it.
- **Volumetric replaces the map's clouds; it is never drawn alongside them.** In Volumetric the
  map's flat cloud layer is not drawn, and its picture is only read to place the volumetric clouds.

### Original

- Draws the game's own cloud layer, which the base maps lack today: the map's cloud picture on a
  wide horizontal plane at the cloud height, following the camera.
  - It drifts at the map's speed, is tiled `TexScale` times, and blends as the map says
    (`setSrcBlend` and `setDstBlend`).
  - It fades into the map's fog towards the horizon.
- Desert Combat Neo keeps its own cloud drawing.

### Volumetric

**The look the user chose** from the PC previews (round 5: "spacing D", "1.5km"; a little grey from
below is fine). The numbers are the preview tool's, and the app uses the same ones:

**Shape:**
- **Where the clouds are:** the map's cloud picture, drifting at the map's speed. One copy of it
  covers twice the client's flat-layer mapping: `2 × 12 × height / TexScale` metres (10.5 km on
  Wake).
- **Clouds about 1.5 km across:** each patch of the picture is widened by 10 pixels (of 256) and
  blurred (sigma 13 pixels) into a smooth hill, scaled so the highest point is 1
  (`cloudHills`, `src/cloud_coverage.hpp`). Done once when the map loads.
- **Clear stretches of sky:** a large-scale noise (one period is 60 km) clears about 30% of the sky,
  in stretches several kilometres across. It also hides that the picture repeats.
- **The slab:** 1,375 m thick, from the cloud height − 275 m to + 1,100 m.
- **Each cloud** (`cloudDensity`): its top follows its hill, so it is tallest in the middle and
  rounded to its edge; its underside is low in the middle and curves up to the edge, so from below
  it is rounded, not a cut-off disc. 3D noise makes both surfaces puffy and wears the fringe into
  wisps.
- **The noise:** a tiling 64³ texture made when the map loads (`cloudBillow`, stretched to the full
  0–1 range with `cloudStretch`). Puffs repeat every 2,214 m, wisps every 474 m.

**Light:**
- The map's sun direction and colour; ambient from the sky and fog colours, a little darker towards
  the underside (× 0.7 at the base, × 1 at the top).
- Light fades through the cloud (Beer–Lambert, 0.015 per metre at full density), with six growing
  steps towards the sun for self-shadowing, reaching about the slab's height.
- Light that bounces around inside (`cloudMultipleScatter`) keeps the undersides a light grey.
- Two-lobe scattering gives a silver edge towards the sun (`cloudPhase`).
- A soft shoulder (`cloudShoulder`) keeps sunlit tops from clipping to flat white.

**Distance:** clouds fade out between 10 km and 60 km, into the sky behind them.

**Depth:**
- Terrain and objects hide the clouds behind them.
- Inside a cloud, the view fills with cloud, so flying through one looks like flying through
  one.

**Night maps** have no clouds in either mode, as with the water and shadows there.

### Cost

- The clouds are drawn into a reduced-size buffer:
  - half width and half height on strong devices;
  - a quarter of each on older ones.
- Each pixel takes a few samples per frame, with a different jitter every frame, and builds on the
  previous frame's result after reprojection. This gives a full-looking result over a few frames.
- A depth-aware upscale puts the buffer over the game's picture.
- Step counts per device class are tuned on the device. The log reports the clouds' GPU time, so
  the iPad Pro 10.5 can be tuned from its own numbers.

### Shared maths and previews

- The density, coverage and lighting maths live in `src/volumetric_clouds.inc`, shared by the Metal
  shader, a C++ test and a PC preview tool, as with `src/enhanced_water.inc`.
- **Previews first.** A scratch tool renders pictures from the real maps' settings and the real
  cloud picture, on the user's PC. The user judges them before anything goes into the app:
  - Wake and Midway from the ground;
  - looking towards the sun;
  - from a plane above the layer, and inside it.

## Not part of this

- Clouds casting shadows on the ground.
- Weather that changes during a round.
- Rain.
- The Mac build.

## Left to the builder

- Step counts, and the history weight.
- How the Original plane maps `TexScale` and `changeOfsCloudDist` to metres, checked against the
  previews.

## Testing

**Unit tests (`src/volumetric_clouds.inc`):**
- Zero coverage gives no density.
- Density is zero outside the slab.
- The drift moves the clouds the way the map's speed says.
- Light through more cloud is darker.
- The phase function is brighter towards the sun.

**Previews:** the user's look check.

**Device:**
- The frame rate and the clouds' GPU time on the iPad Pro 10.5 and the iPhone 15 Pro Max.
- Flying through a cloud.
- Original mode on the base maps.

## 0.11.1: under the flight ceiling, and two new settings

After testing 0.11.0 on Desert Combat's No Fly Zone Day 2, the user found the 3D clouds "look like they are part of the skybox": they sat at the map's cloud height (3,500 m) in front of a sky box with clouds painted on it.

**Under the flight ceiling** (user: the clouds "can't go above the air density setting ... because planes cannot reach above it"):
- The ceiling is the game's `airDensityZeroAtHeight`: lift fades linearly to nothing there. No base map and no Desert Combat map sets it, so they use the game's 1,000 m. A map or mod that does set it (any line ending in `airDensityZeroAtHeight <metres>` in its init files) gets its own.
- The cloud layer sits from 40% to 70% of the ceiling (400-700 m by default), whatever cloud height the map names.
- **Same look from the ground** (the user's choice "A" of three previews): every size scales with the layer, by k = its thickness / 1,375 m (0.218 at the default ceiling). The picture's tile, the noise periods, the clear stretches, the drift, the fade distances and the march reach are multiplied by k, and the extinction divided by it, so the clouds look as approved from the ground and are about 300 m across.

**Volumetric sky: Painted / Clean** (first screen, default Painted):
- Painted keeps each map's own sky box, as in 0.11.0, with the approved cloud amount. The user prefers it.
- Clean draws a clean sky in the map's own colours instead, read from the sky box when the map loads (the clear colour at each height, from its darkest fifth away from the sun), with the sun drawn where the map puts it. The cloud amount then follows how much of the painted sky is cloud: Wake's 45% is the approved look; more cover clears less sky, grows the patches and, past Wake's, fills in a field of cloud-sized patches; less cover clears more.

**Volumetric clouds on: Cloud maps / Every map** (first screen, default Cloud maps): Every map also gives maps without the cloud system Volumetric clouds, with Wake's cloud settings (the shared `texture/cloud1.dds`, tiled 8 times, its drift). Night maps and Desert Combat Neo stay as before.

Both rows are greyed out while Clouds is Original; neither is part of Automatic (they are about the look, not speed). Original is unchanged: the game's own flat layer at the map's cloud height.

## 0.11.2: fixes from the first device test

The user flew through the clouds on Desert Combat (iPad Pro 10.5) and found three things:

- **The clouds covered the cockpit.** The composite gave each cloud the depth where it starts, which inside a cloud is the camera itself. Now the composite never puts a cloud nearer than the room kept clear around the camera: 40 m, or the player's vehicle's far side when further (a bomber seen from behind). Inside a cloud (the camera's own density, 0 to 1) the composite fades out, because the in-cloud fog already covers everything past that room; the cockpit and the player's plane get only that fog.
- **Shimmer up close.** 0.11.1 trusted each new frame more when moving near the layer (to stop smearing), which left the jittered quarter-size march showing raw. Now the history is found where the last camera saw this ray's cloud point (this frame's marched distance, the last camera's position in the frame), so the share of each frame stays at 15% (25% inside), and each pixel's first step moves by the golden ratio every frame instead of at random. Where the last frame saw something else at that point (its cloud more than twice as near or far, or a cloud on one side only), this frame counts for more, up to all of it, so a near cloud leaves no trail over the sky or a far cloud. A camera that jumps more than 50 m in a frame (a respawn) starts afresh.
- **Beige inside the clouds.** The in-cloud colour came from the cloud's ambient light, which mixes in the map's sky and fog colours. Inside a cloud it is now white at the same brightness, keeping a quarter of the sun's tint. The clouds seen from outside are unchanged.
- **The clouds lined up.** The map's cloud picture repeats every tile (about 2.3 km under the 1,000 m ceiling), so the same clouds lined up in a grid. When the map loads, the hills are now laid out again over a square four pictures wide (`cloudLayout`): each point reads the picture pushed sideways by a slow noise (up to about a tenth of a picture), and a second noise picks between that and a reading turned 37 degrees and a fifth smaller; where the two meet, the taller wins, rounded off and lowered a little. Heights are untouched and the amount of cloud stays the same (Wake: 58% of the sky against 59%). The GPU reads one texture as before (1024 pixels a side instead of 256), so it costs nothing per frame.

## 0.12.0: far clouds from any height, and no shimmer far away

From the 0.11.2 device test: the far clouds vanished when a plane climbed into the layer (inside it the march only reached about 1.7 km), and far clouds shimmered.

- **The march reaches the fade's end from any height.** Every ray's steps are closest together at its near end, inside the layer or not; every ray takes one step per quarter of the layer's thickness, at least the buffer's usual count (32 on the iPad) and at most three times it, so the long rays towards the horizon are sampled as finely as the short ones. Clouds fade by their own distance (from the fade's start to its end) as a thin veil would (`cloudAddStep`): their light and how much they cover scale with the fade while inside the cloud the light still dims at full thickness, so a cloud at half fade covers half as much in its own colour, and nothing changes at the layer's edges.
- **A smoothing pass.** The march writes this frame's raw clouds; a second pass (`cloudResolveFragment`) lays them over the last frames', found where the last camera saw the pixel's cloud and clipped to this frame's 3x3 neighbourhood (average, give or take 1.25 times the spread). With the clip (never narrower than .08, so far wisps no ray hit this frame don't blink), each frame counts for 10%, inside the layer too, and a cloud seen on one side only no longer counts for more. Each frame's rays also move within their pixel (Halton 2, 3 over eight frames), so the quarter-size picture builds up finer detail instead of its edges crawling; the history is found through the pixel's centre, which it stands for. The saved distance is moved from the last camera to this one before it is blended.
