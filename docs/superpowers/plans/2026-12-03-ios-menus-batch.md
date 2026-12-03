# iOS Menus, Singleplayer, Mods and Multiplayer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**Goal:** The original BF1942 menus on iPhone and iPad, with singleplayer, mods, multiplayer and an in-app game-folder picker, in one version (0.4) that the user tests once at the end.

**Architecture:** `TerrainView` and its menu, server, join, chat and key-binding files compile for iOS unchanged where possible. `ios/` provides stand-ins for the AppKit names they use and turns keyboard, mouse, controller and touch into the Mac-style events they expect. Audit code stays Mac-only.

**Tech Stack:** C++17, Objective-C++ (ARC), UIKit, GameController, MetalKit, GitHub Actions.

**Spec:** `docs/superpowers/specs/2026-12-03-ios-port-design.md` (steps 2 to 5). The user chose Native execution and asked for a large batch with no device tests in between.

## Global Constraints

- iOS/iPadOS 17.0 and later, arm64. No game files, CD keys or certificates in the repository or the IPA.
- The Mac client must still compile; CI compiles `build/viewer.o`.
- Changes to `src/` are guards and small hooks only, so upstream updates merge easily.
- CD keys are typed by the player on the device and stay there.
- Version 0.4, build 4.

## Review Focus

1. Keyboard and controller both used: releasing on one never releases a key held on the other.
2. Typing a name or chat line: each key is entered once, with the keyboard's own layout, and does not also move the soldier.
3. A map that fails to load returns to the menu with a message instead of closing the app.
4. Leaving the app during a round or while joining a server: it comes back, or returns to the menu with a message.
5. A wrong, partial or huge folder in the picker: plain message, nothing half-copied left behind, free space checked first.

---

### Task 1: Testable pieces

**Files:** Create `ios/held_sources.hpp`, `ios/game_import.hpp`; extend `tests/ios_desktop_input.cpp`; create `tests/ios_game_import.cpp`; add both to the workflow.

**Interfaces (namespace `bf::ios`):**
- `class HeldSources { bool press(int source,unsigned short code); bool release(int source,unsigned short code); std::vector<unsigned short> releaseAll(int source); }`: `press` is true only when no other source held the key; `release` is true only when the last source let go; `releaseAll` returns the codes that actually went up.
- `enum class ImportKind {Game,Mod,Unknown};`
- `struct ImportPlan { ImportKind kind; std::filesystem::path source; std::string modName,problem; uint64_t bytes; std::vector<std::pair<std::filesystem::path,std::filesystem::path>> files; };`
- `ImportPlan planImport(const std::filesystem::path& picked);`: a folder holding `BF1942.exe` and `Mods/bf1942` (any letter case), or one level above it, is a game; a folder with its own `init.con` is a mod. DLLs, programs and logs are skipped; music and movies are kept (changed during the build). Targets are relative to `Data`.

- [x] Tests first for: keys shared by two sources; `releaseAll`; a game folder in mixed case; a parent folder; a mod folder; an unrelated folder; a game missing `BF1942.exe`; skipped file types. See them fail, implement, see them pass, commit.

### Task 2: AppKit stand-ins

**Files:** Create `ios/appkit_shim.h`, `ios/appkit_shim.mm`; fold `ios/platform.h` into it; guard `src/viewer.mm`, `src/client_*.inc`.

- [x] Geometry names (`NSPoint`, `NSRect`, `NSMakeRect`, ...), `NSEvent` (`keyCode`, `characters`, `modifierFlags`, `buttonNumber`, `deltaX/Y`, `scrollingDeltaY`, `locationInWindow` with y up, `clickCount`, `type`), `NSApp` (`running`, `isActive`, `currentEvent`, `terminate:`, event pump), `NSAlert` with buttons and secure text fields shown as a `UIAlertController`, `NSPasteboard`, `NSCursor`, and `UIWindow` additions (`title`, `subtitle`, `mouseLocationOutsideOfEventStream`, ...).
- [x] Guard audits, Mac menus, trackers and cursor code. iOS versions of `updateCursorPresentation`, `centerMouse` and mouse capture (pointer lock).
- [x] Compile on GitHub until the app shell and `build/viewer.o` both pass. Commit.

### Task 3: App shell

**Files:** Rewrite `ios/app.mm`.

- [x] Game data found: start exactly like the Mac client (`initForMenu:`, `TerrainView`, `bindDeploymentControls`, `showStartupMenu`). Otherwise show the setup screen.
- [x] Input queue drained once per frame and by the loading pump: keyboard (`GCKeyboard`; `UIKey` for text), mouse, controller as key and mouse events, touch as menu clicks.
- [x] App switching: focus handling as on the Mac; hosted rounds pause, remote sessions may time out with a message.
- [x] Status line off by default and toggled from setup; the log stays.

### Task 4: Game-folder picker and mods

- [x] `UIDocumentPickerViewController` for folders, `planImport`, free-space check, copy on a background queue to a temporary folder, then move into `Data`. Plain messages for every `problem`. Mods go to `Data/Mods/<name>`.
- [x] An "Add game files or a mod" button on the setup screen.

### Task 5: Step 1 deferred minors

- [x] Pointer lock requested again when the app becomes active and when a mouse connects; keyboard attached from the notification; mouse ignored while released with Escape; quick taps kept for one simulation step; start text no longer says to connect a controller first.

### Task 6: Build, review, hand over

- [x] Version 0.4; engine tests on this PC; Mac `viewer.o`; IPA; one fresh whole-branch review with the Review Focus above; one fix pass; IPA to the iPad and the user; one combined test list.
