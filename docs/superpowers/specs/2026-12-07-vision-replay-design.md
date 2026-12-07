# Replay Table: a 3D replay player for Vision Pro

2026-12-07. Branch `vision-replay`, cut from `ios-clouds` (0.21.1).

## Intent

Watch a recorded Battlefield 1942 round as a miniature battlefield in your room, the way Voyager
shows planes over a 3D map on Vision Pro: the whole map on a table, players and vehicles moving
over the real terrain, seen from above or from any angle, with time you can play, pause and scrub.
Battlefield Vietnam rounds come later.

The rounds are Skandia's BattleView recordings (play.bfstats.io, `sila-skandia/bfstats`, MIT).
Skandia has given his OK to use them. The app credits him and BattleView wherever replays show.

## Goals (first pass)

- Open the replay player from the OpenBF42 Vision Pro app.
- Pick a recording from Skandia's public list, filtered to maps this device can build.
- See the map's real terrain (height and colour from your imported game files) as a model in a
  volume you can walk around.
- Players drawn as team-coloured markers, vehicles as larger markers, empty vehicles grey; flags
  coloured by owner; short tracer lines for shots.
- Turn and tilt the map by dragging, zoom with a pinch, recentre with a button.
- A timeline bar: play/pause, scrub, speed (1×, 4×, 16×), round clock, tickets.

## Non-goals (first pass)

- Soldier and vehicle 3D models, buildings, trees, sky, water shading (beyond a flat water sheet).
- Sound, kill feed, chat, scoreboard, following one player, first-person "jump in".
- Battlefield Vietnam (the data layer is written so a `"game":"bfv"` header can be added later).
- Mods whose level data is not on the device.
- Recording upload, comments, sign-in.

## Anti-goals

- No EA artwork or game files in the repo or the IPA. The map is built on the device from the
  game data the user already imported into OpenBF42; nothing derived from it is committed.
- Don't load Skandia's server: one list request per open, one download per recording, cached.
- Don't break the game: the replay player is additive; the iOS build and the game on the headset
  behave as before.

## Approaches considered

- **A. RealityKit tabletop volume (chosen).** A volumetric window holding a RealityKit scene:
  terrain mesh + markers. Native gestures and passthrough, light, quick to build; no game look.
- **B. The OpenBF42 Metal engine per eye.** Real look (objects, sky, water) but a full immersive
  space instead of a model on the table, depends on the untested surround path, and orbiting a
  "world as a model" is extra work there.
- **C. A now, a "jump in" to B later.** Kept as a later phase.

The user picked A.

## What a recording is (from Skandia's format v5 and a read of live files)

NDJSON, one record per line, each with `k` (kind) and `t` (seconds). The kinds the first pass
reads:

| `k` | use |
|---|---|
| `h` | header: `v` (5), `hz` (10 for player recordings, 30 for server), later `game` |
| `e` `setLevel` | `level` e.g. `bf1942/levels/gazala/`, `mode` |
| `e` `createPlayer` | `pid`, `name`, `team`, `ai` |
| `e` `setTeam`, `destroyPlayer` | team changes, player leaves |
| `o` | object first seen: `id`, `tmpl`, `team` |
| `s` | `o: [[id, x, y, z, qx, qy, qz, qw], ...]`, on change |
| `d` | object `id` gone |
| `p` | `p: [[pid, team, vehicle, root, seat, triggers], ...]`, on change |
| `cp` | control point: `id`, `name`, `tmpl`, `pos`, `team`; later `id`, `team` changes |
| `tk` | tickets `v: [team1, team2]` |
| `f` | shot: `pid`, `w`, muzzle `p`, direction `d` |
| `e` `clock` | `timeLimit`, `worldTime` |

**Where a player is** (checked on a live Gazala file): a soldier is itself an `o`/`s` object
(template `BritishSoldier`, `GermanDesertSoldier` …). In a `p` row, `vehicle` is the object the
player controls (their soldier on foot, the seat when mounted) and `root` is the hull that seat
belongs to (equal to `vehicle` on foot, and also for a driver: a vehicle is known by an `enterVehicle` naming it or by another player sitting in one of its seats; the server recorder's `st` records mark soldiers). The player is drawn at `root`'s pose if that object has
samples, else at `vehicle`'s; if neither has been seen (out of range, dead, not yet spawned) the
player is not drawn. In that file about a sixth of `p` entries name an object never seen, so
this case is normal, not an error. `s` lists only objects whose pose changed since the last
sample (about 18 entries per sample there), so every object keeps its last pose until a new
sample or a `d`. Team colour comes from the `p` row's team.

Everything else is skipped. Positions are BF world coordinates (y up, metres). Player recordings
hold only what that player's game knew about, usually everyone in practice.

The list is `GET https://play.bfstats.io/stats/recordings?sort=recent&page=N&pageSize=24`
(`items[]`: `slug`, `title`, `level`, `mod`, `game`, `durationSeconds`, `playerCount`,
`recordingUrl`). A file is `https://play.bfstats.io` + `recordingUrl`. Files are 2–15 MB.

## The design

### Where it lives

Inside the existing OpenBF42 visionOS app (same bundle, same imported game data, same CI job), as
a second scene: a volumetric `WindowGroup`, opened the way the surround opens its immersive space
(`UISceneSessionActivationRequest(hostingDelegateClass:)`). A **Replays** button on the setup
screen opens it (visionOS only). `UIApplicationSupportsMultipleScenes` becomes true on visionOS
only. If the volume cannot be opened from the UIKit app, the fallback is a plain window holding the
same RealityView (still 3D, less tabletop).

### Parts

1. **Recording reader (C++, header-only, `src/replay_*.hpp`).** Parses the NDJSON with a small
   JSON reader for this subset, into a timeline: per object a sorted list of samples (time, pos,
   quat); objects' template and team; players (name, team) and their seat history from `p`;
   control points and their team changes; tickets; shots. Two rules from Skandia's viewer
   (`replay-recording.js`): net ids are reused, so an `o` after a `d` starts a new life for that
   id; and `s` is written only on change, so across a gap longer than about two sample periods the
   object holds its last pose until one period before the next sample, rather than sliding across
   the whole gap. A sample with a non-finite value is skipped. Query: `stateAt(t)` returns every live
   object's interpolated pose (linear position, slerp rotation; no extrapolation past the last
   sample; gone after `d`), who sits in it, flag teams and tickets at t. C++ so it builds and is
   tested on Windows (g++) and in CI like the other `tests/`.
2. **Map builder (C++, uses the engine).** Activate the recording's mod through
   `GameModCatalog`, mount it, `Terrain::load(assets, level)`, `Terrain::textureAtlas(assets)`.
   Hand Swift a downsampled height grid (256² by default) plus world size, water level, and the
   colour atlas (downsized to 2048² at most) through a small C bridge (`ios/replay_bridge.h`). A
   map the device cannot build is reported, not crashed on.
3. **Swift/RealityKit view (`ios/vision_replay.swift`).**
   - Terrain: one `MeshResource` from the height grid with UVs onto the atlas,
     `UnlitMaterial` or `SimpleMaterial` with the atlas texture; a translucent water plane at the
     water level. Scaled so the map's width fits the volume (about 1 m).
   - Markers: a pooled entity per drawn object, updated every frame from `stateAt(t)`.
     Soldiers: small capsule; vehicles: box/cone sized by class (air, ground, sea from template
     name lists, else ground); team colour (axis red, allies blue), grey when empty. Markers are
     enlarged relative to true scale so they read at table size.
   - Flags: a pole and a coloured disc at each control point.
   - Shots: a short line from muzzle along the direction, fading over ~0.3 s.
   - Gestures: drag rotates (yaw) and tilts (clamped), pinch zooms (content scale, clipped by the
     volume), double-tap or **Recenter** resets.
   - Ornament under the volume: recording title, play/pause, scrub slider, speed, clock, tickets,
     and "Replay by BattleView (bfstats.io), thanks to Skandia".
4. **Picker.** A SwiftUI list in the volume's first state (or the ornament): recent recordings from
   the list API, marked when the map is unavailable on this device. Download with progress into
   `Caches/replays/<slug>.ndjson`; reuse if cached.

### Scale and coordinates

BF world x → model x, BF z → model −z (or as Terrain's own convention says; checked against a flag
position on terrain), y up. Height exaggeration 1.0 by default (a setting later). One scale for
terrain and positions so markers sit on the ground.

### Performance

Headset target 90 Hz in RealityKit. Terrain ≤ 66k vertices; ≤ 128 marker entities updated per
frame; shots pooled. Parsing a 15 MB file off the main thread, with a progress line.

## Testing

- `tests/replay_reader.cpp`: parse a small hand-written NDJSON fixture (written for the test, not
  copied from a recording); interpolation, slerp, `d` removal, seat lookup, flag and ticket state,
  malformed lines skipped. Builds with g++ locally and runs in the CI test list.
- CI builds the visionOS IPA (`make -f ios/Makefile PLATFORM=xros`); the iOS build must still pass.
- Device test (one combined pass, by the user): open Replays, pick a vanilla recording, terrain
  shows, markers move on the ground, flags change colour, gestures and scrubbing work.

### Calls made for the builder (the user can overrule)

- **Replays and the game don't run together.** The Replays button sits on the setup screen,
  which is only shown before a game starts; once the game is playing there is no way back to it
  (the app keeps the game view until it closes). Pressing Play closes an open replay volume first.
  An in-game way to open Replays can come later.
- **CI:** add `vision-replay` to the push branches of `.github/workflows/ios-spike.yml` (the iOS
  and visionOS builds and the test list), and put `tests/replay_reader.cpp` in that list. The branch
  merges into `ios-clouds` when the user is happy with it.

## Left to the builder

Marker shapes and colours, the exact template-to-class lists, gesture tuning, the list's paging,
how the ornament looks, file names beyond those above, and the version number of the build.

## Credits

Replays: Skandia's BattleView / bfstats (MIT), credited in the app, `THIRD_PARTY.md` and the README.
