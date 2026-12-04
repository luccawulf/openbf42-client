# Controller Layout and Analog Movement Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On iOS:
- the player can remap the controller's buttons,
- the left stick drives vehicles by the amount pushed, and walks or runs on foot,
- the Metal Performance HUD can be switched on.

**Architecture:**
- A plain C++ table (`ios/pad_layout.hpp`) maps game actions to controller buttons and turns the stick into a share of full. It is tested anywhere.
- `pollController` in `ios/app.mm` reads buttons through that table. It hands the stick's share to the renderer, whose input sampling in `src/viewer.mm` (iOS only) uses it for soldiers and vehicles.
- A first-screen button opens the remapping list.
- A first-screen choice sets `CAMetalLayer.developerHUDProperties`.

**Tech Stack:** C++17, Objective-C++, GameController, UIKit, QuartzCore.

**Spec:** `docs/superpowers/specs/2026-12-04-ios-controller-layout-design.md`. Its "Calls made while building" section is binding.

## Global Constraints

- The default layout equals today's:
  - RT fire, LT alternate fire, A jump, B crouch, X reload, Y use, RB next weapon, LB previous weapon;
  - d-pad: left kit, right map, up parachute, down prone;
  - R3 camera, Options scoreboard, Menu: tap for the spawn menu, hold for the main menu.
- A trigger counts as pressed above 0.3. The stick's dead zone is 0.1 radial. On foot, a push under 0.6 walks.
- Saved as `iosPadLayout` in NSUserDefaults: one button name per action, in action order, joined by commas. Unknown or short strings fall back to the default.
- The Metal HUD is set by `iosMetalHud` (0 Off, 1 On), outside Automatic.
- The Mac build is unchanged.
- Commits use the noreply address and the Co-Authored-By line.

## Review Focus

1. **Remapping a button that already holds another action.** The two actions swap, and no action is left without a button. Test in Task 1.
2. **A saved layout from a newer or older app with more or fewer actions.** It falls back without crashing. Test in Task 1.
3. **A stick at rest with a little drift.** No movement. Test in Task 1.
4. **Online play.** The stick still presses W, A, S and D, so nothing regresses. Task 2 wiring.
5. **Waiting for a button press on the remap screen when no controller is connected.** It can be cancelled. Task 3.

---

### Task 1: The layout table and the stick's share

**Files:** Create `ios/pad_layout.hpp` and `tests/pad_layout.cpp`, and add the test to CI.

**Interfaces:**
- Produces in `bf::ios`:
  - `enum class PadButton {A,B,X,Y,LeftShoulder,RightShoulder,LeftTrigger,RightTrigger,LeftStick,RightStick,Up,Down,Left,Right,Menu,Options,Count}`
  - `enum class PadAction {Fire,AlternateFire,Jump,Crouch,Prone,Reload,Use,NextWeapon,PreviousWeapon,Map,Camera,Parachute,Kit,Scoreboard,Menu,Count}`
  - `struct PadLayout{std::array<PadButton,size_t(PadAction::Count)> buttons;}` with:
    - `static PadLayout standard()`
    - `void assign(PadAction,PadButton)`, which swaps
    - `std::string save()const`
    - `static PadLayout load(const std::string&)`
    - `std::optional<PadAction> actionOn(PadButton)const`
  - `const char* padButtonName(PadButton)` and `const char* padActionName(PadAction)`, for the list.
  - `struct StickShare{float x=0,y=0;}` and `StickShare stickShare(float x,float y)`: the radial dead zone, rescaled so full is 1.
  - `bool stickWalks(const StickShare&)`: magnitude above 0 and below 0.6.

- [ ] **Step 1:** Write the failing tests:
  - `theStandardLayoutIsTodays`
  - `assigningATakenButtonSwaps`
  - `everyActionKeepsOneButton`
  - `saveAndLoadRoundTrip`
  - `aShortOrUnknownSavedLayoutFallsBack`
  - `aRestingStickDoesNotMove`: 0.08 gives 0.
  - `fullPushIsOneAndHalfIsAboutHalf`
  - `aLightPushWalks`
- [ ] **Step 2:** Run them and watch them fail.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run them and watch them pass.
- [ ] **Step 5:** Commit.

### Task 2: The controller through the layout, and analog movement

**Files:** Modify `ios/app.mm` (`pollController`) and `src/viewer.mm`.

**Interfaces:**
- Consumes Task 1.
- Produces the renderer ivar `float2 padMove`, set every poll. It is 0 with no pad, in menus, and online.

- [ ] **Step 1: The buttons.**
  - In `pollController` (game mode), each button's pressed state is read once into an array, triggers above 0.3.
  - Each action takes its button from the saved layout, loaded at launch and after the remap screen: fire and alternate fire as the mouse buttons; jump, crouch, use, reload, kit, map, parachute, prone and camera into `PadFrame`; next and previous weapon as wheel notches on a press; scoreboard as key 48; Menu through `menuButton`'s tap or hold.
  - Menu mode keeps its fixed navigation. Its Menu button follows the layout.
- [ ] **Step 2: Movement.** Local games: `padKeys` no longer presses W, A, S and D from the stick. `renderer->padMove=stickShare(...)`. Online (`remoteWorld`): as today.
- [ ] **Step 3: Sampling (`src/viewer.mm`, iOS only, local).**
  - On foot, after `pendingControls.sample`: where `padMove` is not 0, forward and strafe become the sign of each axis that is pushed, and `walk` turns on when `stickWalks`.
  - In vehicles, after the channels are computed: throttle and yaw take the stronger of themselves and `padMove.y` and `padMove.x`.
- [ ] **Step 4:** Run all local tests. The CI build checks the `.mm` files.
- [ ] **Step 5:** Commit.

### Task 3: The Controller buttons screen and the Metal HUD

**Files:** Modify `ios/setup_view.h`, `ios/setup_view.mm` and `ios/app.mm`.

- [ ] **Step 1: The screen.**
  - A **Controller buttons…** button (`SetupActionControllerButtons`) opens an action sheet. It lists each action as "Fire: Right trigger" and adds **Reset to default** and **Close**.
  - Choosing an action shows "Press a button for Fire…" with **Cancel**. A 20 Hz timer watches every button of the first connected controller, assigns the first newly pressed one, saves it, and opens the list again.
  - With no controller connected, it says so.
- [ ] **Step 2: The HUD.** A first-screen row **Metal HUD** `[Off, On]` (`iosMetalHud`). When the game view is made, and when the choice changes while it exists, set `((CAMetalLayer*)gameView.layer).developerHUDProperties` to `@{@"mode":@"default"}`, or `nil` for Off.
- [ ] **Step 3:** Commit.

### Task 4: Water v3, docs, build

- [ ] **Step 1:** Merge `origin/ios-water-v3` (2a5e9a8) into `ios-rumble-gyro`. Rerun the local tests.
- [ ] **Step 2:** Update the 0.10.0 line in `docs/superpowers/specs/2026-12-03-ios-port-design.md`, and the 0.10.0 section and test list in `INSTALL-IOS-TEST.md`.
- [ ] **Step 3:** Push and build. Fetch the IPA and the private-icon copy, put both in the iPad folder, and compare checksums.
