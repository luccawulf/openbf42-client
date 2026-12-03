# iOS Keyboard and Mouse Test Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Play the iOS test app with a Bluetooth keyboard and mouse, and find out what each device allows.

**Architecture:** A small plain-C++ class collects keyboard and mouse events and hands them over once per frame. An Objective-C++ reader feeds it from `GCKeyboard` and `GCMouse`. The existing view controller merges that with the controller and drives the renderer fields it already uses.

**Tech Stack:** C++17, Objective-C++ (ARC), GameController, UIKit pointer lock, GitHub Actions Intel Mac runner.

**Spec:** `docs/superpowers/specs/2026-12-03-ios-port-design.md` (step 1)

## Global Constraints

- iOS/iPadOS 17.0 and later, arm64. No game files, CD keys or certificates in the repository.
- iOS code stays in `ios/`. No changes to `src/` in this plan.
- The Xbox controller keeps working, also with a keyboard and mouse connected.
- App version becomes 0.3, build 3, in `ios/Info.plist`.
- Commits use the repository's configured no-reply address.

## Review Focus

1. Controller connected but idle while W is held: the soldier keeps walking.
2. App loses focus, or the keyboard disconnects, with a key held: nothing stays stuck.
3. Keyboard or mouse connected after the map has loaded: it works without a restart.
4. Slow mouse and wheel movement arrives in fractions: it adds up and is not lost.
5. Pointer lock refused: the status line says so, and the menu can still be clicked.

---

### Task 1: Input collector and key table

**Files:**
- Create: `ios/desktop_input.hpp` (no Apple headers, so it compiles on any machine)
- Create: `tests/ios_desktop_input.cpp`
- Modify: `.github/workflows/ios-spike.yml` (add `ios-port` to the push branches; run this test before the app shell step)

**Interfaces:**
- Produces, in namespace `bf::ios`:
  - `std::optional<unsigned short> macKeyFromHid(long usage)`: USB HID keyboard usage (the value of `GCKeyCode`) to the Mac virtual key code used by `frontMacKey` in `src/front_key_bindings.cpp`. Cover every key in that table that has an HID usage.
  - `struct DesktopFrame { std::set<unsigned short> held; std::vector<unsigned short> pressed; float mouseX=0, mouseY=0; int wheel=0; bool left=false, right=false, leftPressed=false; unsigned moves=0; };` `mouseY` is positive downward, as the renderer expects.
  - `class DesktopInput { void key(long usage,bool down); void mouseMoved(float dx,float dyUp); void mouseButton(int index,bool down); void scrolled(float amountUp); void clear(); DesktopFrame take(); };` Button 0 is left and 1 is right. `take()` returns held state plus everything since the last call. `clear()` releases everything and drops pending movement. `wheel` is whole notches, and the remainder is kept.

- [ ] **Step 1: Write the failing test** `tests/ios_desktop_input.cpp`, using `assert`, with these cases:

```cpp
assert(*macKeyFromHid(0x1A)==13); assert(*macKeyFromHid(0x04)==0);   // W, A
assert(*macKeyFromHid(0x16)==1);  assert(*macKeyFromHid(0x07)==2);   // S, D
assert(*macKeyFromHid(0x08)==14); assert(*macKeyFromHid(0x15)==15);  // E, R
assert(*macKeyFromHid(0x22)==23); assert(*macKeyFromHid(0x23)==22);  // 5, 6 are swapped on Mac
assert(*macKeyFromHid(0x2C)==49); assert(*macKeyFromHid(0x29)==53);  // Space, Escape
assert(*macKeyFromHid(0xE0)==59); assert(*macKeyFromHid(0xE1)==56);  // left Ctrl, left Shift
assert(*macKeyFromHid(0x52)==126); assert(!macKeyFromHid(0x03));     // Up, unknown
DesktopInput in;
in.key(0x1A,true); in.key(0x1A,true);                                 // repeat is one press
auto f=in.take(); assert(f.held.count(13)&&f.pressed.size()==1);
f=in.take(); assert(f.held.count(13)&&f.pressed.empty());             // still held, no new press
in.clear(); assert(in.take().held.empty());                           // nothing stuck
in.mouseMoved(.4f,.25f); in.mouseMoved(.4f,.25f);
f=in.take(); assert(std::fabs(f.mouseX-.8f)<1e-5f&&std::fabs(f.mouseY+.5f)<1e-5f&&f.moves==2);
in.scrolled(.6f); assert(in.take().wheel==0); in.scrolled(.6f); assert(in.take().wheel==1);
in.mouseButton(0,true); in.mouseButton(0,false);
f=in.take(); assert(!f.left&&f.leftPressed);                          // a quick click is not missed
```

- [ ] **Step 2: Run it and see it fail**

Run: `mkdir -p build && g++ -std=c++17 -Iios tests/ios_desktop_input.cpp -o build/ios_desktop_input`
Expected: FAIL, `desktop_input.hpp` not found.

- [ ] **Step 3: Write `ios/desktop_input.hpp`** to the interface above.

- [ ] **Step 4: Run it and see it pass**

Run: `g++ -std=c++17 -Wall -Iios tests/ios_desktop_input.cpp -o build/ios_desktop_input && ./build/ios_desktop_input && echo PASS`
Expected: `PASS`

- [ ] **Step 5: Add the workflow changes and commit**

```bash
git add ios/desktop_input.hpp tests/ios_desktop_input.cpp .github/workflows/ios-spike.yml
git commit -m "Add keyboard and mouse input collector for iOS"
```

### Task 2: Play with keyboard and mouse in the app

**Files:**
- Create: `ios/desktop_input_reader.h`, `ios/desktop_input_reader.mm`
- Modify: `ios/app.mm` (view controller), `ios/Makefile` (build and link the reader), `ios/Info.plist` (version 0.3, build 3)

**Interfaces:**
- Consumes: `bf::ios::DesktopInput`, `bf::ios::DesktopFrame`.
- Produces: `@interface DesktopInputReader : NSObject`, `- (void)start;` `- (void)clear;` `- (bf::ios::DesktopFrame)takeFrame;` `@property(readonly) BOOL keyboardConnected, mouseConnected;`

- [ ] **Step 1: Write the reader.** Handlers on the main queue. Attach to devices already connected and to `GCKeyboardDidConnect`/`GCMouseDidConnect`. On either disconnect notification, call `clear`.

- [ ] **Step 2: Replace `pollController:` with one merged poll.** Each frame, build the full set of held keys from the keyboard and the controller, then assign `renderer->keys` once. Fire is left button or RT; alternate fire is right button or LT. Movement adds together.

| Input | Renderer action |
|---|---|
| W A S D, arrows, E (use), G (kit), Shift (walk), Ctrl (crouch) | held codes 13, 0, 1, 2, 123-126, 14, 5, 56/60, 59/62 in `keys`. Either Ctrl is inserted as 59. |
| Space | `pendingControls.jump`; also held as 49 in aircraft |
| Z / R | `pendingControls.prone` / `pendingReload` |
| 1-9 | on foot, 1-6 set `pendingSeat` and 9 sets `pendingControls.parachute`; in a vehicle, 1-9 set `pendingSeat` |
| Wheel | `pendingItemScroll`, up is previous |
| Mouse movement | `pendingControls.mouseX/mouseY`, sensitivity 1.0 |
| M / N / C | full map / map zoom / next vehicle camera |
| Tab held / Enter | scoreboard / `menuEnter` |
| F1-F8 | held codes in `radioKeys` |

- [ ] **Step 3: Menu pointer.** In the spawn menu, a locked mouse moves `menuMouse` by its movement, clamped to 0-799 by 0-599, and left click calls `menuClick:button:1`. When unlocked, a `UIHoverGestureRecognizer` sets `menuMouse`, and clicks arrive as the touches already handled.

- [ ] **Step 4: Pointer lock.** Override `prefersPointerLocked` to return YES while a map is open, and call `setNeedsUpdateOfPrefersPointerLocked` when a map opens. Escape toggles the preference so the pointer can be released.

- [ ] **Step 5: Status line.** Add a second line to `stats` and the log each second: `keyboard yes/no  mouse yes/no  pointer locked/free  mouse N moves/s`.

- [ ] **Step 6: Clear input** in `setActiveState:` when the app becomes inactive.

- [ ] **Step 7: Commit.** `git commit -m "Play the iOS test app with keyboard and mouse"`

- [ ] **Step 8: Push `ios-port` (the user agreed to this with the plan) and build.**

Run: `gh run watch --repo luccawulf/openbf42-client --exit-status <run id>`
Expected: success, with an `OpenBF42Test-ipa-macos-26-intel` artifact, version 0.3.

### Task 3: Try it on both devices

**Files:**
- Modify: `docs/superpowers/specs/2026-12-03-ios-port-design.md` (record the result under "Known open points")

- [ ] **Step 1: iPad and iPhone checks with the user.** On Wake with 15 bots: walk, look, fire, reload, jump, crouch, prone, drive a jeep, click through the spawn menu. Repeat walking with the controller connected and idle. Switch apps with W held and come back. Turn the keyboard off and on with the map loaded.
Expected: each works, or is written down as failing.

- [ ] **Step 2: Read the logs.** Expected on the iPad: `pointer locked` and a non-zero moves/s while the mouse moves. On the iPhone, record what it actually says.

- [ ] **Step 3: Record the result in the design** (iPad playable yes/no; iPhone mouse yes/no) and commit with `[skip ci]`.
