# Automatic Graphics per Device Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On iOS, choose graphics settings from the device's memory and chip, with an Automatic / Custom choice on the first screen.

**Architecture:** A plain C++ header decides a device class and its settings from three facts (installed memory, Apple GPU family, 120 Hz screen), so it can be tested on any machine. `ios/app.mm` gathers the facts and, while the mode is Automatic, writes the chosen values into the existing saved settings at every launch; the rest of the app keeps reading those settings as today. Any manual change, on the first screen or the in-game Video page, switches the mode to Custom.

**Tech Stack:** C++17 header, Objective-C++ (UIKit, Metal), NSUserDefaults.

**Spec:** `docs/superpowers/specs/2026-12-03-ios-automatic-graphics-design.md`

## Global Constraints

- Strong class: Apple GPU family 7 or newer (A14 and later) and 6 GB or more. Middle: family 4 to 6, or a strong chip with less memory. Older: family 3 (A9 to A10X).
- All classes: Graphics High, Resolution 100%, 120 Hz where the screen has it, Shadows on, Lightmaps on. Water Enhanced only in the strong class.
- Largest textures: Full needs 6 GB or more; otherwise 2K; below 4 GB, 1K.
- 100% resolution stays available on every device. Every manual choice stays available.
- While Automatic, the values come from the device at every launch.
- Existing saved keys keep their names and meanings: `iosGraphicsQuality` (0..2), `iosResolution` (0 = 50%, 1 = 75%, 2 = 100%), `iosFrameRate` (0 = 60, 1 = 120), `iosShadows`, `iosLightmaps`, `iosWater` (0/1).

## Review Focus

- A 6 GB device whose `physicalMemory` reads a little under 6 GiB must still be strong: thresholds are 5.5 GiB for "6 GB" and 3.5 GiB for "4 GB" (test in Task 1).
- A 60 Hz screen must never be given the 120 fps setting (test in Task 1).
- An existing install with no `iosSettingsMode` key starts as Automatic (Task 2, step 3).
- A change on the in-game Video page, including the display mode list, switches to Custom (Task 2, step 4).
- Choosing Automatic again must refresh every control on the first screen to the device's values (Task 3).

---

### Task 1: Device classes and their settings

**Files:**
- Create: `ios/device_graphics.hpp`
- Test: `tests/device_graphics.cpp`
- Modify: `.github/workflows/ios-spike.yml` (Input tests step: compile and run `tests/device_graphics.cpp` with `-Iios`, like `ios_game_import`)

**Interfaces:**
- Produces, in `namespace bf::ios`:
  - `struct DeviceFacts {uint64_t memoryBytes=0; int appleGpuFamily=0; bool fastScreen=false;};`
  - `enum class DeviceClass {Older,Middle,Strong};`
  - `enum class TextureSize {K1,K2,Full};`
  - `struct GraphicsChoices {int quality=2; int resolution=2; int frameRate=0; bool shadows=true,lightmaps=true,enhancedWater=false; TextureSize largestTextures=TextureSize::K2;};` (quality and resolution use the saved keys' indices)
  - `DeviceClass deviceClass(const DeviceFacts&);`
  - `TextureSize largestAllowedTextures(uint64_t memoryBytes);`
  - `GraphicsChoices automaticGraphics(const DeviceFacts&);`

- [ ] **Step 1: Write the failing tests** in `tests/device_graphics.cpp`, in the style of `tests/ios_game_import.cpp`, with `constexpr uint64_t GiB=1ull<<30;`:
  - `theOldIPadKeepsFullResolution`: `{4*GiB,3,true}` gives `Older`, quality 2, resolution 2, frameRate 1, shadows, lightmaps, `!enhancedWater`, `K2`.
  - `aRecentIPhoneGetsEverything`: `{8*GiB,9,true}` gives `Strong`, `enhancedWater`, `Full`, frameRate 1.
  - `aSixGigabytePhoneReadingLowIsStillStrong`: `{uint64_t(5.6*GiB),8,true}` gives `Strong`.
  - `aStrongChipWithLessMemoryIsMiddle`: `{4*GiB,7,false}` gives `Middle`, frameRate 0, `!enhancedWater`, `K2`.
  - `aSixtyHertzScreenStaysAtSixty`: `{8*GiB,9,false}` gives frameRate 0.
  - `smallMemoryLimitsTextures`: `largestAllowedTextures(3*GiB)==K1`, `(4*GiB)==K2`, `(6*GiB)==Full`.

- [ ] **Step 2: Run them and see them fail**

Run (WSL or Mac): `g++ -std=c++17 -Wall -Wextra -Iios tests/device_graphics.cpp -o /tmp/dg && /tmp/dg`
Expected: compile error, `device_graphics.hpp` not found.

- [ ] **Step 3: Implement the header** with the Global Constraints' values; thresholds `5.5*GiB` and `3.5*GiB` as named constants.

- [ ] **Step 4: Run the tests**

Expected: `6 device graphics tests passed`.

- [ ] **Step 5: Commit** (`git add ios/device_graphics.hpp tests/device_graphics.cpp .github/workflows/ios-spike.yml`).

### Task 2: Apply Automatic at launch, switch to Custom on manual changes

**Files:**
- Modify: `ios/app.mm` (the settings helpers near `savedChoice`, `openbf42SetLight`, `openbf42SetGraphicsQuality`, `setDisplayMode:`, and launch at `loadLightChoices();setupView.status=@"Starting…"` and app start)
- Modify: `ios/platform.h` (declare the two new functions)

**Interfaces:**
- Consumes: Task 1's `DeviceFacts`, `automaticGraphics`.
- Produces: `bool openbf42AutomaticGraphics();` and `void openbf42UseAutomaticGraphics(bool automatic);` (true: write the device's values now; false: mark Custom). Saved key `iosSettingsMode` (0 = Automatic, 1 = Custom). `static bf::ios::DeviceFacts currentDeviceFacts();` in `app.mm`: `NSProcessInfo.processInfo.physicalMemory`, the highest `MTLGPUFamilyApple3...Apple9` the default Metal device supports, and `UIScreen.mainScreen.maximumFramesPerSecond>=120`.

- [ ] **Step 1: Add `currentDeviceFacts()` and a static `applyAutomaticGraphics()`** that writes `automaticGraphics(currentDeviceFacts())` into `iosGraphicsQuality`, `iosResolution`, `iosFrameRate`, `iosShadows`, `iosLightmaps`, `iosWater`, then calls `loadLightChoices()`.
- [ ] **Step 2: Call it at app start** (before the first screen is built) when `openbf42AutomaticGraphics()` is true, and log one line: `[graphics] automatic: <class> <memory> GB, GPU family <n>`.
- [ ] **Step 3: Default:** a missing `iosSettingsMode` key reads as Automatic.
- [ ] **Step 4: Mark Custom** inside `openbf42SetLight`, `openbf42SetGraphicsQuality` and the display mode setter used by the Video page.
- [ ] **Step 5: Verify on the PC:** the shell compiles on GitHub (Compile the iOS app shell step); locally run Task 1's tests again.
- [ ] **Step 6: Commit.**

### Task 3: The Settings row on the first screen

**Files:**
- Modify: `ios/setup_view.mm`, `ios/setup_view.h`

**Interfaces:**
- Consumes: Task 2's `openbf42AutomaticGraphics()`, `openbf42UseAutomaticGraphics(bool)` (declared in `ios/platform.h`; `setup_view.mm` may include it or receive a block from `app.mm`, builder's choice).

- [ ] **Step 1: Add a top row `Settings`: `Automatic` / `Custom`** above Graphics, showing `openbf42AutomaticGraphics()`.
- [ ] **Step 2: Choosing Automatic** calls `openbf42UseAutomaticGraphics(true)` and sets every graphics control (Graphics, Resolution, Frame rate, Shadows, Water) to its saved value. **Choosing Custom** only records Custom.
- [ ] **Step 3: Changing Graphics, Resolution, Frame rate, Shadows or Water** records Custom and shows Custom in the new row; look speed, inverted look and performance numbers don't.
- [ ] **Step 4: Verify:** GitHub build passes, IPA verified with `scratchpad/merge215/verify.py`; on device: first launch shows Automatic with the class values, a change shows Custom, Automatic restores.
- [ ] **Step 5: Commit**, bump `ios/Info.plist` to the next version.

The "Largest textures" control (1K / 2K / Full, with Full greyed out and its reason below 6 GB) comes with the HD Remaster import, the first thing it affects. This plan only provides `largestAllowedTextures` and the automatic value.
