# Replay Table, first slice: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Replays button in the OpenBF42 Vision Pro app opens a volume showing one BattleView recording over the real terrain, which you can orbit, zoom and scrub.

**Architecture:** A header-only C++ reader turns the NDJSON recording into a timeline with an interpolating `stateAt(t)`. A small C bridge (`ios/replay_bridge.*`) loads the terrain from the imported game data and exposes the reader to Swift. `ios/vision_replay.swift` is the SwiftUI/RealityKit volume, its picker and its timeline ornament.

**Tech Stack:** C++17 (engine, g++ and Apple clang), Objective-C++ bridge, Swift 6 / SwiftUI / RealityKit (visionOS 26), GitHub Actions macOS runner.

**Spec:** `docs/superpowers/specs/2026-12-07-vision-replay-design.md`

## Global Constraints

- No game files or anything derived from them in the repo or IPA; terrain is built on the device from `Documents/Data`.
- Skandia's server: one list request per open of the picker, one download per recording, cached in `Caches/replays/<slug>.ndjson`.
- The iOS build and the game on the headset behave as before. All new app code is `#if TARGET_OS_VISION` / xros-only in the Makefile.
- Credit "Replays: BattleView by Skandia (bfstats.io, MIT)" in the app, `THIRD_PARTY.md` and README.
- Version 0.22.0 (build 37).
- Commits: author email 285139540+luccawulf@users.noreply.github.com, ending with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. A player whose `root`/`vehicle` object was never seen: not drawn, no crash (test: `unseen_object_not_drawn`).
2. Net id reused after `d`: the new life does not interpolate from the old one (test: `reused_id_new_life`).
3. A long gap between `s` samples: the object holds still, then moves in the last period (test: `gap_holds_then_moves`).
4. A truncated last line or garbage line (a download cut short): skipped, the rest plays (test: `bad_lines_skipped`).
5. A recording whose map or mod is not on the device: the picker marks it and opening it shows a message, not a crash (bridge returns an error string; checked on device).

---

### Task 1: Recording reader

**Files:**
- Create: `src/replay_json.hpp` — minimal JSON value + parser (null, bool, number, string with `\uXXXX`, array, object). `bool parseJson(std::string_view, JsonValue&)`; no exceptions on bad input.
- Create: `src/replay_recording.hpp` — `namespace bf::replay`.
- Create: `tests/replay_reader.cpp` — fixture written inline as a string.
- Modify: `.github/workflows/ios-spike.yml` — add `replay_reader` to the `for test in …` list; add `vision-replay` to `push.branches`.

**Interfaces (produces):**
```cpp
namespace bf::replay {
struct Pose { float x,y,z, qx,qy,qz,qw; };
enum class Kind : int { Soldier=0, Ground=1, Air=2, Sea=3 };
struct Marker { uint32_t object; Pose pose; int team; Kind kind; int pid; bool occupied; };
struct Flag { uint32_t id; std::string name; float x,y,z; int team; };
struct Shot { double t; int pid; float x,y,z, dx,dy,dz; };
struct Header { int version=0; double hz=10; std::string game="bf1942", mod, level, mode; double duration=0; };
class Recording {
public:
    static Recording parse(std::string_view ndjson);   // never throws on bad lines
    const Header& header() const;
    std::vector<Marker> markersAt(double t) const;     // see rules below
    std::vector<Flag> flagsAt(double t) const;
    std::pair<int,int> ticketsAt(double t) const;      // {-1,-1} before any tk
    std::vector<Shot> shotsBetween(double t0,double t1) const;
    std::string playerName(int pid) const;             // "" when unknown
    size_t skippedLines() const;
};
Kind kindForTemplate(std::string_view tmpl, bool wasOnFootObject);
}
```
Rules: `level` is the last path element of `setLevel.level` without slashes (`bf1942/levels/gazala/` → `gazala`); `mod` from `serverInfo.mod`, else the level path's first element. Duration = last `t` seen. Object lives: `o` opens a life for `id` (closing any open one); `d` closes it; `s` entries go to the open life (opening one with unknown template if none). Pose at t inside a life: before the first sample → not present; after the last → last pose; between samples a,b with `b.t-a.t > 2.5/hz` → a's pose until `b.t-1/hz`, then lerp/slerp over the last period; otherwise lerp position, slerp (shortest arc) rotation. Players: the latest `p` row per pid at t gives team, vehicle, root; `destroyPlayer` removes the pid until a later `p`. Drawn markers: for each player, the object `root` if its life has a pose at t, else `vehicle`, else none; markers keyed by object so two players in one hull give one marker (lowest pid's team). Plus every object that was ever a non-on-foot root and has a pose at t but no player: `occupied=false`, `team=0`. `wasOnFootObject` = the object was ever a `p` row with `vehicle==root`. `kindForTemplate`: Soldier if `wasOnFootObject` or name contains "soldier"; Air if it contains any of bf109, spitfire, mustang, p51, zero, corsair, stuka, b17, ju88, il2, yak, lancaster, mosquito, mitchell, b25, aichi, kate, val, betty, sbd, dauntless, avenger, me262, ho229, fw190, a6m, plane, heli, uh1, mig, f4; Sea if it contains carrier, destroyer, sub, uboat, lcvp, higgins, boat, ship, yamato, battleship, landing, pt; else Ground (all case-insensitive). Flags: `cp` with `pos` defines, later `cp` with only `id`,`team` updates. Shots from `k:"f"` (`p`, `d`). Names from `createPlayer`.

- [ ] **Step 1:** Write `tests/replay_reader.cpp` with an inline fixture (header hz 10, setLevel gazala, two createPlayers, `o`/`s` for a soldier, a jeep, a reused id, a gap, a `cp` pair, `tk`, an `f`, a bad line and a truncated last line) and tests: `header_level_mod_duration`, `lerp_between_samples` (t=1.05 between x=0@1.0 and x=10@1.1 → x≈5), `gap_holds_then_moves` (samples at 1.0 and 5.0 → at 3.0 x equals first, at 4.95 between), `reused_id_new_life` (after d+o at 6.0, at 6.05 no interpolation from old pose), `unseen_object_not_drawn`, `player_in_vehicle_uses_root` (p row vehicle≠root → marker at root, kind Ground, occupied), `empty_vehicle_grey` (after exit, team 0, occupied false), `flags_change_team`, `tickets_at`, `shots_between`, `bad_lines_skipped` (skippedLines()==2 and the rest plays), `kind_for_template`.
- [ ] **Step 2:** `g++ -std=c++17 -Wall -Wextra -Isrc tests/replay_reader.cpp -o build/replay_reader` fails (headers missing).
- [ ] **Step 3:** Implement `src/replay_json.hpp` and `src/replay_recording.hpp`.
- [ ] **Step 4:** Build and run; expected output ends `replay_reader: all passed`, exit 0, no warnings.
- [ ] **Step 5:** Commit.

### Task 2: C bridge (terrain and recording for Swift)

**Files:**
- Create: `ios/replay_bridge.h` (plain C, included by `ios/vision_bridge.h`), `ios/replay_bridge.mm` (compiled into the shell on xros only).

**Interfaces (produces):**
```c
typedef struct OBRMap OBRMap; typedef struct OBRReplay OBRReplay;
typedef struct { uint32_t side; float worldSize, waterLevel, minHeight, maxHeight; uint32_t atlasSide; } OBRMapInfo;
typedef struct { float x,y,z,qx,qy,qz,qw; int32_t team, kind, pid, occupied; uint32_t object; } OBRMarker;
typedef struct { float x,y,z; int32_t team; } OBRFlag;
typedef struct { float x,y,z,dx,dy,dz; double t; } OBRShot;
int openbf42ReplayMapAvailable(const char* mod, const char* level);       // 1 when the level archive is installed
OBRMap* openbf42ReplayLoadMap(const char* mod, const char* level, uint32_t gridSide, char* error, int errorSize);
void openbf42ReplayMapInfo(const OBRMap*, OBRMapInfo*);
const float* openbf42ReplayMapHeights(const OBRMap*);   // gridSide², row-major by z, metres
const uint8_t* openbf42ReplayMapAtlas(const OBRMap*);   // atlasSide² RGBA, row 0 = z 0
void openbf42ReplayFreeMap(OBRMap*);
OBRReplay* openbf42ReplayOpen(const char* path, char* error, int errorSize);
double openbf42ReplayDuration(const OBRReplay*);
const char* openbf42ReplayLevel(const OBRReplay*); const char* openbf42ReplayMod(const OBRReplay*);
int openbf42ReplayMarkers(const OBRReplay*, double t, OBRMarker* out, int max);
int openbf42ReplayFlags(const OBRReplay*, double t, OBRFlag* out, int max);
void openbf42ReplayTickets(const OBRReplay*, double t, int* team1, int* team2);
int openbf42ReplayShots(const OBRReplay*, double t0, double t1, OBRShot* out, int max);
void openbf42ReplayFree(OBRReplay*);
```
Map: data dir = `Documents/Data`; mod id matched case-insensitively against `GameModCatalog::discover(...).mods()` ids, `"bf1942"` falling back to `"BF1942"`; level archive from `activation.levelArchives()` by canonical stem; `mountLevel`, `Terrain::load(vfs, level)`, `textureAtlas(vfs)` downsized by box filter to ≤2048; heights resampled bilinearly (`heightAt`) to `gridSide`². All exceptions become the error string. The bridge is compile-checked by CI only.

- [ ] **Step 1:** Write both files.
- [ ] **Step 2:** Makefile: on xros add `$(OUT)/replay_bridge.o` to `SHELL_OBJECTS` with the `.mm` rule (`-fobjc-arc`).
- [ ] **Step 3:** Commit.

### Task 3: The volume (Swift)

**Files:**
- Create: `ios/vision_replay.swift` (module `OpenBF42Surround`, compiled with `vision_surround.swift` in one `swiftc -wmo` call into `$(OUT)/vision_swift.o`, replacing `vision_surround_swift.o`).
- Modify: `ios/vision_bridge.h` — `#include "replay_bridge.h"`.

**Interfaces:** `@_cdecl("openbf42OpenReplays") public func openbf42OpenReplays()` opens `WindowGroup(id: "replays")` with `.windowStyle(.volumetric)`, `.defaultSize(width: 1.2, height: 0.6, depth: 1.2, in: .meters)` via `UISceneSessionActivationRequest(hostingDelegateClass: OpenBF42ReplayScene.self, id: "replays")`.

Contents: `ReplayPicker` (list API pages 1–3, rows: title, map, mod, length, players, "map not installed" when `openbf42ReplayMapAvailable` is 0; tap → download to cache with progress → load on a background task); `ReplayTable` (RealityView: root entity scaled `0.9 m / worldSize`, centred; terrain `MeshResource` from a 256² grid with `x = bfx - ws/2`, `z = -(bfz - ws/2)`, `u = bfx/ws`, `v = 1 - bfz/ws` (RealityKit's v runs bottom-up; flip if the device test shows the texture mirrored), `UnlitMaterial` with the atlas; water `ModelEntity` plane at the water level, blue 0.45 alpha; markers pooled: soldier capsule radius 6 m height 14 m, ground box 14×8×20 m, air cone-ish box 24×4×24 m, sea box 20×10×60 m, teams 1 red `#D9483B`, 2 blue `#3B7BD9`, empty grey; rotation `(−qx, −qy, qz, qw)`; flags: cylinder pole 60 m + disc coloured by team (neutral white); shots: thin box 40 m along `d`, shown 0.3 s); gestures: `DragGesture` on the root → yaw (horizontal) and tilt clamped 0…75° (vertical); `MagnifyGesture` → scale 1…8; Recenter button; an `update` closure driven by a `TimelineView`/`SceneEvents.Update` sampling `markersAt(playhead)`. Ornament (`.ornament(attachmentAnchor: .scene(.bottom))`): title, play/pause, slider 0…duration, speed picker 1×/4×/16×, clock mm:ss, tickets, credit line.

- [ ] **Step 1:** Write the Swift file and bridge include.
- [ ] **Step 2:** Makefile: one `-wmo` swiftc rule for both Swift files.
- [ ] **Step 3:** Commit.

### Task 4: Wiring, credits, version, CI

**Files:** `ios/setup_view.h`/`.mm` (`SetupActionReplays`, button "Replays…" added only `#if TARGET_OS_VISION`, enabled like Play), `ios/app.mm` (case → `openbf42OpenReplays()` under `TARGET_OS_VISION`; declare it `extern "C"`), `ios/Info.plist` (0.22.0 / 37), `THIRD_PARTY.md`, `README.md`.

- [ ] **Step 1:** Edits above.
- [ ] **Step 2:** Run the replay test locally once more; commit.
- [ ] **Step 3:** Push `vision-replay`; watch the `visionos` and iOS jobs; fix compile errors until green; download the `OpenBF42Vision-ipa` artifact to `ios-build/OpenBF42Vision-0.22.0.ipa`.
