# Ray-Traced Water Reflections and Lighter Clouds (0.19.0) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On GPUs with hardware ray tracing, the Enhanced sea reflects the terrain and static buildings through a quarter-size traced picture; on every device, the volumetric clouds use the lighter quarter-size, 32-step buffer.

**Architecture:** At map load (`Renderer initWithTerrain:`), the static world goes into one compacted primitive acceleration structure: terrain (stepped to at most 512 × 512 cells) and opaque scenery batches. A per-triangle colour buffer is filled by a load-time compute kernel. Each frame, just before the water draw, a compute kernel in its own command buffer traces the mirrored rays into an RGBA16F picture with mips. `enhancedWaterFragment` samples it, bent by the waves, over the sky-and-clouds reflection. Pure logic lives in plain C++ headers with tests; Metal code is iOS-only.

**Tech Stack:** C++17, Objective-C++, Metal (MSL 2.4 main library; MSL 3.1 ray-tracing library under `@available(iOS 17.0, *)`), g++ tests under WSL, GitHub Actions `ios-spike.yml`.

**Spec:** `docs/superpowers/specs/2026-12-06-ios-raytraced-water-reflections-design.md`

## Global Constraints

- iOS 15 stays the minimum; `-Werror=unguarded-availability(-new)`. All ray-tracing calls sit behind `@available(iOS 17.0, *)`.
- The ray-traced path is used only when the Apple GPU family is 9 or higher and `device.supportsRaytracing`.
- The setting is "Reflections: Sky / Ray-traced", key `iosReflections`, default Sky (0). It exists only on capable devices and applies only with Water: Enhanced. It takes effect from the next map.
- The console switch is `openbf42.reflections`, and the `[frame]` line text is `reflect X ms`.
- The load log is `[reflections] <map>: <n> terrain + <m> building triangles, <x> MB, built in <y> ms`. When it's off, the log gives the reason: `no ray tracing hardware`, `setting off`, `Original water`, `no sea`, or the build error.
- Terrain has at most 512 × 512 cells and covers the map's own tile only. Buildings: `batches` entries that are not `transparent`, not `alphaTest`, not `treeSway`. Mesh-landscape maps use `landscapeBatches` as coloured geometry instead of terrain.
- Reflection colours are the world's own, with no light added: texture × `bakedLight` (vertex colour, or the lightmap where there is one). Terrain uses the terrain colour texture at the hit point. Then the weather dimming (`fogColor.w`), the air tint (`air.tint`), and the world fog over the whole path (eye to water, plus water to hit).
- The picture is a quarter of the drawable (`max(1, w/4)` × `max(1, h/4)`), RGBA16F, with a mip chain. Alpha 1 means a hit, 0 means a miss.
- Bend: 3% of the screen height at the water's edge, × 1 / (1 + distance / 100 m). Mip level: from the ripple spread `mirror.w`, as `waterSkyReflection` chooses its level.
- Version 0.19.0, build 28. Commits use the email `285139540+luccawulf@users.noreply.github.com` and end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Never put game files, CD keys or certificates in the repo. No pushes to upstream.

## Review Focus

- **A map with no sea** (desert maps, `t.finiteWater` maps): no structure is built, no pass runs, and the log says `no sea`. Pinned by `reflectionStateNamesWhyItIsOff` in Task 2.
- **The eye at or below sea level, or looking at or above the horizon:** no ray is cast for those pixels (alpha 0), and nothing divides by zero. Pinned by `aRayThatNeverMeetsTheSeaCastsNothing` in Task 2.
- **A 1024 map** has a structure built from every second sample (512 × 512 cells, 524,288 triangles), not 2 M triangles. Pinned by `aBigMapIsSteppedTo512Cells` in Task 2.
- **A build that fails** (nil structure or failed command buffer): the map still plays with the sky reflection, the log line gives the error, and the frame pass never runs. The reviewer checks `buildWaterReflections` in Task 4.
- **Turning or resizing the window** re-makes the picture at the new quarter size, as the clouds do. Pinned by `thePictureIsAQuarterOfTheScreen` in Task 2; the reviewer checks the re-make in Task 5.

---

### Task 1: Lighter clouds on every device

**Files:**
- Modify: `src/cloud_field.hpp:251-254` (`cloudBuffer`)
- Modify: `ios/device_graphics.hpp` (remove `detailedClouds` and its comment; keep `phone` in `DeviceFacts`)
- Modify: `src/volumetric_clouds_draw.inc:178-182,192` (drop the `DeviceFacts`/`strong` lines; the log says `quarter size`)
- Test: `tests/cloud_field.cpp:71-72`, `tests/device_graphics.cpp:62-68` and its `RUN` line

**Interfaces:**
- Produces: `bf::CloudBuffer bf::cloudBuffer(int drawableWidth,int drawableHeight)`. It always returns a quarter size with 32 steps.

- [ ] **Step 1: Update the tests first.** In `tests/cloud_field.cpp`, `theBufferFollowsTheScreen` becomes:

```cpp
static void theBufferFollowsTheScreen(){auto s=bf::cloudBuffer(2796,1290);CHECK(s.width==699&&s.height==322&&s.steps==32); // the iPhone 15 Pro Max too (0.19.0)
    s=bf::cloudBuffer(2388,1668);CHECK(s.width==597&&s.height==417&&s.steps==32); // the Vision Pro's M2 could not hold the half-size ones
    s=bf::cloudBuffer(3,3);CHECK(s.width==1&&s.height==1);}
```

  Delete `aPhoneDrawsTheLighterClouds` from `tests/device_graphics.cpp`, along with its `RUN` line.

- [ ] **Step 2: Run the tests and watch them fail.** Run `MSYS_NO_PATHCONV=1 wsl bash scratchpad/ct.sh cloud_field` from the session scratchpad's parent. Expected: a compile error (`cloudBuffer` takes 3 arguments).

- [ ] **Step 3: Implement.** Give `cloudBuffer` two arguments, returning `{max(1,w/4),max(1,h/4),32}`. Update its comment: Vision Pro log, 0.19.0. Remove `detailedClouds`. In `drawVolumetricClouds`, call `bf::cloudBuffer(int(w),int(h))`. The buffer log becomes `"[clouds] buffer WxH (quarter size), 32 steps"`, with the steps taken from `size.steps`.

- [ ] **Step 4: Run the tests and watch them pass.** Run `ct.sh cloud_field` and `MSYS_NO_PATHCONV=1 wsl bash scratchpad/ct_ios.sh`. Expected: no `FAILED` lines, exit code 0.

- [ ] **Step 5: Commit.** Message: `fix(ios): lighter clouds on every device (0.19.0)`.

### Task 2: The reflection's plain logic

**Files:**
- Create: `src/water_reflection.hpp`
- Modify: `ios/device_graphics.hpp`. `DeviceFacts` gains `bool rayTracing=false;` as its last member. Add `rayTracedReflectionsAvailable`.
- Test: create `tests/water_reflection.cpp`, which runs under `ct.sh`. Also add to `tests/device_graphics.cpp`.

**Interfaces:**
- Produces, in `ios/device_graphics.hpp`:
  - `inline constexpr int firstRayTracingGpuFamily=9;`
  - `inline bool rayTracedReflectionsAvailable(const DeviceFacts& device)`: family ≥ 9 && `rayTracing`.
- Produces, in `src/water_reflection.hpp` (namespace `bf`, includes `math.hpp`-style `V3` as `cloud_field.hpp` does):
  - `uint32_t reflectionTerrainStep(uint32_t side)`: the smallest step with `side/step ≤ 512` (1 up to 512, 2 for 1024, 4 for 2048).
  - `uint64_t reflectionTerrainTriangles(uint32_t side)`: `2 * (side/step)²`.
  - `struct ReflectionPicture {int width,height;}; ReflectionPicture reflectionPicture(int drawableWidth,int drawableHeight)`: quarter size, at least 1.
  - `enum class ReflectionState {On,NoHardware,SettingOff,OriginalWater,NoSea};`
  - `ReflectionState reflectionState(bool available,int choice,bool enhancedWater,bool sea)`: checks in that order.
  - `const char* reflectionOffReason(ReflectionState)`: returns `"no ray tracing hardware"`, `"setting off"`, `"Original water"`, `"no sea"`, or `""` for On.
  - `struct SeaMirror {bool hit=false;V3 origin,direction;float travelled=0;};`
  - `SeaMirror mirrorOffSea(V3 eye,V3 direction,float sea,float viewDistance)`: direction is unit length. Hit only if `direction.y < -1e-4`, `eye.y > sea`, and the distance to the plane is ≤ `viewDistance`. The origin is the plane point raised by 0.05 m, the direction has its y negated, and `travelled` is the eye-to-plane distance. This is the exact maths the trace kernel repeats in MSL.

- [ ] **Step 1: Write the failing tests** in `tests/water_reflection.cpp`, using the `CHECK`/`RUN` style of `tests/cloud_field.cpp`:

```cpp
static void aBigMapIsSteppedTo512Cells(){
    CHECK(bf::reflectionTerrainStep(256)==1);CHECK(bf::reflectionTerrainStep(512)==1);CHECK(bf::reflectionTerrainStep(1024)==2);CHECK(bf::reflectionTerrainStep(2048)==4);
    CHECK(bf::reflectionTerrainTriangles(512)==524288);CHECK(bf::reflectionTerrainTriangles(1024)==524288);CHECK(bf::reflectionTerrainTriangles(256)==131072);}
static void thePictureIsAQuarterOfTheScreen(){
    auto p=bf::reflectionPicture(2796,1290);CHECK(p.width==699&&p.height==322);p=bf::reflectionPicture(1290,2796);CHECK(p.width==322&&p.height==699);
    p=bf::reflectionPicture(2,2);CHECK(p.width==1&&p.height==1);}
static void reflectionStateNamesWhyItIsOff(){
    using S=bf::ReflectionState;
    CHECK(bf::reflectionState(true,1,true,true)==S::On);CHECK(std::string(bf::reflectionOffReason(S::On)).empty());
    CHECK(bf::reflectionState(false,1,true,true)==S::NoHardware);CHECK(std::string(bf::reflectionOffReason(S::NoHardware))=="no ray tracing hardware");
    CHECK(bf::reflectionState(true,0,true,true)==S::SettingOff);CHECK(bf::reflectionState(true,1,false,true)==S::OriginalWater);
    CHECK(bf::reflectionState(true,1,true,false)==S::NoSea);CHECK(std::string(bf::reflectionOffReason(S::NoSea))=="no sea");}
static void aRayDownOntoTheSeaIsMirrored(){
    const auto m=bf::mirrorOffSea({0,10,0},{0,-0.6f,0.8f},0,1000);
    CHECK(m.hit);CHECK(std::fabs(m.travelled-16.6667f)<1e-3f);CHECK(std::fabs(m.origin.y-0.05f)<1e-5f);CHECK(std::fabs(m.origin.z-13.3333f)<1e-3f);
    CHECK(std::fabs(m.direction.y-0.6f)<1e-6f&&std::fabs(m.direction.z-0.8f)<1e-6f);}
static void aRayThatNeverMeetsTheSeaCastsNothing(){
    CHECK(!bf::mirrorOffSea({0,10,0},{0,0,1},0,1000).hit);      // level with the horizon
    CHECK(!bf::mirrorOffSea({0,10,0},{0,0.5f,0.866f},0,1000).hit); // up at the sky
    CHECK(!bf::mirrorOffSea({0,0,0},{0,-1,0},0,1000).hit);       // the eye on the water
    CHECK(!bf::mirrorOffSea({0,-2,0},{0,-1,0},0,1000).hit);      // below it
    CHECK(!bf::mirrorOffSea({0,10,0},{0,-0.01f,0.99995f},0,500).hit);} // meets it beyond the view distance (1000 m)
```

  In `tests/device_graphics.cpp`, add `onlyHardwareRayTracingReflects` and its `RUN` line:

```cpp
static void onlyHardwareRayTracingReflects(){
    CHECK(rayTracedReflectionsAvailable({8*GiB,9,true,true,true,true}));   // iPhone 15 Pro Max
    CHECK(!rayTracedReflectionsAvailable({8*GiB,8,false,true,false,true})); // Vision Pro / M2: software only
    CHECK(!rayTracedReflectionsAvailable({8*GiB,9,true,true,true,false}));  // family 9 but no ray tracing reported
    CHECK(!rayTracedReflectionsAvailable({4*GiB,3,true,false,false,false}));} // iPad Pro 10.5
```

- [ ] **Step 2: Run the tests and watch them fail.** Run `ct.sh water_reflection` and `ct_ios.sh`. Expected: a compile error (missing header or function).

- [ ] **Step 3: Implement** the header and the device function as specified in Interfaces.

- [ ] **Step 4: Run the tests and watch them pass.** Run `ct.sh water_reflection` and `ct_ios.sh`. Expected: exit code 0.

- [ ] **Step 5: Commit.** Message: `feat(ios): reflection logic and device check (0.19.0)`.

### Task 3: Setting, console switch and frame line

**Files:**
- Modify: `src/client_switches.hpp`. `ClientSwitches` gains `reflections=true`, listed last in `all()` as `{"reflections",&reflections}`.
- Modify: `ios/platform.h` and `ios/app.mm`:
  - `int openbf42ReflectionChoice();` reads `iosReflections` (0–1), and returns 0 when the device check fails.
  - `bool openbf42RayTracedReflectionsAvailable();` returns `rayTracedReflectionsAvailable(currentDeviceFacts())`. `currentDeviceFacts` fills `rayTracing` from `[MTLCreateSystemDefaultDevice() supportsRaytracing]`.
  - `void openbf42ReflectionGpu(double seconds);` is collected like `openbf42CloudGpu` and appended after the clouds as `@"  reflect %.1f ms"`.
- Modify: `ios/app.mm`, the More page list. Add `{"OpenBF42/Video/Reflections","REFLECTIONS:",{"SKY","RAY-TRACED"},int(savedChoice(@"iosReflections",0,2)),openbf42EnhancedWater(),true}`, only when available. The setter stores `iosReflections` and calls `markCustomGraphics()`.
- Modify: `ios/setup_view.mm`. Add `reflections=[self choice:@[@"Sky",@"Ray-traced"] key:@"iosReflections" fallback:0];`, created only when available, the way `rates` is.
- Test: `tests/client_switches.cpp`.

**Interfaces:**
- Consumes: `bf::ios::rayTracedReflectionsAvailable` (Task 2).
- Produces: `openbf42ReflectionChoice()`, `openbf42ReflectionGpu(double)`, and `bf::clientSwitches().reflections`.

- [ ] **Step 1: Write the failing test.** Add `theReflectionsSwitchIsListed` and its `RUN` line:

```cpp
static void theReflectionsSwitchIsListed(){bf::ClientSwitches s;bool* r=s.find("openbf42.Reflections");CHECK(r&&*r);*r=false;CHECK(s.offList()=="reflections");}
```

- [ ] **Step 2: Run it and watch it fail.** Run `ct.sh client_switches`. Expected: `FAILED theReflectionsSwitchIsListed`.

- [ ] **Step 3: Implement** the switch, the platform functions, the two settings rows and the frame line, as listed under Files.

- [ ] **Step 4: Run the tests and watch them pass.** Run `ct.sh client_switches game_console` and `ct_ios.sh`. Expected: exit code 0.

- [ ] **Step 5: Commit.** Message: `feat(ios): Reflections setting, console switch and frame time`.

### Task 4: The world built at map load

**Files:**
- Create: `src/water_reflection_shader.hpp`. It holds `inline const char* const waterReflectionShader=R"(...)";` with MSL 3.1 and `#include <metal_raytracing>`. The kernel is written in Task 5; this task creates the file with the shared `ReflectionFrame` struct only.
- Create: `src/water_reflection_draw.inc`. It is part of `@implementation Renderer`, iOS only, and included next to `volumetric_clouds_draw.inc` at `src/viewer.mm:4805`.
- Modify: `src/viewer.mm`:
  - Add `reflectionColourKernel` to the main shader string, after `bakedLight`.
  - Add these `Renderer` ivars:
    - `id reflectionWorld` (the acceleration structure, typed `id<MTLAccelerationStructure>` under `@available`)
    - `id<MTLBuffer> reflectionColours,reflectionFirstTriangle`
    - `int reflectionTerrainGeometry`
    - `id<MTLComputePipelineState> reflectionColourPipeline,reflectionTracePipeline`
    - `id<MTLTexture> reflectionPicture`
  - Call `[self buildWaterReflections:t]` at the end of `initWithTerrain:` under `#if TARGET_OS_IPHONE`.
- Modify: `tests/compile_shaders.mm`. Add `reflectionColourKernel` to the names list. Compile `waterReflectionShader` (include `water_reflection_shader.hpp`) with `MTLLanguageVersion3_1` and report its failure the same way.

**Interfaces:**
- Consumes: `reflectionTerrainStep`, `reflectionState`, `reflectionOffReason` (Task 2), and `openbf42ReflectionChoice()` (Task 3).
- Produces:
  - `- (void)buildWaterReflections:(const bf::Terrain&)t;`
  - After this call, either `reflectionWorld` is non-nil with `reflectionColours`, `reflectionFirstTriangle` and `reflectionTerrainGeometry` filled, or everything is nil.
  - `reflectionColours` holds one `uint` (RGBA8, `pack_float_to_unorm4x8`) per triangle, in geometry order.
  - `reflectionFirstTriangle[g]` is geometry g's first entry.
  - `reflectionTerrainGeometry` is the heightmap geometry's index (0), or −1 on mesh-landscape maps.
- The MSL kernel signature in the main shader:

```metal
kernel void reflectionColourKernel(const device Vertex* vertices [[buffer(0)]],const device uint* indices [[buffer(1)]],
    constant uint4& info [[buffer(2)]], // x: first output entry, y: 1 when indexed, z: triangle count
    device uint* colours [[buffer(3)]],texture2d<float> tex [[texture(0)]],texture2d_array<float> lightmaps [[texture(2)]],
    texture2d<float> palette [[texture(3)]],uint t [[thread_position_in_grid]])
```

  The kernel builds an `Out` from the triangle's centroid (position, colour, uv). It writes `tex.sample(at the centroid's uv.xy, level(3)).rgb × bakedLight(that Out, lightmaps, palette)`. The textures bound are the batch's own `texture` and, as the world draws them, `objectLightmaps?:emptyLayers` and `lightmapPalette?:whiteTexture`.

- [ ] **Step 1: Write the failing check.** Add the names and the 3.1 compile to `tests/compile_shaders.mm` (Files above).

- [ ] **Step 2: Watch it fail.** Commit and push to ios-clouds, then run `gh workflow run ios-spike.yml --repo luccawulf/openbf42-client --ref ios-clouds`. Expected: the "Compile the shaders" step fails with `Missing function reflectionColourKernel`.

- [ ] **Step 3: Implement `buildWaterReflections:`.**
  1. State: `bf::reflectionState(openbf42RayTracedReflectionsAvailable(), openbf42ReflectionChoice(), openbf42EnhancedWater(), !t.finiteWater&&bf::WaterSurface::hasVisibleCells(t))` (the sea test `initWithTerrain:` already makes for `visibleWater`; `waterInstances` is only a per-frame local). Use the saved water choice, not the `enhancedWater` ivar, which is already false on maps without a sea: otherwise those maps would log `Original water` instead of `no sea`. If it is not On, log the reason and return.
  2. Terrain geometry: from `t.renderHeight` with `reflectionTerrainStep(t.side)`. Use the same `x*step-extent/2` placement and diagonal pattern as the drawn terrain, in temporary shared buffers.
  3. Building geometries: the qualifying `batches`. On mesh-landscape maps, `landscapeBatches` (non-indexed) replace the terrain.
  4. Build: one `MTLPrimitiveAccelerationStructureDescriptor` with one `MTLAccelerationStructureTriangleGeometryDescriptor` per geometry. Settings: vertex stride `sizeof(Vertex)`, `uint32` indices, `opaque=YES`.
  5. Build on `queue`, compact, and wait with `waitUntilCompleted`. This happens at load, and the time goes into the log.
  6. Then run `reflectionColourKernel` once per building geometry into `reflectionColours`.
  7. Drop the temporary buffers. On any nil or a failed command buffer, log `[reflections] <map>: <error>` and leave every reflection ivar nil.
  8. On success, log the Global Constraints line. MB is the compacted size.

- [ ] **Step 4: Watch it pass.** Push and run the workflow. Expected: green. "Compile the shaders" prints a function count that includes the new kernel, and the 3.1 library compiles.

- [ ] **Step 5: Commit.** Message: `feat(ios): build the reflected world at map load`.

### Task 5: Trace each frame and show it in the water

**Files:**
- Modify: `src/water_reflection_shader.hpp` (add the trace kernel), `src/water_reflection_draw.inc` (add `traceWaterReflections:`), and `src/viewer.mm`:
  - `WaterLook` (both copies, lines 182 and 844) gains `float4 traced` after `prevForward`.
  - `enhancedWaterFragment` gains `texture2d<float> traced [[texture(8)]]`.
  - The water draw at about line 6115 calls the trace and binds texture 8.
- Modify: `tests/compile_shaders.mm`. The 3.1 library must contain `waterReflectionKernel`.

**Interfaces:**
- Consumes: Task 4's ivars and `bf::reflectionPicture` (Task 2).
- Produces: `- (BOOL)traceWaterReflections:(const bf::M4&)camera projection:(const bf::M4&)proj width:(float)w height:(float)h;`, which returns YES when `reflectionPicture` holds this frame's picture.
- `ReflectionFrame` (shared by both sides, `float4` members):
  - `right` and `up`: the camera columns divided by the projection scale, as the clouds' `frame[0..1]`
  - `forward`
  - `eye` (w: sea level)
  - `fogRange` (as the world's `fogRange`)
  - `fogColor` (w: weather dimming)
  - `tint` (`air.tint`)
  - `info` (x: view distance, y: `reflectionTerrainGeometry`, z: extent, w: unused)
- The kernel:

```metal
kernel void waterReflectionKernel(constant ReflectionFrame& f [[buffer(0)]],
    metal::raytracing::primitive_acceleration_structure world [[buffer(1)]],
    const device uint* colours [[buffer(2)]],const device uint* firstTriangle [[buffer(3)]],
    texture2d<float> terrainColour [[texture(0)]],texture2d<float,access::write> out [[texture(1)]],uint2 p [[thread_position_in_grid]])
```

  For each pixel:
  1. Build the camera ray from the pixel centre, as the clouds' march does.
  2. Apply `mirrorOffSea` (the MSL copy of Task 2's maths). On a miss, write `(0,0,0,0)`.
  3. Otherwise, run `intersector<triangle_data>` with closest hit, opaque, and no culling, up to `viewDistance`.
  4. On a hit, take the colour: the terrain colour texture at `(hit.xz + extent/2)/extent` when `geometry_id` equals `info.y`; otherwise `unpack_unorm4x8_to_float(colours[firstTriangle[geometry_id] + primitive_id])`.
  5. Multiply by `tint` and `fogColor.w`. Mix towards `fogColor.rgb` by fog visibility over `travelled + hit.distance`, as `worldFogAdditive` computes visibility. Write alpha 1.

- [ ] **Step 1: Write the failing check.** Add `waterReflectionKernel` to the 3.1 library's names in `tests/compile_shaders.mm`.

- [ ] **Step 2: Watch it fail.** Push and run the workflow. Expected: `Missing function waterReflectionKernel`.

- [ ] **Step 3: Implement.**
  - `traceWaterReflections:` does the following:
    1. It returns NO unless `reflectionWorld` exists, `bf::clientSwitches().reflections` is on, and the Enhanced water is being drawn this frame.
    2. It (re)makes `reflectionPicture` at `reflectionPicture(w,h)`, with `RGBA16Float`, mipmapped, private, and shader read and write.
    3. In a new command buffer on the frame's queue: a compute encoder with 8×8 threadgroups, then a blit `generateMipmapsForTexture:`.
    4. It adds a completed handler calling `openbf42ReflectionGpu(GPUEndTime-GPUStartTime)`, then commits before the water draw is encoded.
  - In the water draw: when it returns YES, set `look.traced={1, .03f, 1/w, 1/h}` and bind `reflectionPicture` at 8. Otherwise set `look.traced.x=0` and bind `waterWaveTexture` at 8.
  - In `enhancedWaterFragment`, where `look.traced.x>0`:
    1. Take the screen uv `in.position.xy*look.traced.zw`.
    2. Offset it by `normal.xz * look.traced.y * (1/(1+distance/100))` in screen-height units, with distance `abs(in.fogDepth)`.
    3. Sample with a linear clamp sampler at `level(log2(max(mirror.w*look.reflect.z*.15915494f,1.f)))`, the sky's level expression.
    4. Mix it over the `waterSkyReflection` colour by its alpha, before the Fresnel mix at line 885.

- [ ] **Step 4: Watch it pass.** Push and run the workflow. Expected: green, with the shader step listing both new kernels. Also run `ct.sh client_switches cloud_field water_reflection` and `ct_ios.sh`. Expected: exit code 0.

- [ ] **Step 5: Commit.** Message: `feat(ios): ray-traced reflections in the Enhanced water`.

### Task 6: Version 0.19.0

**Files:**
- Modify: `ios/Info.plist`. `CFBundleShortVersionString` becomes `0.19.0`, and `CFBundleVersion` becomes `28`.

- [ ] **Step 1: Set the version.**
- [ ] **Step 2: Run the workflow.** Push and run `ios-spike.yml`. Expected: green, with an IPA artifact.
- [ ] **Step 3: Commit.** Message: `chore(ios): 0.19.0`.
