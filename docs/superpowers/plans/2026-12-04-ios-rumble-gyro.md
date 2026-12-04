# Rumble, Gyro Aiming and Smooth Vehicle Parts Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:**
- Smooth the player's own vehicle parts and views between simulation steps.
- Add rumble driven by the game's own signals.
- Add gyro aiming from the controller or the device.

**Architecture:** The pure logic lives in plain C++ headers with unit tests:
- pose maths in `src/view_smoothing.hpp`,
- the shake strength in `src/camera_shake.hpp`,
- the look angle in `src/soldier_look`,
- the rumble mix in `ios/rumble_mix.hpp`,
- the gyro maths in `ios/gyro_look.hpp`.

The engine records explosion positions. The renderer exposes one `bf::PlayerFeedback` per frame and smooths the driven vehicle's parts. The iOS app turns feedback into Core Haptics output and gyro readings into look movement.

**Tech Stack:** C++17, Objective-C++, Metal, GameController (`GCDeviceHaptics`, `GCMotion`), Core Haptics, Core Motion, UIKit.

**Spec:** `docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md`

## Global Constraints

- **The Mac build behaves exactly as before.** All new renderer behaviour is behind `TARGET_OS_IPHONE` or inert there.
- **Smoothing scope:** games with bots only. `smoothsVehicleView` stays the gate, so online is unchanged.
- **Settings keys:**
  - `iosRumble`: 0 Off, 1 On. Default 1.
  - `iosGyro`: 0 Off, 1 Controller, 2 Device. Default 0.
  - `iosGyroSpeed`: 0 Slow, 1 Normal, 2 Fast; multipliers 0.5, 1, 2. Default 1.
  - `iosGyroWhen`: 0 Always, 1 While aiming. Default 0.
  - None of these are part of Automatic.
- **Explosions** rumble only within 60 m.
- **Aiming** means the left trigger above 0.3, the same test as alternate fire.
- **Gyro dead zone:** rotation below 0.5°/s is ignored, so a device lying still doesn't drift.
- **Version:** 0.10.0, `CFBundleVersion` 15.
- **Commits** use `285139540+luccawulf@users.noreply.github.com` and end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- **Local tests** run in WSL with `g++ -std=c++17 -Wall -Wextra`, using `scratchpad/hdtest.sh`-style scripts that point at this worktree (`scratchpad/rumble`). CI runs them with clang++ in `.github/workflows/ios-spike.yml`.

## Review Focus

1. **Changing seat or view, entering or leaving, or the vehicle being destroyed mid-step.** Every part smoother resets and nothing jumps or reads a stale node list. Test in Task 1 (round trip on fresh poses) and the reset rule in Task 2.
2. **Respawning or being healed.** Health going up, or appearing from "none", never rumbles. Test in Task 4.
3. **The app going to the background, a controller disconnecting, or the haptic engine being reset by iOS.** The motors stop and the engine restarts cleanly next time. Task 5 wiring, ledgered.
4. **A device lying still with Device gyro on.** No drift. Test in Task 6 (dead zone).
5. **Holding the device in landscape-left versus landscape-right, or upright versus flat.** The same turn gives the same look direction. Test in Task 6.

---

### Task 1: Poses relative to the vehicle

**Files:** Modify `src/view_smoothing.hpp` and `tests/view_smoothing.cpp`.

**Interfaces:**
- Produces:
  - `ViewPose poseRelativeTo(const ViewPose& world,const ViewPose& root)`: the world pose expressed in the root's frame. Rotations are orthonormal, so the transpose serves as the inverse.
  - `ViewPose poseOn(const ViewPose& relative,const ViewPose& root)`: the inverse operation.

- [ ] **Step 1:** Write the failing tests:
  - `aPoseRelativeToItselfIsIdentity`.
  - `relativeThenOnGivesTheSamePose`: a turned and moved root, and a part 2 m ahead turned 30°.
  - `aTurretTurningOnAMovingHullBlendsByItsOwnTurn`: two steps of a hull moving 1 m with a turret turning 20°. `ViewSmoother.step` and `apply(…, .5)` on the relative poses give the turret at 10° relative to the hull.
- [ ] **Step 2:** Run `g++ -std=c++17 -Wall -Wextra -Isrc tests/view_smoothing.cpp -o /tmp/vs && /tmp/vs`. Expected: compile errors, because the functions are missing.
- [ ] **Step 3:** Implement both functions.
- [ ] **Step 4:** Run the same command. Expected: `view tests passed`, with the count up by 3.
- [ ] **Step 5:** Commit with the message `Smoothing: poses relative to a vehicle`.

### Task 2: Renderer: smooth the player's vehicle parts and views

**Files:** Modify `src/viewer.mm`.

**Interfaces:**
- Consumes `poseRelativeTo` and `poseOn` from Task 1, and the existing `ViewSmoother`, `vehicleView` and `seatView`.
- Produces these ivars:
  - `std::vector<bf::ViewSmoother> partViews`
  - `std::vector<bf::ViewPose> shownParts`
  - `bf::ViewSmoother outsideView`
  - `bf::ViewPose shownOutside`
  - `bool partsSmoothed`

  Plus the method `- (bf::M4)shownPartOf:(size_t)model node:(size_t)node`.

- [ ] **Step 1: Before a step.** This happens where `shownVehicle` and `shownSeat` are captured today. While `smoothsVehicleView`, record:
  - every node of the driven model as `poseRelativeTo(viewPose(modelWorld(vi,ni)), viewPose(steppedVehicleRoot))`,
  - the first-person camera relative to the stepped root, which replaces the world pose `seatView` used,
  - in outside views, the camera's world pose as `shownOutside`.
- [ ] **Step 2: After a step.** This happens where `vehicleView.step` runs today:
  - Size `partViews` to the node count, resetting every smoother when the count or the seat key changes.
  - Step each part smoother from its recorded pose to its new relative pose.
  - Step `seatView` on the relative camera.
  - In outside views, step `outsideView(shownOutside, current camera)`.
  - Whenever `vehicleView` and `seatView` reset, all of these reset too.
- [ ] **Step 3: Drawing.** In the driven model's node loop, use `shownPartOf:` instead of `modelWorld(vi,ni)`. That is the blended relative pose placed on the stepped root; `drawVehicle` then applies `vehicleToView` as now. The seated cockpit's parent pose uses it too. Set `partsSmoothed`, and in `drawVehicle` use `handsToView` for cockpits only when `!partsSmoothed`.
- [ ] **Step 4: The camera.**
  - **First person:** the camera is `poseOn(seatView.apply(relativeCamera, part), vehicleView.apply(viewPose(steppedRoot), part))`, and `handsToView` keeps its formula from stepped to shown camera.
  - **Outside views:** `outsideView.apply` to the camera before `aimAtShown`, which keeps aiming at the drawn vehicle.
- [ ] **Step 5: Verify.** Expected: a strict syntax check is not possible for `.mm`. Rerun every local test, and leave the compile to the CI build in Task 8.
- [ ] **Step 6:** Commit with the message `Renderer: smooth the player's turrets, guns and look-around between steps`.

### Task 3: The game's signals for rumble

**Files:**
- Modify `src/camera_shake.hpp`, `src/camera_shake.cpp`, `src/soldier_preview.hpp`, `src/soldier_preview.cpp`, `src/jeep_live.hpp`, `src/jeep_live.cpp` and `src/viewer.mm`.
- Create `src/player_feedback.hpp` and `tests/camera_shake_kick.cpp`.
- Add `camera_shake_kick` to the CI loop, compiled with `src/camera_shake.cpp` only if it needs no other sources. Otherwise make `shakeKick` header-only.

**Interfaces:**
- Produces:
  - `float shakeKick(const CameraShakeStage&)`: the largest of the pitch, yaw and roll amplitudes, in degrees.
  - On `SoldierPreview`: `size_t cameraShakeCount() const` and `float cameraShakeKick() const`, which hold the latest triggered shake.
  - On `JeepLiveWorld`: `std::vector<ExplosionParameters> takeExplosions()`, drained each frame and appended in `blast()`.
  - In `src/player_feedback.hpp`:
    ```cpp
    struct PlayerFeedback {bool playing=false;float soldierHealth=-1,vehicleHealth=-1; // fractions; -1 none
        size_t shots=0;float shotKick=0;std::vector<float> explosionDistances,explosionRadii;
        float engine=0;}; // 0..1, land and water vehicles the player drives
    ```
  - The renderer method `- (bf::PlayerFeedback)playerFeedback`. It is filled from the same values the HUD shows (`soldierHitPoints/Max`, `vehicleHitPoints/Max`) and from `physicsPreview`'s shake counters. Explosion distances are measured from the camera. `engine` is the vehicle's speed over 25 m/s, clamped, for a driver seat. `playing` is false when dead, in a menu or paused.

- [ ] **Step 1:** Write the failing tests in `tests/camera_shake_kick.cpp`:
  - `kickIsTheLargestTurnAmplitude`.
  - `aDisabledStageKicksNothing`.
- [ ] **Step 2:** Run them and watch them fail.
- [ ] **Step 3:** Implement `shakeKick`, the soldier counters (incremented in `triggerCameraShake`), the explosion record and `playerFeedback`.
- [ ] **Step 4:** Run the tests and watch them pass. Also syntax-check `src/jeep_live.cpp` and `src/soldier_preview.cpp`: `g++ -std=c++17 -fsyntax-only -w -I../menu -Isrc`.
- [ ] **Step 5:** Commit with the message `Feedback: shots, health, explosions and engine for rumble`.

### Task 4: The rumble mix

**Files:** Create `ios/rumble_mix.hpp` and `tests/rumble_mix.cpp`, and add the test to CI (`-Iios -Isrc`).

**Interfaces:**
- Consumes `bf::PlayerFeedback` from Task 3.
- Produces:
  ```cpp
  struct Motors{float grips=0,trigger=0;}; // 0..1
  class RumbleMix{public: Motors update(const PlayerFeedback&,double dt);}; // namespace bf::ios
  ```

- [ ] **Step 1:** Write the failing tests:
  - `aShotPulsesAndFades`: a kick of 2° gives grips of 0.4 or more and a right trigger of 0.6 or more, both 0 after 0.25 s.
  - `aHeavierWeaponKicksHarder`.
  - `damagePulsesByTheHealthLost`: losing 50% is stronger than losing 10%.
  - `vehicleDamagePulsesToo` (the vehicle's health dropping), `healingAndRespawningStaySilent`: health going up, or going from -1 to 1, gives no pulse.
  - `explosionsFadeWithDistanceAndStopAt60m`.
  - `engineRumbleFollowsSpeedAndStaysLight`: never above 0.25.
  - `menusAndDeathSilenceEverything`: `playing=false` gives 0 and clears pulses.
  - `motorsNeverExceedOne`.
- [ ] **Step 2:** Run `g++ -std=c++17 -Wall -Wextra -Iios -Isrc tests/rumble_mix.cpp -o /tmp/rm && /tmp/rm` and watch it fail.
- [ ] **Step 3:** Implement. Pulses decay linearly. The grips motor takes the largest of the active pulses plus the engine rumble.
- [ ] **Step 4:** Run the tests and watch them pass.
- [ ] **Step 5:** Commit with the message `Rumble: mix the game's signals into motor strengths`.

### Task 5: Rumble output and the Rumble row

**Files:**
- Create `ios/haptics.h` and `ios/haptics.mm`.
- Modify `ios/Makefile`: add `haptics.o` to `SHELL_OBJECTS` and the compile rule, and add `-framework CoreHaptics -framework CoreMotion` to `FRAMEWORKS`.
- Modify `ios/app.mm`, `ios/setup_view.mm` and `ios/platform.h`.

**Interfaces:**
- Produces:
  ```objc
  @interface OpenBF42Rumble : NSObject
  - (void)setGrips:(float)grips trigger:(float)trigger; // 0..1, call every frame; 0,0 stops
  - (void)stop;
  @end
  ```
  It uses `GCController.current.haptics` first (handles locality for the grips, right-trigger locality where supported). Otherwise it uses `CHHapticEngine` on the iPhone when `capabilitiesForHardware.supportsHaptics`. It drives a looping continuous event and updates the intensity through dynamic parameters only when the value changes by more than 0.02. It rebuilds after `resetHandler` or `stoppedHandler`, and when the current controller changes.

- [ ] **Step 1:** Write `OpenBF42Rumble`.
- [ ] **Step 2:** Wire it into the app's per-frame poll (`pollDevices`):
  - Read `[renderer playerFeedback]`.
  - Feed `RumbleMix` when `iosRumble` is 1 and the game is in front.
  - Call `stop` when the app resigns active or is in a menu.
- [ ] **Step 3:** Add the first-screen row **Rumble** `[Off, On]`, key `iosRumble`, fallback 1, outside Automatic.
- [ ] **Step 4:** Rerun all local tests. The CI build in Task 8 checks the `.mm` files.
- [ ] **Step 5:** Commit with the message `Rumble: controller and iPhone haptics, and the Rumble choice`.

### Task 6: Gyro maths

**Files:**
- Create `ios/gyro_look.hpp` and `tests/gyro_look.cpp`.
- Modify `src/soldier_look.hpp` and `src/soldier_look.cpp`.
- Add `gyro_look` to CI (`-Iios -Isrc`, compiled with `src/soldier_look.cpp` if needed, or keep the degrees function inline).

**Interfaces:**
- Produces:
  - `float soldierLookDegreesPerCount(float sensitivity,float simulationFps)`: the degrees one look count turns a soldier. It is derived from `soldierMouseAxis` and the 3° yaw rule in `SoldierLook`.
  - In `bf::ios`:
    ```cpp
    struct GyroReading{std::array<double,3> rate,gravity,screenRight;}; // rad/s and unit vectors, sensor axes
    Point gyroLook(const GyroReading&,double dt,double degreesPerCount,double speed,bool inverted);
    bool gyroActive(int when,bool aiming);
    std::array<double,3> deviceScreenRight(bool landscapeLeft); // Core Motion axes: landscape-right (0,-1,0), landscape-left (0,1,0)
    ```
  - The yaw rate is the rotation about gravity, and the pitch rate is the rotation about `screenRight`. Rotation below 0.5°/s is ignored. Look counts are degrees divided by `degreesPerCount`, times `speed`. Positive y looks down, as `padLook` does.

- [ ] **Step 1:** Write the failing tests:
  - `oneToOneAtNormal`: 10°/s about gravity for 1 s, at speed 1, gives counts × `degreesPerCount` = 10.
  - `uprightAndFlatTurnAlike`.
  - `landscapeLeftAndRightLookTheSameWay`.
  - `tiltingUpLooksUp`.
  - `stillDeviceDoesNotDrift`: 0.3°/s gives 0.
  - `whileAimingOnlyWhenAiming`.
  - `soldierDegreesMatchTheGamesOwnRule`: feed 100 counts through `soldierMouseAxis` and the yaw rule, then compare.
- [ ] **Step 2:** Run them and watch them fail.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run them and watch them pass.
- [ ] **Step 5:** Commit with the message `Gyro: turn rotation rates into look movement`.

### Task 7: Gyro input and its rows

**Files:** Modify `ios/app.mm`, `ios/setup_view.mm`, `ios/setup_view.h` and `ios/platform.h`.

**Interfaces:**
- Consumes Task 6.
- Produces the first-screen rows:
  - **Gyro aiming** `[Off, Controller, Device]`, key `iosGyro`.
  - **Gyro speed** `[Slow, Normal, Fast]`, key `iosGyroSpeed`.
  - **Gyro** `[Always, While aiming]`, key `iosGyroWhen`.

  It also produces `- (void)refreshGyroChoices` on `SetupView`, called on controller connect and disconnect.

- [ ] **Step 1: Readings.**
  - **Controller:** `GCController.current.motion`. Set `sensorsActive=YES` when `sensorsRequireManualActivation`. Use `gravity` when `hasGravityAndUserAcceleration`. Otherwise low-pass the raw `acceleration` with a 0.1 s time constant. Screen right is (1,0,0).
  - **Device:** a `CMMotionManager` running device motion at 100 Hz while Device is chosen and a game is in front, using `rotationRate` and `gravity`. Screen right comes from `deviceScreenRight`, using the window scene's interface orientation.
- [ ] **Step 2:** Each poll adds `gyroLook(...)` to the right stick's look movement in `pollController`, or alone when no pad is connected and Device is chosen. This happens only outside menus, when `gyroActive(iosGyroWhen, aiming)`. `degreesPerCount` comes from the renderer: `soldierLookDegreesPerCount(mouseSettings.sensitivity, simulation fps)`.
- [ ] **Step 3:** Add the rows:
  - Controller is greyed unless a connected controller has `motion`.
  - Device is greyed unless `deviceMotionAvailable`.
  - Speed and When are greyed while Gyro aiming is Off.
- [ ] **Step 4:** Rerun all local tests.
- [ ] **Step 5:** Commit with the message `Gyro: controller and device sensors, and the gyro choices`.

### Task 8: Version, docs, build

- [ ] **Step 1:** Update the files:
  - `ios/Info.plist`: 0.10.0 and build 15.
  - `docs/superpowers/specs/2026-12-03-ios-port-design.md`: add a 0.10.0 line and "later: online vehicle smoothing".
  - `INSTALL-IOS-TEST.md`, outside the repo: a 0.10.0 section and its test list.

  Commit.
- [ ] **Step 2:** Push the branch and run the workflow with `--repo luccawulf/openbf42-client --ref ios-rumble-gyro`. Expected: all test steps pass and the IPA is built.
- [ ] **Step 3:** Fetch the IPA as `ios-build/OpenBF42Test-0.10.0.ipa` plus the private-icon copy, put both in the iPad's OpenBF42 folder, and compare checksums.
