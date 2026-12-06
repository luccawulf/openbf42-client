# Native Vision Pro app, phases 0 and 1: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a throwaway native visionOS install-test app, and the whole OpenBF42 app built natively for
visionOS running flat in a window, both as IPAs from CI for one combined headset test.

**Architecture:** phase 0 is a self-contained Swift app (SwiftUI window + ImmersiveSpace +
CompositorLayer, Metal shaders compiled at run time) built with `swiftc`. Phase 1 reuses
`ios/Makefile` with a `PLATFORM=xros` switch (own SDK, target, output folder, Info.plist, IPA) and
guards the few iOS-only calls with `TARGET_OS_VISION`. The app stays UIKit in phase 1; SwiftUI arrives
with surround mode (phase 2, separate plan).

**Tech Stack:** Objective-C++/C++17, Metal, UIKit, Swift/SwiftUI + Compositor Services + ARKit (phase 0),
make + clang/swiftc on GitHub's macOS runner (`ios-spike.yml`).

**Spec:** `docs/superpowers/specs/2026-12-06-visionos-native-design.md`

## Global Constraints

- Minimum target visionOS 26.0 (`-target arm64-apple-xros26.0`); the user's headset runs 27.2.1.
- The iPhone/iPad build must not change: `make -f ios/Makefile` with no `PLATFORM` behaves exactly as now.
- Phase 1 app bundle id stays `org.openbf42.iostest`; phase 0 uses `org.openbf42.visiontest`.
- UIDeviceFamily for visionOS IPAs is `7`.
- IPAs are ad-hoc signed only (`codesign --sign -`), like today; Feather or Apparition re-signs.
- Never put game files, CD keys or certificates in the repo or IPA.
- Commits use `285139540+luccawulf@users.noreply.github.com` and end with
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Tests are single-file C++ tests run locally with `MSYS_NO_PATHCONV=1 wsl bash ct.sh <name>` from the
  scratchpad and in CI's test loop.

## Review Focus

1. The iOS IPA after this branch: same `build/ios` paths, same flags, same Info.plist; the iOS CI job
   still produces `OpenBF42Test-ipa-*` and every test passes.
2. Frame-rate settings on the headset: a saved 120 fps choice from an iPad must not produce 120 or 60
   on visionOS; it is 90 (30 with Battery saver), pinned by Task 2's test.
3. Calls that do not exist on visionOS (`UIScreen.mainScreen`, `windowScene.screen`,
   `CMMotionManager`, phone `CHHapticEngine`) compile out cleanly instead of crashing at launch;
   gyro aiming and phone rumble simply aren't offered.
4. Game-file import, gamepad connection and installing over the iPad-mode app (does the imported data
   survive?): headset test items in Task 4.
5. Memory: the `[memory]` launch line on the headset shows the higher limit; if not, add the
   increased-memory entitlement in a follow-up.

---

### Task 1: Phase 0 install-test app

**Files:**
- Create: `vision/install_test/InstallTestApp.swift`
- Create: `vision/install_test/Info.plist`
- Create: `vision/install_test/build.sh`
- Modify: `.github/workflows/ios-spike.yml` (new step after "Toolchain", new artifact upload)

**Interfaces:**
- Produces: CI artifact `OpenBF42VisionTest-ipa-<runner>` containing `OpenBF42VisionTest.ipa`.

- [ ] **Step 1: Write `InstallTestApp.swift`.** `@main struct InstallTestApp: App` with a `WindowGroup`
  (title "OpenBF42 Vision Pro install test", one "Enter" button calling `openImmersiveSpace(id: "test")`)
  and `ImmersiveSpace(id: "test")` holding a `CompositorLayer` with `.immersionStyle(selection:, in: .full)`.
  The layer closure starts a renderer thread: per frame query the next frame and drawable, set the
  drawable's device anchor from an `ARKitSession` running `WorldTrackingProvider` at the frame's
  presentation time, clear every view to sky blue (0.55, 0.70, 0.78) with depth, and draw a 0.3 m
  cube at world position (0, 1.2, -2) using each view's transform and projection. Shaders from a
  source string with `makeLibrary(source:)`. Exact Compositor Services API spelling follows the
  visionOS 26 SDK.
- [ ] **Step 2: Write `Info.plist`:** `CFBundleIdentifier org.openbf42.visiontest`,
  `CFBundleExecutable OpenBF42VisionTest`, version 0.1 (1), `MinimumOSVersion 26.0`,
  `UIDeviceFamily [7]`, `UIApplicationSceneManifest` with `UIApplicationSupportsMultipleScenes true`
  and `UIApplicationPreferredDefaultSceneSessionRole UIWindowSceneSessionRoleApplication`,
  `NSWorldSensingUsageDescription "Keeps the test cube in place as you move."`.
- [ ] **Step 3: Write `build.sh <outdir>`:** `xcrun --sdk xros swiftc -parse-as-library -O
  -target arm64-apple-xros26.0 vision/install_test/InstallTestApp.swift -o <app>/OpenBF42VisionTest`,
  copy and `plutil -lint` / binary-convert the plist, `codesign --force --sign - --timestamp=none`,
  zip `Payload` into `OpenBF42VisionTest.ipa`.
- [ ] **Step 4: CI step "Build the Vision Pro install test"** runs `sh vision/install_test/build.sh
  build/vision_test` and prints `plutil -p` of the packaged Info.plist and
  `otool -l <binary> | grep -A3 LC_BUILD_VERSION`; upload the IPA as `OpenBF42VisionTest-ipa-${{ matrix.runner }}`.
- [ ] **Step 5: Verify on CI.** Expected: `UIDeviceFamily => [7]`, `platform 11` (visionOS) and
  `minos 26.0` in the load command, artifact present, iOS steps unchanged.
- [ ] **Step 6: Commit** `feat(vision): install-test app for the Vision Pro (phase 0)`.

### Task 2: 90 fps on the headset

**Files:**
- Modify: `ios/device_graphics.hpp:40-45`
- Test: `tests/device_graphics.cpp`

**Interfaces:**
- Produces: `int bf::ios::frameRateCap(bool fastScreen,int choice,bool batterySaver,bool lowPowerMode,bool headset=false)`.

- [ ] **Step 1: Failing test `aHeadsetRunsAtItsDisplayRate`:**

```cpp
CHECK(frameRateCap(false,0,false,false,true)==90);CHECK(frameRateCap(true,1,false,false,true)==90);
CHECK(frameRateCap(false,1,true,false,true)==30);CHECK(frameRateCap(false,0,false,true,true)==30);
CHECK(frameRateCap(true,1,false,false)==120); // the iPhone/iPad rules are unchanged
```

- [ ] **Step 2: Run** `MSYS_NO_PATHCONV=1 wsl bash ct.sh device_graphics`. Expected: compile error (5 arguments).
- [ ] **Step 3: Add the `headset` parameter:** saver/low power → 30 first, then headset → 90.
- [ ] **Step 4: Run** again. Expected: `8 device graphics tests passed` (or the file's new count).
- [ ] **Step 5: Commit** `feat(vision): 90 fps cap on the headset`.

### Task 3: The whole app built for visionOS (phase 1)

**Files:**
- Modify: `ios/Makefile` (platform switch), `ios/build_movie.sh` (SDK/target from the caller)
- Create: `ios/Info-visionos.plist`
- Modify: `ios/app.mm`, `ios/setup_view.mm`, `ios/haptics.mm` (guards)
- Modify: `.github/workflows/ios-spike.yml` (a `visionos` job)

**Interfaces:**
- Consumes: Task 2's `frameRateCap(...,headset)`.
- Produces: `make -f ios/Makefile PLATFORM=xros ipa` → `build/xros/OpenBF42Vision.ipa`; CI artifact
  `OpenBF42Vision-ipa`.

- [ ] **Step 1: Makefile switch.** `PLATFORM ?= ios`. For `xros`: SDK `xcrun --sdk xros`,
  `TARGET = -target arm64-apple-xros26.0`, `OUT = build/xros`, plist `ios/Info-visionos.plist`, IPA
  `OpenBF42Vision.ipa` (the `.app` keeps the name `OpenBF42Test.app`), libtool via the same SDK, and
  any framework missing from the xros SDK dropped for that platform only. Every `iphoneos` literal goes
  through the platform variable; the `ios` values are today's, verbatim.
- [ ] **Step 2: `Info-visionos.plist`:** today's `ios/Info.plist` with `UIDeviceFamily [7]`,
  `MinimumOSVersion 26.0`, and whatever keys the xros `plutil`/installer reject removed
  (`LSRequiresIPhoneOS`, orientation keys). Same bundle id and version as the iOS plist.
- [ ] **Step 3: Guards (`#if TARGET_OS_VISION`)**, each with a one-line comment:
  - `app.mm`: screen pixel size and scale come from the window's bounds × `traitCollection.displayScale`
    instead of `screen`; `fastScreen` is false; the frame-rate call passes `headset=true`; gyro look
    is never started; the window scene asks for a 16:9 landscape size (1280×720 pt minimum).
  - `setup_view.mm`: no device-motion row, no 120 fps choice.
  - `haptics.mm`: no phone haptics; controller rumble unchanged.
  - `DeviceFacts.phone` false on the headset.
- [ ] **Step 4: CI job `visionos`** (same runner, runs alongside `compile`): shell, engine
  (`PLATFORM=xros`, own cache key), `ipa`, upload `OpenBF42Vision-ipa`. The iOS job is unchanged.
- [ ] **Step 5: Verify on CI.** Expected: both jobs green; iOS artifact as before; xros IPA with
  `UIDeviceFamily => [7]` and `platform 11` in `LC_BUILD_VERSION`.
- [ ] **Step 6: Commit** `feat(vision): build the app natively for visionOS (phase 1)`.

### Task 4: Deliver and the headset test

**Files:**
- Modify: `C:\Users\lucas\Documents\OpenBF42 Info\INSTALL-IOS-TEST.md` (a "Vision Pro" section)

- [ ] **Step 1:** download both IPAs to `ios-build/` (`OpenBF42VisionTest-0.1.ipa`,
  `OpenBF42Vision-<version>.ipa`), put them on the iPad's Files › OpenBF42, send them to the user.
- [ ] **Step 2:** guide section with the test list: install the install-test app with Feather (else
  Apparition); does "Enter" put you in a blue sky with a cube that stays put when you move? Then the
  full app: does it install (over the iPad-mode app: are the imported game files still there?), open
  in a window, accept the gamepad, run a map, and what does the `[memory]` line say?
- [ ] **Step 3: Commit** nothing (the guide lives outside the repo); update the memory notes.
