# Online Capture the Flag Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Join online CTF servers without disconnecting, with flags shown, carried-flag icons and the original flag messages and voice lines.

**Architecture:** Mode plumbing picks the server's mode folder. A new `ItemNetworkable161` decodes the original Item network class (0x985d) for `Flag` objects, which the content factory and SimpleObject owner now construct as items. A new `ServerFlagEvent` parses event 0x1e. `ctf_announcements.hpp` maps events to the original text and CTF.ssc patch index.

**Tech Stack:** C++20 / Objective-C++, the project's test runner (`ct.sh`, `ct_ios.sh`).

**Spec:** `docs/superpowers/specs/2026-12-06-ios-online-ctf-design.md`

## Global Constraints

- Conquest and Co-op behaviour must not change (online or offline).
- No game files in the repo. Addresses cite BF1942.exe 1.61 (Windows) where the Mac address is unknown.
- iOS app version 0.20.0, build 30.

## Review Focus

1. A Conquest server sending score reason 0 or 2 must not announce flag text: announcements gated on mode 1.
2. A flag whose carrier id is not a known player (or -1) must not crash; it stays where the server put it.
3. A held flag selected as the active item must not reach `->firearm()`.
4. Event 0x1e naming an unknown player id must be ignored, not throw.
5. A server script naming a mode with no folder (e.g. a mod's `Ctf.con` without `Ctf/`) must still load (missing files are skipped).

---

### Task 1: Mode folder, radio mode, loading-screen label

**Files:** Create `src/game_mode_names.hpp`; modify `src/viewer.mm` (~1932, radio mode), `src/combat_area.cpp:59` (+ header), `src/client_front_menu.inc:653`; test `tests/game_mode_names.cpp`.

**Produces:** `std::string gameModeDirectory(const std::string& startupScript)` (`"Ctf.con"`→`"Ctf"`, `"conquest.con"`→`"Conquest"` unchanged in case of Conquest, `"SinglePlayerAllied.con"`→`"SinglePlayer"`); `const char* gameModeLexiconKey(int mode)` (1 `CTF`, 2 `CONQUEST`, 3 `TDM`, 4 `COOP`, 5 `OBJECTIVEMODE` if present else `CONQUEST`).
`CombatAreaSettings::load(Vfs&,const std::string& levelPrefix,const std::string& modeScript="conquest.con")`.

- [ ] Tests: the mappings above; Conquest stays `Conquest`.
- [ ] See them fail, implement, see them pass.
- [ ] Remote levels: placement folder from the server's startup script; combat area from the same script; `radioControls.gameMode` from the server's mode; loading-screen game type from `gameModeLexiconKey`.
- [ ] Commit.

### Task 2: Event 0x1e

**Files:** `src/network_startup.hpp/.cpp`, `src/remote_game_world.cpp`; test in `tests/online_join.cpp` (or the startup-event test file).

**Produces:** `struct ServerFlagEvent{bool taken{};uint8_t playerId{};};` in the event variant; parse case 0x1e reads `readBool()` then `readUnsigned(8)`.

- [ ] Test: bits `0x1e` (7), 1, 5 → `{true,5}`; and `{false,9}`.
- [ ] Fail, implement, pass. Remote world records it for the announcer (Task 4); unknown player ignored.
- [ ] Commit.

### Task 3: Item network class and Flag objects

**Files:** Create `src/item_networkable161.hpp/.cpp`; modify `src/object_network_components143.cpp`, `src/network_content_objects136.cpp:86`, `src/object_simple_owner136.cpp` (275, 530), `src/remote_game_world.cpp` (pickup), `src/remote_soldier_inventory153.cpp:221`; test `tests/item_networkable.cpp`.

**Produces:** `ItemNetworkable161` (classId 0x985d, factory 0x4f2f20) with `static unsigned read(net::NetworkBitReader&,Sample&)` where Sample has `position`, `owner`, `field1c`, `enabled`, `team`. Flags get an `ObjectKitItem151` item state (team from the template, owner -1).

- [ ] Test: mask 5 bits; each field round-trips (raw float bits, raw 32-bit owner incl. -1, bool, raw team).
- [ ] Fail, implement, pass.
- [ ] Construct Flag (0x949a) and plain Item (0x9492) as item bundles; attach the Item networkable; apply position/owner/enabled/team like Kit.
- [ ] Pickup of a flag: remember carrier; a carried flag follows its carrier's position each frame; owner -1 releases it.
- [ ] Null-safe weapon HUD for held flags.
- [ ] Commit.

### Task 4: Announcements and HUD icons

**Files:** Create `src/ctf_announcements.hpp`; modify the remote message/sound path (`presentScore`, the Conquest capture message HUD), `src/hud_profile.hpp/.cpp:298`; tests `tests/ctf_announcements.cpp`.

**Produces:** `enum class CtfAnnouncement{Stole,Captured,Returned,Dropped};` `int ctfSoundPatch(CtfAnnouncement,int playerTeam)` (stole/captured/returned: team 1 → even, else odd; dropped: team 1 → 7, else 6); `const char* ctfLexiconKey(CtfAnnouncement)`; `std::optional<CtfAnnouncement> ctfScoreAnnouncement(int reason,int gameMode)` (mode 1 only: 0 Captured, 2 Returned). HudView gains `int carriedFlagTeam=0`; hud binds `AxisFlagIcon=carried==1`, `AlliedFlagIcon=carried==2`.

- [ ] Tests for each mapping, including Conquest mode returning nothing.
- [ ] Fail, implement, pass. Wire messages and CTF.ssc sounds; fill carriedFlagTeam from the local soldier's held flag.
- [ ] Commit.

### Task 5: Version, CI, guide

- [ ] `ios/Info.plist` 0.20.0 (30); new tests in `.github/workflows/ios-spike.yml` test list; full test run; commit; push; CI green; build IPA; deliver; update `INSTALL-IOS-TEST.md`.
