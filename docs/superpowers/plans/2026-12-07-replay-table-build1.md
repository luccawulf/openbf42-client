# Replay Table part 2, build 1: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The replay map stays level and can be moved, turned and resized; it shows the level's buildings and trees, flags with names, and textured water.

**Architecture:** A header-only C++ merger (`src/replay_statics.hpp`) bakes static mesh parts into per-texture batches in table metres. The bridge loads the level's `Scene`, feeds the merger, decodes textures, and hands batches to Swift. Swift draws one entity per batch and replaces the gestures.

**Tech Stack:** C++17, Objective-C++, Swift / RealityKit / SwiftUI on visionOS 26.

**Spec:** `docs/superpowers/specs/2026-12-07-replay-table-models-design.md`

## Global Constraints

- Nothing from the game in the repo or the IPA; all read from `Documents/Data` on the headset.
- visionOS-only app code; the iOS build unchanged.
- Version 0.22.3, build 40.
- Commits: 285139540+luccawulf@users.noreply.github.com, ending `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. LF line endings (Python edits use `newline=''`).

## Review Focus

1. A mesh part whose texture is missing or fails to decode: drawn untextured (grey), not dropped and no crash.
2. Mirrored geometry: after the z flip every triangle's winding is reversed, so buildings are not inside out (test `winding_reversed`).
3. A static with non-uniform scale: normals stay unit length (test `normals_normalised`).
4. A map with thousands of statics (El Alamein: 1,088 instances, 250k triangles): load time and memory logged; no per-frame cost.
5. A gesture that starts on a building or a marker still moves, turns or scales the table (collision on the whole table, not per entity).

---

### Task 1: Static batch merger

**Files:** Create `src/replay_statics.hpp`, `tests/replay_statics.cpp`; add `replay_statics` to the CI test list.

**Interfaces (produces):**
```cpp
namespace bf::replay {
struct BatchKey { std::string texture; bool alphaTest=false; float alphaRef=0.5f; bool twoSided=false; bool transparent=false;
                  bool operator<(const BatchKey&) const; };
struct StaticBatch { BatchKey key; std::vector<float> positions, normals, uvs; std::vector<uint32_t> indices; };
struct TableFrame { float half=0, base=0; };   // table metres: (x-half, y-base, -(z-half))
struct VertexIn { float px,py,pz, nx,ny,nz, u,v; };
// matrix: column-major 4x4 (m[c*4+r]), BF world. Appends the part to batches[key].
void addStaticPart(std::map<BatchKey,StaticBatch>& batches,const BatchKey& key,const std::vector<VertexIn>& vertices,
                   const std::vector<uint32_t>& indices,const float (&matrix)[16],const TableFrame& frame);
}
```
- [ ] Step 1: tests `two_instances_one_batch` (same key, two matrices → one batch, 2× vertices, second instance's indices offset), `table_frame` (vertex (10,5,20) with identity, half 512, base 2 → (−502, 3, 492)), `winding_reversed` (indices 0,1,2 → 0,2,1), `normals_normalised` (scale 2,1,1 → unit normals, z negated), `translation_applied`, `keys_split_batches` (alphaTest differs → two batches), `bad_index_skipped` (an index ≥ vertex count drops that triangle).
- [ ] Step 2: run `g++ -std=c++17 -Wall -Wextra -Isrc tests/replay_statics.cpp -o build/replay_statics` → fails (header missing).
- [ ] Step 3: implement.
- [ ] Step 4: run → `replay_statics: all passed`.
- [ ] Step 5: commit.

### Task 2: Bridge: statics, textures, water, flag names

**Files:** `ios/replay_bridge.h`, `ios/replay_bridge.mm`.

**Interfaces (produces):**
```c
typedef struct {uint32_t vertexCount,indexCount;int32_t texture,alphaTest,twoSided,transparent;float alphaRef;} OBRBatchInfo;
int openbf42ReplayMapBatchCount(const OBRMap*);
void openbf42ReplayMapBatchInfo(const OBRMap*,int batch,OBRBatchInfo*);
const float* openbf42ReplayMapBatchPositions(const OBRMap*,int batch);  // 3 per vertex, table metres
const float* openbf42ReplayMapBatchNormals(const OBRMap*,int batch);    // 3 per vertex
const float* openbf42ReplayMapBatchUVs(const OBRMap*,int batch);        // 2 per vertex
const uint32_t* openbf42ReplayMapBatchIndices(const OBRMap*,int batch);
int openbf42ReplayMapTextureCount(const OBRMap*);
const uint8_t* openbf42ReplayMapTexture(const OBRMap*,int texture,uint32_t* width,uint32_t* height); // RGBA
const uint8_t* openbf42ReplayMapWaterTexture(const OBRMap*,uint32_t* width,uint32_t* height);      // NULL if none
void openbf42ReplayMapWaterLook(const OBRMap*,float* tile,float rgb[3]);
// OBRFlag gains uint32_t id (first field kept); names by id:
const char* openbf42ReplayFlagName(const OBRReplay*,uint32_t id);
```
- `Scene::load(assets, terrain.prefix, &terrain)` inside a try: a failure logs and leaves the map without statics. Skip `moving` and `bfvForest` instances. Texture index by path; decode with `decodeDDS(bytes, 512)`, `.tga` with `decodeMenuTGA`; a failed texture → index −1. Water: `WaterAppearance::load(assets.text(prefix+"/init.con"))`, `resolveTextures`, decode `layer1` at 256; tint = `deep`; tile = `tile1`.
- Log `[replay] statics: N instances, B batches, T triangles, X textures (Y MB)`.
- [ ] Step 1: write; [ ] Step 2: commit (compiled by CI).

### Task 3: Swift: buildings, water, flags with names, handling, side views

**Files:** `ios/vision_replay.swift`, `ios/Info.plist` (0.22.3 / 40).

- Entities: `stage` (fixed, added to the RealityView) → `root` (position in the room, starts at (0, 0.85, −0.9)) → `pivot` (yaw, scale) → `world` (fit scale).
- Statics: one `ModelEntity` per batch; `PhysicallyBasedMaterial` with base colour texture, roughness 1, metallic 0; `opacityThreshold = alphaRef` when alpha-tested; `faceCulling = .none` when two-sided; untextured → grey. Textures made once per index.
- Water: base colour texture tiled by `tile` (uv × worldSize / tile), tint from the water look, blending transparent 0.7.
- Flags: pole cylinder 70 m (r 2.5) and a 40 × 26 m cloth box (0.6 m thick) at the top, team colour; names as RealityView attachments with `BillboardComponent`, children of `root`, placed each frame above their pole (via `world.convert(position:to:)`).
- Gestures on the world entity (collision box covering the whole table): one-hand `DragGesture` → root.position = start + (location − startLocation), both converted to `stage`; `RotateGesture3D(constrainedToAxis: .y)` → yaw = start + angle (2·atan2(imag.y, real)); `MagnifyGesture` → scale 0.3…8. No tilt, no tap.
- Buttons: "From the south" yaw 0, "west" +90°, "north" 180°, "east" −90°; yaw eases toward the target over ~0.4 s in `tick`. Recenter: root back to (0, 0.85, −0.9), yaw 0, scale 1.
- [ ] Step 1: write; [ ] Step 2: commit.

### Task 4: Review, push, CI, IPA

- [ ] Whole-branch review of these changes; fix Critical/Important.
- [ ] Push `vision-replay`; CI green; IPA to `ios-build/OpenBF42Vision-0.22.3.ipa`.
