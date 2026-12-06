# Ray-traced water reflections (iOS, 0.19.0)

## Intent

The user asked whether the app could use the ray tracing newer Apple devices have, "super basic so
performance is great on any device", and chose water reflections first. Today the Enhanced water
reflects only the map's painted sky and the volumetric clouds (`waterSkyReflection` in
`src/viewer.mm`). Hills and buildings along the shore are missing from the sea. This adds them, on
devices whose GPU traces rays in hardware, at a small fixed cost.

The only test device that has it is the user's iPhone 15 Pro Max (A17 Pro, iOS 27). The iPad Pro
10.5 (A10X), which must hold 60 fps, never runs any of this.

## Goals

- The sea reflects the terrain and the static buildings, bent by the waves like the sky reflection.
- A fixed, small cost: one quarter-size picture per frame, whatever share of the screen is water.
  Target: 1.5 ms of GPU time or less on the iPhone 15 Pro Max on El Alamein and Wake.
- Off by default, behind a setting that appears only on devices that can do it, until it has been
  measured on the iPhone.
- Measurable from the log: build time and memory at map load, GPU time per frame in the `[frame]` line,
  a console switch to turn the drawing off and on while playing.

## Non-goals

- Vehicles, soldiers, aircraft, trees, grass, particles and moving scenery in the reflection. Only
  geometry that never moves, built once per map.
- Reflections on Original water, on lakes and rivers at other heights (finite water), at night, or from
  under the water. Those keep what they have today.
- Ray tracing on GPUs without hardware support (A13 to A16, M1, M2): Metal can trace there in software,
  but too slowly. The Vision Pro (M2) is excluded by this.
- Ray-traced shadows, ambient occlusion or anything else. One feature first.

## Anti-goals

- Any change at all on devices without the setting: no new pass, no memory, no load time.
- A cost that grows with the amount of water on screen.
- A sharp mirror that ignores the waves: the reflection must ripple with the water as the sky does.

## Approaches

1. **A quarter-size reflection picture traced in a compute pass (chosen by the user).** Each frame, a
   compute kernel casts one ray per pixel of a quarter-size picture: from the camera to the sea plane,
   then the mirrored ray from there into the static world. The water shader samples the picture, offset
   by the wave normal. Cost is fixed by the picture's size.
2. **Trace in the water's own fragment shader.** One ray per water pixel at full size: sharper, but the
   cost grows with the water on screen (Midway's open sea costs the most), and it needs ray tracing from
   a render pipeline. Rejected for the cost.
3. **Planar reflection without ray tracing.** Draw the world a second time, mirrored. Works on every
   device but roughly doubles the world's drawing cost, and is not what the user asked for. Rejected.

## Decided

### Which devices

- Shown and used only where the GPU is Apple family 9 or later (`MTLGPUFamilyApple9`: A17 Pro, M3 and
  later) and `device.supportsRaytracing`. The check lives in `ios/device_graphics.hpp` next to
  `detailedClouds`, as a pure function of `DeviceFacts` (which gains the family number 9), with a unit
  test.
- iOS 15 stays the minimum. All ray tracing code is behind `@available(iOS 17.0, *)` (A17 Pro shipped
  with iOS 17, so every family 9 device has it). Newer Metal features this needs (per-primitive data,
  iOS 16) are fine under that check.

### The setting

- Graphics setup page (`ios/setup_view.mm`) and the in-game options (`ios/app.mm`): **Reflections:
  Sky / Ray-traced**, saved as `iosReflections`, default Sky. Shown only on the devices above; elsewhere
  it does not exist and reads as Sky.
- It applies only with Water: Enhanced. With Original water it does nothing.
- The world is built at map load, so turning it on takes effect from the next map. The console switch
  below turns the drawing on and off at once, for measuring.

### What gets reflected (built once per map)

- One acceleration structure per map, built on the GPU at map load and compacted, released when the map
  is left.
- **Terrain:** the map's own tile only (not the wrapped copies drawn past the edges), from the height
  samples, at most 512 × 512 cells: every sample on maps up to 512, every second sample on 1024 maps.
  Mesh-landscape maps (`terrain.landscape`) use their landscape parts instead, treated like buildings
  (one average colour per part).
- **Buildings:** the static scenery batches (`batches`, already in the terrain's coordinates) that are
  opaque, not alpha-tested and not swaying trees.
- Not built: moving scenery, the forest, vehicles, soldiers, water, particles.
- The reflection shows the world's colours as the world already draws them, with no light added
  (decided after the builder check: the colours already carry their light). Building vertex colours
  hold the sun's light on maps with directional mesh lighting, buildings on other maps get it from
  their object lightmaps, and the terrain colour map has its shading painted in.
- So each triangle carries one colour record. For buildings, that is the average colour of the batch's
  texture × the average of the triangle's vertex colours × the average of its object lightmap where it
  has one (the `bakedLight` value, averaged). Terrain triangles are marked, so the kernel reads the
  terrain colour texture at the hit point instead. No normals are needed.
- The texture and lightmap averages are worked out on the GPU at load (several samples spread over each
  texture), because the textures are compressed.
- If the build fails (out of memory, no structure returned), the log says why and the map plays with the
  sky reflection as today.

### The pass, each frame

- Only when the setting is on, the structure exists, and the Enhanced water would be drawn this frame
  (day, eye above the sea).
- Size: a quarter of the drawable, rounded the same way as the quarter-size clouds. Output RGBA16F:
  colour, and alpha 1 where the ray hit something, 0 where it did not.
- Per pixel: the camera ray (this frame's camera and projection) meets the plane y = sea level. No hit
  ahead of the eye, or a hit beyond the view distance: alpha 0. Otherwise trace the ray mirrored in the
  plane, from 5 cm above the hit point, up to the view distance, closest hit, triangles from both sides.
- Hit colour: the triangle's record (or the terrain colour texture at the hit), with the world's
  weather dimming and tint (`fogColor.w`, the air's tint), then fogged with the world's fog colour and
  range over the whole path (eye to water, plus water to hit). A miss is alpha 0, so the water keeps
  its sky and clouds there.
- After tracing, the picture gets a mip chain (one blit per frame, small at quarter size), so the water
  can blur it the way it blurs the sky.
- Encoded in its own command buffer on the frame's queue and committed just before the water is drawn,
  the same way the volumetric clouds' passes are (`volumetric_clouds_draw.inc`), so the water's pass reads
  a finished picture. Its GPU time goes into the `[frame]` line as `reflect X ms`, as `clouds X ms` does.

### In the water shader

- The Enhanced water fragment gets the picture as a new texture and a new `WaterLook` field (on/off, the
  picture's texel size). Where it is on, sample the picture at the pixel's screen position, offset by
  the wave normal's x and z: 3% of the screen height at the water's edge, shrinking with distance as
  1 / (1 + distance / 100 m). Use the mip level from the same ripple spread (`mirror.w`) that blurs the
  sky, so land and sky blur alike. Mix the sample over the sky-and-clouds colour by its alpha, before
  the existing Fresnel mix. Off: unchanged.
- The 3% and 100 m starting values are my calls. The builder may change them if the first look on the
  iPhone needs it.

### Measuring

- Load: `[reflections] <map>: <n> terrain + <m> building triangles, <x> MB, built in <y> ms`, or the reason
  it is off (`no ray tracing hardware`, `setting off`, `Original water`, `no sea`, the build error).
- Console: `openbf42.reflections 0|1` in `src/client_switches.hpp`, listed in the `[frame]` line's off
  list like the other switches.
- `[frame]`: `reflect X ms`.

### Also in 0.19.0: the lighter clouds everywhere

- The Vision Pro log (0.17.0, Apple M2, 2388x1668, 100 Hz) showed the detailed clouds (half-size picture,
  48 steps) taking 7 to 90 ms a frame, so even an M2 cannot hold them. The user decided: "let's just use
  the lighter clouds". Every device now draws the quarter-size, 32-step clouds; `detailedClouds` and the
  half-size branch of `cloudBuffer` go, with their tests updated to match.

### Release

- Version 0.19.0, build 28. Off by default; the guide's test list asks the iPhone to turn it on and send
  the log from El Alamein and Wake.

## Left to the builder

- How the per-triangle record is packed, and how the texture averages reach it.
- The kernel's threadgroup size, and whether pixels over land are skipped early.
- Exactly where the new code lives (a new `.inc` beside `volumetric_clouds_draw.inc` is the obvious place),
  and how the shader is compiled at runtime with the Metal language version ray tracing needs; the CI
  shader compile step must compile it too.
- Which parts get unit tests beyond the device check: the terrain step for a map size, and the plane and
  mirror maths if they are written as plain C++.
