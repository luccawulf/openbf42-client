# Volumetric clouds on iOS: design

Date: 2026-12-04.

Status: approach approved by the user ("I like your idea, lets do it"). The PC previews come first,
so the user can judge the look before anything is built into the app.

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

**Shape:**
- A slab of cloud around the map's cloud height.
- Coverage (where cloud is, and how dense) comes from the map's cloud picture, with the same tiling
  and drift, so each map keeps its own cloud character.
- A tiling 3D noise texture, made when the map loads, gives billowing shapes and frayed edges.
- A height profile gives flatter bases and rounded tops.

**Light:**
- The map's sun direction and colour.
- Light fades through the cloud (Beer–Lambert), with a short march towards the sun for
  self-shadowing.
- Forward scattering gives bright edges when looking towards the sun.
- The ambient light comes from the sky and fog colours.

**Distance:** clouds fade into the map's fog colour.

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

- The slab's thickness.
- The noise texture's recipe.
- The coverage remap from the picture.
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
