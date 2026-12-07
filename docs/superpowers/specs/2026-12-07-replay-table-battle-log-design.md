# Replay Table 0.22.5: scoreboard, chat, radio and effects

2026-12-07. Follows `2026-12-07-replay-table-models-design.md` (build 1 shipped in 0.22.4).

## Intent

The user's wishes for the next update (relayed by the iOS-port session, in their words): the game's
chat and scoring for Conquest, Co-op, CTF and Objective mode, nicer than the bare "Axis · Allies"
tickets; a player's name tag flashing and showing the radio command when they use one; and the
soldiers' and vehicles' effects, such as a grenade exploding or smoke from a tank's cannon.
Player stats on the name tags and tap-a-player-to-follow (both on the roadmap) fit here because
they share the scoring. Vehicle and soldier models move to 0.22.6.

Already there? In 0.22.2: no effects, only yellow tracer lines; tickets as plain text. 0.22.4 adds
name tags but no effects, scoreboard or chat.

## What the recordings hold (checked on a live Gazala file)

- `score` events: `kind` (0 capture, 1 attack, 2 defence, 3 kill, 4 death, 5 death without message,
  6 team kill, 7 spawned, 8 objective, 9 objective team kill), `pid`, `victim`, `weapon`, sometimes
  `weaponName`.
- `chat` lines already formatted as the chat box shows them (`Name: line`, server lines pid −1).
- `e:radio`: `pid`, `msg` (engine message id), `global` (1 team radio, 0 a shout).
- `tk` tickets, `cp` flag owners, `setLevel.mode` (conquest, ctf, objectivemode, coop),
  `gameStatus`, `roundStats` at the end.
- Grenades, mines and explosive packs are objects (`GrenadeAlliesProjectile`, `LandmineProjectile`,
  `ExpPackProjectile` …): their `d` is the explosion. Cannon, AA and artillery shots are `f` records
  (`PanzerIVGunBarrel`, `AA_Allies_GunBarrel` …) with muzzle position and direction. Vehicle hit
  points come in `a`. Shell and bomb impacts are only recorded by the server recorder (`pd`).

## What the engine already has

- `PlayerScoreWeights::load(assets, gameMode)`: the game's own points per event for the round's mode
  (defaults kill 3, death −1, team kill −3, capture 20, attack 5, defence 5, objective 5).
- `originalRadioMessage` / `originalLocalRadioMessage` with `MenuLexicon`: the exact radio lines from
  the game's text files, grid square included; the original game also flashes the speaker.

## Design

### Scoring (C++ reader, tested)

`Recording::scoreboardAt(t, weights)`: per player kills, deaths, captures, attacks, defences,
objectives, team kills and total, and per team the same totals, from the `score` events up to t
(recomputed on demand; a round has hundreds). `Recording::logAt(t, n)`: the last n lines of the
battle log up to t: chat lines, kills ("Alpha killed Bravo, K98"), captures, and radio lines
(text filled by the bridge).

### Bridge

Loads the score weights for the round's mode and the lexicon from the game data, turns each radio
event into its line (the grid square from the speaker's position at that moment), and exposes the
scoreboard, the log and "radio said in the last 3 s" per player.

### Window (control panel)

```
 Operation Aberdeen · Conquest                       ▶  ━━━━━●━━━━━━━  12:40 / 25:00   1× 4× 16×
 ┌──────────── Axis ─────────────┐ ┌──────────── Allies ───────────┐
 │ Tickets 213    Flags 3 of 5   │ │ Tickets 187    Flags 2 of 5   │
 │ Panzerfaust Pete  42  12  3   │ │ Monty            38  10  4    │
 │ Rommel            30   9  5   │ │ Desert Rat       25   8  6    │
 │ …                 score K  D  │ │ …                score K  D   │
 └───────────────────────────────┘ └───────────────────────────────┘
 [ Scoreboard | Battle log ]   Names ☑   Recenter   View from S W N E   Recordings
 12:31  Rommel: need a medic                         (chat, white; team chat in team colour)
 12:33  [C4] Monty: Armor spotted!                    (radio, amber)
 12:35  Panzerfaust Pete killed Desert Rat (Panzerschreck)   (kill, grey)
```

The header line changes with the mode: Conquest and Co-op show tickets and flags held; CTF shows
flags captured per team; Objective mode shows objectives done and tickets. Team names are Axis and
Allies unless the level names its teams.

### On the table

- **Name tags** gain the stats: `Name  42 · 12/3` (score · kills/deaths). On a radio call the tag
  glows amber for 3 s and shows the line under the name ("Need backup!").
- **Tap a player** (their marker or name tag): the map grows to 4× and slides so they stay in the
  middle as they move; their tag is highlighted. Another tap, Recenter or moving the map lets go.
- **Effects** with RealityKit particle emitters, sized for the table (centimetres, not metres):
  - Explosions where a grenade, mine or explosive pack ends, and where a vehicle's hit points reach
    zero (a bigger blast and smoke that lingers). With server recordings, also where shells and
    bombs land (`pd`).
  - A puff of smoke and a flash at the muzzle for cannon, AA and artillery shots (`f` from weapons
    whose names hold GunBarrel, Cannon, Flak, Artillery, Mortar, or the vehicle's main gun).
  - Damaged vehicles (under a third of their hit points) trail smoke.
  - Tracers stay for small arms.

## Non-goals

The game's own particle templates drawn exactly (the RealityKit emitters are styled after them, not
copies), shell and bomb impacts in player recordings (not recorded), sounds (0.22.6 or later), models.

## Testing

Reader tests for scoring per mode weights, the log order, radio "said recently", projectile
explosions from `d`, vehicle destruction from `a`, and muzzle events from `f`. CI builds; headset test
on a Conquest round and, if one is listed, a CTF or Objective round.

## Left to the builder

Exact colours, particle styling and counts, how many log lines show, the follow zoom's easing.
