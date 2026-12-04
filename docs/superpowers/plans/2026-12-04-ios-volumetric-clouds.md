# Volumetric clouds on iOS Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A "Clouds: Original / Volumetric" choice on iOS: Original draws the map's own flat cloud layer (missing on base maps today); Volumetric replaces it with the ray-marched clouds the user chose from the PC previews.

**Architecture:** The cloud maths already lives in `src/volumetric_clouds.inc` (shared by Metal, tests and the preview tool) and `src/cloud_coverage.hpp`. A new C++ header turns the map's sky file and cloud picture into a cloud field (hills texture, 3D noise, the chosen numbers) used both to make the GPU textures and to sample density at the camera. Each frame, once `encodeWorld:` knows the camera, a small reduced-size render pass on its own command buffer ray-marches the clouds with temporal accumulation; the main pass composites the result right after the sky box, so everything drawn later hides it.

**Tech Stack:** Objective-C++ / Metal (runtime-compiled shader text), C++17 header tests built with clang++ on the CI Mac, GitHub Actions `ios-spike.yml`.

**Spec:** `docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md`

## Global Constraints

- The look's numbers are the design's "The look the user chose" section, verbatim: tile `2 × 12 × height / TexScale`; patches grown 10 px and blurred sigma 13 px (of 256); clear stretches 30 % with a 60 km period; slab 1,375 m from height − 275 m to + 1,100 m; 64³ noise; puffs 2,214 m, wisps 474 m; extinction 0.015 per metre; ambient × 0.7 at the base to × 1 at the top; fade 10–60 km.
- "Only maps that use the cloud system get clouds, in either mode" (`Sky.addCloud`); "Volumetric replaces the map's clouds; it is never drawn alongside them."
- "Night maps have no clouds in either mode." "Desert Combat Neo keeps its own cloud drawing."
- "Clouds: Original / Volumetric on the first screen, from the next map on"; selectable on every device; Automatic turns it on only for the strong class; choosing by hand marks the settings Custom.
- Buffer: half width and height on strong devices, a quarter on older ones. The log reports the clouds' GPU time.
- `src/viewer.mm` is shared with the Mac: new renderer code is under `#if TARGET_OS_IPHONE`, and the Mac must still build.
- Game files never go into the repo or the IPA. Commits use the clone's noreply identity and end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Rulings made while planning

- **Clouds are composited at the sky stage, not after the scene with depth.** The main pass's depth is MTKView's memoryless/multisampled default and nothing samples it today. Drawn right after the sky box, everything later (terrain, scenery, vehicles, water) hides the clouds. Cost: a plane behind a cloud stays visible, as with the original game's flat layer. This replaces the design's "depth-aware upscale" with a plain bilinear one.
- **Flying through a cloud** is done with fog: the CPU samples the same density at the camera and pulls the map's fog in to cloud colour (Task 6).
- **Drift:** the map's speed is in picture widths per second for the flat layer; for the 3D clouds that would be 300 m/s. Volumetric drift is `speed × 400` metres per second (Wake: about 13 m/s). Cost if wrong: clouds slightly too fast or slow; tune on device.
- **Desert Combat Neo** keeps its own clouds in both modes. Original uses alpha blending for every map (all base maps say `BMSourceAlpha`/`BMInvSourceAlpha`).
- **Volumetric clouds draw only in gameplay views** (`gameplay` in `encodeWorld:`); the menu backdrop renderer has its own command queue, so its order against the cloud pass isn't guaranteed.

## Review Focus

1. A map with no `Sky.addCloud`, or a night map: no clouds in either mode, no textures made, one log line saying why (Task 1 test `whoDrawsTheClouds`).
2. A mod map naming a cloud picture it doesn't ship: falls back to `texture/cloud1.dds`; with neither, no clouds (Task 1 test `aMissingPictureFallsBack`).
3. The drawable changes size (resolution scale, rotation): the cloud buffers are remade at the new size and the history is dropped, not stretched (Task 2 test `theBufferFollowsTheScreen`).
4. Desert Combat Neo with its own sky effects: its clouds in both modes, never the volumetric ones (Task 1 test `whoDrawsTheClouds`).
5. The camera at the slab's edges and inside it: density and fog change smoothly; outside a cloud the map's fog is untouched, and cloud fog never reaches farther than the map's own (Task 2 tests `noCloudOutsideTheSlab`, `fogInsideACloud`).

---

### Task 1: Which clouds a map gets

**Files:**
- Create: `src/map_clouds.hpp`
- Test: `tests/map_clouds.cpp`
- Modify: `.github/workflows/ios-spike.yml:53` (add `map_clouds volumetric_clouds` to the test loop)

**Interfaces:**
- Produces: `struct bf::MapCloudLayer {std::string texture; float height=0,tiling=1; float speed[2]={0,0};};`
- Produces: `std::vector<bf::MapCloudLayer> bf::readMapCloudLayers(std::string_view skyAndSun)` — each `Sky.addCloud` starts a layer; `Cloud.setHeight/setTexScale/setSpeed/setTexture` set the newest one; commands are case-insensitive; lines starting with `rem` are ignored; `Cloud.*` before any `Sky.addCloud` is ignored; a texture without an extension gets `.dds`; the texture path is lower-cased.
- Produces: `std::string bf::cloudPicturePath(const bf::MapCloudLayer&, const std::function<bool(const std::string&)>& exists)` — the named picture if it exists, else `texture/cloud1.dds` if it exists, else `""`.
- Produces: `enum class bf::CloudDrawing {None, Original, Volumetric, ModOwn}; bf::CloudDrawing bf::cloudDrawing(bool volumetricChosen,bool mapHasLayer,bool pictureFound,bool night,bool modOwnsClouds)`.

- [ ] **Step 1: Write the failing tests** (same `CHECK`/`RUN` style as `tests/volumetric_clouds.cpp`)

```cpp
static const char* wake="GeometryTemplate.create StandardMesh SkyBox\nSky.initSky\nSky.addCloud\nCloud.setName cloud_0\n"
    "Cloud.setSrcBlend BMSourceAlpha\nCloud.setDstBlend BMInvSourceAlpha\nCloud.setTexScale 8\nCloud.setSpeed -0.03 0.015\n"
    "Cloud.setHeight 3500\nSky.changeOfsCloudHeight 2500\nSky.setCloudFog 0\n";
static void readsWakesLayer(){auto l=bf::readMapCloudLayers(wake);CHECK(l.size()==1);CHECK(l[0].height==3500);CHECK(l[0].tiling==8);
    CHECK(near(l[0].speed[0],-.03f));CHECK(near(l[0].speed[1],.015f));CHECK(l[0].texture.empty());}
static void settingsWithoutAddCloudAreIgnored(){CHECK(bf::readMapCloudLayers("Sky.initSky\nCloud.setHeight 3500\n").empty());}
static void commandsAreCaseInsensitive(){auto l=bf::readMapCloudLayers("sky.ADDCLOUD\ncloud.setheight 2000\nrem Cloud.setHeight 9\n");
    CHECK(l.size()==1&&l[0].height==2000);}
static void eachAddCloudStartsALayer(){auto l=bf::readMapCloudLayers("Sky.addCloud\nCloud.setHeight 1000\nSky.addCloud\nCloud.setHeight 2000\n");
    CHECK(l.size()==2&&l[0].height==1000&&l[1].height==2000);}
static void theTextureNameGetsDds(){CHECK(bf::readMapCloudLayers("Sky.addCloud\nCloud.setTexture Texture/Clouds_Desert\n")[0].texture=="texture/clouds_desert.dds");}
static void aMissingPictureFallsBack(){
    bf::MapCloudLayer l;l.texture="texture/mine.dds";
    auto only=[](std::set<std::string> s){return [s](const std::string& p){return s.count(p)>0;};};
    CHECK(bf::cloudPicturePath(l,only({"texture/mine.dds","texture/cloud1.dds"}))=="texture/mine.dds");
    CHECK(bf::cloudPicturePath(l,only({"texture/cloud1.dds"}))=="texture/cloud1.dds");
    CHECK(bf::cloudPicturePath(l,only({})).empty());
}
static void whoDrawsTheClouds(){using D=bf::CloudDrawing;
    CHECK(bf::cloudDrawing(true,true,true,false,false)==D::Volumetric);
    CHECK(bf::cloudDrawing(false,true,true,false,false)==D::Original);
    CHECK(bf::cloudDrawing(true,false,true,false,false)==D::None);   // the map has no cloud layer
    CHECK(bf::cloudDrawing(true,true,false,false,false)==D::None);   // no picture to read
    CHECK(bf::cloudDrawing(true,true,true,true,false)==D::None);     // night map
    CHECK(bf::cloudDrawing(true,true,true,false,true)==D::ModOwn);   // Desert Combat Neo, both modes
    CHECK(bf::cloudDrawing(false,false,false,false,true)==D::ModOwn);
}
```

- [ ] **Step 2: Run them to see them fail**
Run (WSL, as `scratchpad/clouds-test.sh` does): `g++ -std=c++17 -Wall -Wextra -I../menu -Isrc tests/map_clouds.cpp -o /tmp/mc && /tmp/mc`
Expected: compile error, `map_clouds.hpp` not found.

- [ ] **Step 3: Implement `src/map_clouds.hpp`** with the interfaces above (header-only, `#pragma once`, no simd).

- [ ] **Step 4: Run them to see them pass**
Expected: `map cloud tests passed`.

- [ ] **Step 5: Commit** — `git add src/map_clouds.hpp tests/map_clouds.cpp .github/workflows/ios-spike.yml && git commit -m "Clouds: which cloud layers a map has, and who draws them"`

### Task 2: The cloud field on the CPU

**Files:**
- Create: `src/cloud_field.hpp`
- Modify: `src/volumetric_clouds.inc` (add two functions), `tests/volumetric_clouds.cpp` (include `cloud_field.hpp` instead of its own namespace block; `using namespace bf::clouds;`)
- Test: `tests/cloud_field.cpp`; add `cloud_field` to the CI loop

**Interfaces:**
- Consumes: Task 1's `MapCloudLayer`; `cloudHills`, `cloudStretch` (`src/cloud_coverage.hpp`); the `.inc` maths.
- Produces, in `src/volumetric_clouds.inc`:
  - `inline float cloudClearMask(float noise,float share)` — `cloudSmooth(cloudSaturate((noise-(share-.12f))/.24f))`.
  - `inline float cloudPointDensity(float hill,float clearNoise,float share,float shape,float detail,float h)` — `cloudDensity(hill*cloudClearMask(clearNoise,share),shape,detail,h)`.
- Produces, in `src/cloud_field.hpp` (namespace `bf`; the C++ copy of the `.inc` lives in `bf::clouds`, with `cloudVec2/cloudVec3` over `simd::float2/float3`, exactly as `tests/volumetric_clouds.cpp` does today):
  - `struct VolumetricCloudLook` with `static constexpr` members holding the Global Constraints' numbers: `tileScale=2, grow=10, blur=13` (pixels of 256), `clearShare=.3f, clearPeriod=60000, thickness=1375, below=275, shapePeriod=2214, detailPeriod=474, extinction=.015f, fadeStart=10000, fadeEnd=60000, driftPerSpeed=400, noiseCells=8`, `noiseSize=64`.
  - `struct CloudField {int pictureSize=0,noiseSize=0; std::vector<float> hills,noise; float height=0,tile=1,driftX=0,driftZ=0,clearShare=VolumetricCloudLook::clearShare; float bottom() const; float top() const; float densityAt(float x,float y,float z,float time) const; static CloudField make(const std::vector<float>& alpha,int pictureSize,const MapCloudLayer&,int noiseSize=VolumetricCloudLook::noiseSize,const std::function<void(int,const std::function<void(int)>&)>& forEach={});};` — `make` grows and blurs the alpha (`grow`/`blur` scaled by `pictureSize/256`), fills the noise slice by slice through `forEach` (serial when empty) with `fillCloudNoiseSlice`, then `cloudStretch`es it; `tile=tileScale*12*height/tiling`; `drift=speed*driftPerSpeed` metres per second. `densityAt` moves the point back by `drift*time`, samples the hills bilinearly (wrapping, `uv=xz/tile`), the noise trilinearly (wrapping) at `p/shapePeriod`, `p/detailPeriod+(.31,.17,.53)` and `(x/clearPeriod,.37,z/clearPeriod)`, and returns `cloudPointDensity(...)` with `h=(y-bottom())/thickness`.
  - `void fillCloudNoiseSlice(std::vector<float>& noise,int n,int z)` — `cloudBillow` at texel centres, `cells=noiseCells`.
  - `struct CloudBuffer {int width,height,steps;}; CloudBuffer cloudBuffer(int drawableWidth,int drawableHeight,bool strong)` — half (48 steps) or quarter (32 steps), never below 1 pixel.
  - `struct CloudFogValues {float start,end,r,g,b;}; CloudFogValues fogInsideCloud(CloudFogValues map,float inside,const float cloud[3])` — `inside` 0 returns `map`; towards 1 the start goes to 0, the end to `min(map.end,60)`, the colour to `cloud`; the end never exceeds `map.end`.

- [ ] **Step 1: Write the failing tests** in `tests/cloud_field.cpp`

```cpp
static bf::MapCloudLayer wakeLayer(){bf::MapCloudLayer l;l.height=3500;l.tiling=8;l.speed[0]=-.03f;l.speed[1]=.015f;return l;}
static std::vector<float> onePatch(){std::vector<float> a(256*256,0.f);for(int y=100;y<140;++y)for(int x=100;x<140;++x)a[y*256+x]=1;return a;}
static const auto field=bf::CloudField::make(onePatch(),256,wakeLayer(),16); // small noise keeps the test quick
static float atTexel(float px){return px/256*field.tile;}
static void theChosenNumbers(){CHECK(near(field.tile,10500,.5f));CHECK(near(field.bottom(),3225));CHECK(near(field.top(),4600));
    CHECK(near(field.driftX,-12));CHECK(near(field.driftZ,6));}
static void noCloudOutsideTheSlab(){const float c=atTexel(120);
    CHECK(field.densityAt(c,3200,c,0)==0);CHECK(field.densityAt(c,4601,c,0)==0);}
static void aPatchMakesACloud(){const float c=atTexel(120);auto open=field;open.clearShare=0;float most=0; // no clear stretch over it by chance
    for(float y=3300;y<4500;y+=25)for(float d=-200;d<=200;d+=100)most=std::max(most,open.densityAt(c+d,y,c-d,0));CHECK(most>0);}
static void farFromThePatchThereIsNone(){const float f=atTexel(10);for(float y=3250;y<4600;y+=50)CHECK(field.densityAt(f,y,f,0)==0);}
static void theCloudsDrift(){const float c=atTexel(120);
    for(float y=3400;y<4400;y+=200)CHECK(near(field.densityAt(c,y,c,100),field.densityAt(c+12*100,y,c-6*100,0),1e-4f));}
static void theBufferFollowsTheScreen(){auto s=bf::cloudBuffer(2796,1290,true);CHECK(s.width==1398&&s.height==645&&s.steps==48);
    s=bf::cloudBuffer(2224,1668,false);CHECK(s.width==556&&s.height==417&&s.steps==32);s=bf::cloudBuffer(3,3,false);CHECK(s.width==1&&s.height==1);}
static void fogInsideACloud(){const bf::CloudFogValues map{75,450,.7f,.7f,.8f};const float white[3]={.9f,.9f,.9f};
    auto f=bf::fogInsideCloud(map,0,white);CHECK(f.start==75&&f.end==450&&f.r==.7f);
    f=bf::fogInsideCloud(map,1,white);CHECK(f.start==0&&f.end<=60&&near(f.r,.9f));
    f=bf::fogInsideCloud({0,40,0,0,0},1,white);CHECK(f.end<=40);
    const float half=bf::fogInsideCloud(map,.5f,white).end;CHECK(half<450&&half>60);}
```

Add to `tests/volumetric_clouds.cpp`: `static void theClearStretchesRemoveCloud(){CHECK(cloudPointDensity(1,0,.3f,.5f,.5f,.5f)==0);CHECK(cloudPointDensity(1,1,.3f,.5f,.5f,.5f)>0);CHECK(cloudPointDensity(1,1,0,.5f,.5f,.5f)==cloudDensity(1,.5f,.5f,.5f));}`

- [ ] **Step 2: Run both to see them fail** — Expected: compile errors (`cloud_field.hpp`, `cloudPointDensity` missing).
- [ ] **Step 3: Implement** the `.inc` additions and `src/cloud_field.hpp`.
- [ ] **Step 4: Run both to see them pass** — Expected: `cloud field tests passed`, `volumetric cloud tests passed`. Re-run `menu/cloudpreview.sh wake` once to confirm the preview tool still builds against the moved C++ inclusion (it includes the `.inc` itself; adjust it to include `cloud_field.hpp` if names clash).
- [ ] **Step 5: Commit** — `"Clouds: the cloud field on the CPU, with the look the user chose"`

### Task 3: The Clouds setting

**Files:**
- Modify: `ios/device_graphics.hpp` (around line 37), `tests/device_graphics.cpp`, `ios/app.mm` (near 89 and `applyAutomaticGraphics` 123-135), `ios/platform.h:28`, `ios/setup_view.mm` (136, 159, `showSavedGraphics` 81-89)

**Interfaces:**
- Produces: `choices.volumetricClouds` (bool, `deviceClass(device)==DeviceClass::Strong`); settings key `iosClouds` (0 Original, 1 Volumetric); `bool openbf42VolumetricClouds()` = `savedChoice(@"iosClouds",0,2)==1`, declared in `ios/platform.h`.

- [ ] **Step 1: Failing test** in `tests/device_graphics.cpp`, beside the water checks: the strong class gets `volumetricClouds==true`, every other class `false`.
- [ ] **Step 2: Run it** (the CI device-graphics test command, or WSL with the stand-in headers) — Expected: FAIL, no member `volumetricClouds`.
- [ ] **Step 3: Implement**: the choice; `applyAutomaticGraphics` writes `iosClouds`; the row `[self setting:@"Clouds (from the next map)" control:clouds]` right after Water, built with `[self choice:@[@"Original",@"Volumetric"] key:@"iosClouds" fallback:0]`; `save:` marks Custom for it as for water; it joins `showSavedGraphics`' array.
- [ ] **Step 4: Run it** — Expected: device graphics tests pass.
- [ ] **Step 5: Commit** — `"Clouds: the Original / Volumetric setting, Automatic on strong devices"`

### Task 4: Original: the map's own cloud layer

**Files:**
- Create: `src/volumetric_clouds_draw.inc` (Renderer methods; `#include`d into `@implementation Renderer` beside `mod_sky_draw.inc`, viewer.mm:4477, inside `#if TARGET_OS_IPHONE`)
- Modify: `src/viewer.mm` — ivars near 1102; per-map load in `initWithTerrain:` after the sky setup (~2049); the sky stage at 4830.

**Interfaces:**
- Consumes: Task 1 (`readMapCloudLayers`, `cloudPicturePath`, `cloudDrawing`), Task 3 (`openbf42VolumetricClouds`).
- Produces (ivars): `bf::CloudDrawing mapCloudDrawing; bf::MapCloudLayer mapCloudLayer; id<MTLTexture> mapCloudTexture;` and methods `- (void)loadMapClouds:(bf::Vfs&)assets prefix:(const std::string&)prefix` and `- (void)drawMapClouds:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj`.

- [ ] **Step 1:** `loadMapClouds` reads `<prefix>/init/skyandsun.con` (absent file: no layers), takes the first layer, finds the picture with `cloudPicturePath(layer,[&](auto& p){return assets.contains(p);})`, decides `cloudDrawing(openbf42VolumetricClouds(),!layers.empty(),!path.empty(),night.has_value(),cloudTexture!=nil)` and, for Original, uploads the picture with the `retailTexture`/`texture` helper into `mapCloudTexture`. It logs one line: `[clouds] <map>: none (no cloud layer|night map|no picture) | original <path> | volumetric <path> | mod's own`.
- [ ] **Step 2:** `drawMapClouds` reuses `cloudPipeline`, `CloudFrame` and the frame maths of `drawModClouds`/`skyLayerAt` (`src/mod_sky_draw.inc:33-47`) with `mapCloudLayer` and opacity 1, binding `mapCloudTexture`. It does not touch `modSky` or `cloudTexture` (the optics use them).
- [ ] **Step 3:** At viewer.mm:4830, draw `drawMapClouds` when `mapCloudDrawing==bf::CloudDrawing::Original&&immersion<1` (the existing Desert Combat branch stays as it is).
- [ ] **Step 4: Build check** — push the branch and run `gh workflow run ios-spike.yml --repo luccawulf/openbf42-client --ref ios-clouds`; wait with `scratchpad/hdbuild/wait.sh <run>`. Expected: compile success on iOS and the Mac target, all tests pass.
- [ ] **Step 5: Commit** — `"Clouds: Original draws the map's own flat cloud layer"`

### Task 5: Volumetric: the cloud pass and the composite

**Files:**
- Create: `src/volumetric_clouds_shaders.inc` (`R"METAL(...)METAL"` like `mod_sky_shaders.inc`)
- Modify: `src/viewer.mm` — shader string near 628-635 (add `cloudVec2/cloudVec3` Metal helpers, the `OPENBF42_VOLUMETRIC_CLOUDS` include, then `volumetric_clouds_shaders.inc`); two pipelines beside `cloudPipeline` (~1489); `skyZenith` also computed when `mapCloudDrawing==bf::CloudDrawing::Volumetric` (2050-2064); the sky stage at 4830; `src/volumetric_clouds_draw.inc`; `ios/app.mm` (a `openbf42CloudGpu(double)` total printed in the `[frame]` line, 1028-1041); `tests/compile_shaders.mm:25` (add `cloudScreenVertex`, `cloudMarchFragment`, `cloudCompositeFragment`).

**Interfaces:**
- Consumes: Task 2 (`CloudField::make`, `VolumetricCloudLook`, `cloudBuffer`), Task 4 (`mapCloudDrawing`, `loadMapClouds`).
- Produces (shader): `struct CloudMarchFrame {float4 right,up,forward,eye,prevRight,prevUp,prevForward,sun,sunColour,ambient,slab,coverage,noise;};` — `right/up/forward` as in `drawModClouds` (`.w` of forward = steps), `eye.xyz` world position, `eye.w` time (`surfaceState.x`); `prev*` the last frame's basis, `prevForward.w` the new-sample weight (1 after a reset); `sun.xyz` towards the sun, `sun.w` extinction; `sunColour.rgb=diffuse*1.15`, `sunColour.w` frame index; `ambient.rgb=(skyZenith*.6+fog.color*.4)*.9+lighting.ambient*.3`; `slab=(bottom,top,fadeStart,fadeEnd)`; `coverage=(tile,driftX,driftZ,clearShare)`; `noise=(shapePeriod,detailPeriod,clearPeriod,thickness)`. C++ mirrors it with `simd::float4` and a `static_assert(sizeof==13*16)`.
- Produces (Metal functions): `cloudScreenVertex` (full-screen triangle with the ray, like `cloudVertex`), `cloudMarchFragment(..., texture2d<float> hills [[texture(0)]], texture3d<float> noise [[texture(1)]], texture2d<float> history [[texture(2)]])` and `cloudCompositeFragment(..., texture2d<float> clouds [[texture(0)]])`, with constexpr linear samplers (repeat for hills and noise, clamp for history and composite).
- Produces (methods): `- (void)loadVolumetricClouds:(bf::Vfs&)assets picture:(const std::string&)path` (called by `loadMapClouds` for Volumetric) and `- (void)drawVolumetricClouds:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj width:(float)w height:(float)h`.

- [ ] **Step 1: Shader.** `cloudMarchFragment` per pixel: `cloudSlabSpan(eye.y,ray.y,bottom,top,fadeEnd)`; steps from `forward.w` with a jittered start (`cloudHash(pixel.x,pixel.y,frame,4096)`); at each point the same sampling as `CloudField::densityAt` (hills at `(xz-drift*time)/tile`, noise at the three periods, `cloudPointDensity`); skip the noise when the hill is 0; four growing light steps of `thickness/10×j` with detail 0.5; light `sunColour*(cloudSunlight(depth*ext,d)*cloudPhase(dot(ray,sun))+cloudMultipleScatter(depth*ext))+ambient*(.7+.3h)`; stop below 0.02 transmittance; `cloudShoulder` on the un-premultiplied colour; `cloudHorizonFade(entry,fadeStart,fadeEnd)`. Output `(premultiplied light, transmittance)`, blended with the history sampled where this ray pointed in the previous basis (weight `prevForward.w`; 1 where that falls off screen). `cloudCompositeFragment` returns the bilinear sample; its pipeline blends `rgb = src + dst × srcAlpha` (`One`, `SourceAlpha`), alpha untouched, depth test Always without writing (`skyDepthState`), sample count and formats as `cloudPipeline`.
- [ ] **Step 2: Per map.** `loadVolumetricClouds` decodes the picture's alpha, calls `CloudField::make` with `dispatch_apply` as `forEach`, keeps the field for Task 6, uploads `hills` as `R16Float` (picture size²) and `noise` as a 64³ `R8Unorm` 3D texture, and logs `[clouds] volumetric: noise made in %.0f ms, buffer %s`.
- [ ] **Step 3: Per frame.** In `drawVolumetricClouds`: size two `RGBA16Float` targets (`ShaderRead|RenderTarget`) with `cloudBuffer(w,h,strong)`, where `strong` is `deviceClass(device)==DeviceClass::Strong` from `ios/device_graphics.hpp`, remaking them and resetting the history when the size changes; fill `CloudMarchFrame` (new-sample weight 1 after a reset, 0.5 while the eye is inside the slab, else 0.15); encode the march into the write target on a new command buffer from the renderer's `queue`, add a completed handler calling `openbf42CloudGpu(GPUEndTime-GPUStartTime)`, commit it (it runs before the frame's buffer, which commits later), swap the targets, then draw `cloudCompositeFragment` on `enc` and restore `pipeline`/`depthState`. Call it at viewer.mm:4830 when `mapCloudDrawing==bf::CloudDrawing::Volumetric&&gameplay&&immersion<1`.
- [ ] **Step 4: Build check** — first read how `ios-spike.yml:78` extracts the shader text, and make sure it takes in `volumetric_clouds.inc` and `volumetric_clouds_shaders.inc` the way it takes in `enhanced_water.inc` and `mod_sky_shaders.inc`. Then CI run as in Task 4. Expected: success, including the shader compile check with the three new functions.
- [ ] **Step 5: Commit** — `"Clouds: Volumetric, ray-marched at reduced size with temporal accumulation"`

### Task 6: Flying through a cloud

**Files:** Modify `src/volumetric_clouds_draw.inc`, `src/viewer.mm:4788-4789` (fog range and colour).

**Interfaces:** Consumes Task 2's `CloudField::densityAt` and `fogInsideCloud`; Task 5's kept field.

- [ ] **Step 1:** Each frame with Volumetric, `inside` eases (time constant 0.2 s) towards `saturate(field.densityAt(eye,time)*2)`; when above 0, `fogInsideCloud` replaces the start, end and colour sent at 4788-4789 (cloud colour: `cloudShoulder` of `ambient+sunColour*.45` per channel), and fog is enabled for it even if the map's is off.
- [ ] **Step 2: Build check** (CI) — Expected: success.
- [ ] **Step 3: Commit** — `"Clouds: flying into a cloud fills the view with it"`

### Task 7: 0.11.0

**Files:** `ios/Info.plist:9-10` (0.11.0, 16); the session's install-guide script for the "New in 0.11.0" notes.

- [ ] **Step 1:** Bump the version; push; CI run. Expected: success, every test listed above passes.
- [ ] **Step 2:** Guide notes: the Clouds row; Automatic picks Volumetric only on strong devices, so the iPad Pro needs it chosen by hand; what to report: the `[clouds]` load line, `clouds x.x ms` in `[frame]`, the frame rate on Wake and Midway, flying into a cloud.
- [ ] **Step 3: Commit** — `"0.11.0: volumetric clouds"`
