# OpenBF42 on iPhone and iPad: design

Status: approved 2026-12-03. Work in progress; any progress is a fine first release.

## Intent

Play Battlefield 1942 on iPhone and iPad, built on the native Mac client in this repository. The BF1942 community installs it by sideloading an IPA from GitHub and supplies its own game files. The throwaway test app showed that the engine and renderer run well on an iPhone 15 Pro Max and a 10.5-inch iPad Pro (A10X, 2017).

## Goals

- Singleplayer, multiplayer and custom mods working with a Bluetooth keyboard and mouse.
- The original BF1942 menus.
- Keep the Xbox controller that already works.

## Not in version 1

- Touch controls for playing. Touch in menus is fine.
- Battlefield Vietnam. Keep the iOS files separate so some of them could be reused later, and build nothing for it now.
- Game modes the engine does not have yet. Upstream supports Conquest and Co-op.
- Every mod. Start with ones upstream reports as working, such as Desert Combat.

## Things to avoid

- Shipping or linking game files, CD keys, or anyone's signing certificate.
- Large rewrites of upstream files that make their updates hard to merge.

## Constraints

- iOS/iPadOS 17.0 and later, arm64. Built on GitHub's Intel Mac runner.
- GPL-3.0-or-later. Each release points to the exact source it was built from.
- Unofficial; our own name and icon.

## Approaches considered

1. **Reuse the Mac view, menu and online code (chosen).** Compile `TerrainView` and its menu, server, join and key-binding files for iOS, with iOS versions of the Mac-only parts: input events, pop-ups, window titles and the cursor. More fiddly at first, but menus, mods and multiplayer come along with it.
2. **New iOS menus on the test app.** Faster to start, but joining servers, profiles and options would have to be rebuilt, and it would not feel like BF1942.
3. **Run the Mac app as it is.** Not possible on iPhone or iPad.

## How it fits together

- Shared engine and renderer: unchanged, with small iOS guards as now.
- `ios/`: app start-up, input from keyboard, mouse, controller and touch, pop-ups, and later the game-folder picker.
- Game files: `Documents/Data`, filled by the in-app folder picker or by hand. Music and Movies are needed too: joining a server reads the movie sizes.
- Audit and test-only code in the menu files stays Mac-only.

## Order

1. **Keyboard and mouse** (details below).
2. **Original menus and singleplayer.** First release is possible any time after this.
3. **Mods.** Custom Game list, starting with Desert Combat.
4. **Multiplayer.** Server browser, joining, and players entering their own CD keys on the device.
5. **Game-folder picker.** Choose a BF1942 folder in the Files app, copy what is needed, and say plainly what is missing.

Step 1 passed on both devices with version 0.3. Steps 2 to 5 were built together as version 0.4, which has run on both devices: menus, singleplayer with 63 bots, the server list, and the keyboard, mouse and CD keys on the iPhone.

Version 0.5 reuses animated vertex buffers and indexes the bots' information lookup, after a processor report showed both as the main cost with 63 bots. It adds a new first screen, on-screen typing in menus and log sharing.

Version 0.6 corrects sound panning, opens the original Sound, Video and Credits pages, keeps the server details working, adds 60 or 120 frames a second and an app icon, and shows one of the player's own loading pictures on the first screen. Version 0.6 has been played on the iPad: 63 bots on El Alamein ran at about 60 frames a second, against 32 in 0.4, and every server join stopped after the map had loaded.

Version 0.7 fixes the two checks that stopped those joins, spreads the on-foot view over the drawn frames, draws the baked light of buildings and the shadows of soldiers and vehicles (both switchable), and fixes the credits' text, the map name in the co-op title and water showing through the ground on maps with a short view. It compiles and passes its tests, including a compile of the shaders; it has not been run on a device yet.

Version 0.7.1 merges OpenBF42 Client build 215 (308f7a3). Night lighting uses fragment buffer 12, so the shadow view moved to 15. Swaying trees keep local positions, so baked light and shadows have tree versions of their pipelines. Both are off on night maps. The iOS SDK has no expat; `ios/expat.h` offers the calls that are used on top of libxml2, and `tests/growth_xml.cpp` runs against both. The master server address is on the first screen. It compiles and passes its tests; it has not been run on a device yet.

Version 0.7.1 has been played on the iPad (90 to 120 frames a second drawn). Version 0.7.2 smooths the player's own vehicle between simulation steps in local rounds, the same way as walking: the view from inside, the vehicle, its crew and the flashes at its guns. It takes the menu movie only from the active mod's own folder, as the original BfBinkNode does, doubles the baked light of buildings, and lets P pause a local round. It has not been run on a device yet.

Version 0.8 adds optional Enhanced water, chosen on the first screen and read when a map loads. It keeps the map's own water colours and textures and adds six travelling waves around the map's scroll direction (normals only, so the water stays where the simulation has it), a sky reflection weighted by Fresnel (fog colour at the horizon, the sky texture's average overhead), a sun glint in the map's highlight colour and foam within 16 m of land, using the shoreline detail a mod's surf already loads. Waves shorter than a few pixels fade out. Night maps, the underwater view and finite water keep their own shaders. The maths is in `src/enhanced_water.inc`, shared by the shader and `tests/enhanced_water.cpp`. It was written for this client, modelled on the look of a community UE5 remaster without using its files or Epic's Water plugin. 0.8 also carries two fixes made for 0.7.3: the flyby camera keeps its place and aims at the smoothed vehicle, and online delta corrections read the baseline where each property group saved it (the Desert Combat AH-64 stopped the client). It has not been run on a device yet.

Version 0.8.2 changes Enhanced water after the user's verdict ("looks ok"; the game's water textures should not be used). `waterShade` in `src/enhanced_water.inc` now makes the whole colour: the textures' average colour made 1.8 times as colourful (`bf::waterHue`, once per map), the map's shallow and deep tints by depth, brighter shallows and richer deep water, the map's alpha depths per pixel, light relative to the map's own, procedural ripples, patches, gusts and foam pattern, light through waves, a GGX-style sun highlight, shore foam and sparse whitecaps. The same function drew PC preview pictures from the real map settings before the build. It is built on 0.8.1 (steady outside cameras, shadows on vehicles). It has not been run on a device yet.

Version 0.8.3 is 0.8.2 plus automatic graphics per device (made in another session on branch ios-081): Settings Automatic or Custom on the first screen, the device's choices applied at launch while Automatic. Automatic turns Enhanced water on only for the strongest class, so existing installs on older devices go back to Original water once. It has not been run on a device yet.

Version 0.9.0 adds HD Remaster textures (`docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md`). The player re-imports the game folder: files already on the device are skipped, and texture archives whose largest textures are over 1024 px go to an HD Textures folder beside Data. A Textures switch (Original or HD) picks which archives are mounted, and a Texture size choice (1K, 2K, Full) limits every world texture as it loads, greyed above what the device can hold (Full needs BC support and 6 GB). On GPUs that sample DXT directly, world textures stay compressed. A safety net shrinks the rest of a level's textures when less than 600 MB is left. It has not been run on a device yet.

Version 0.10.0 adds rumble and gyro aiming and smooths the player's vehicle parts (`docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md`). In games with bots the player's turrets, guns and look-around camera are blended between steps like the vehicle body, and the first-person view and cockpit are placed from those parts; outside views spread their swing over the step. Rumble follows the game's own signals (each weapon's camera shake, health dropping, blasts within 60 m, the vehicle's damage and a light engine rumble) on the controller's grips and Xbox right trigger, or the iPhone when no controller can rumble. Gyro aiming uses the controller's sensor or the device's, turning about gravity, 1:1 at Normal from the game's own mouse maths. It also brings remappable controller buttons and analog left-stick movement (`docs/superpowers/specs/2026-12-04-ios-controller-layout-design.md`: vehicles by the amount pushed, soldiers in eight directions with a light push walking, online unchanged), a Metal HUD switch, water v3 (no repeating lattice, from its own session), and fixes from the 0.9.0 test: the Sound page's second page, a hover tick in the spawn menu, menu sound errors in the log, and torpedo streaks staying on the sea. It has not been run on a device yet. Later: online vehicle smoothing and the in-game console (~), both asked for by the user.

Asked for next: optional enhanced graphics, such as better water, particles and shadows, with the original look kept when they are off.

## Step 1: keyboard and mouse test

Add input to the current test app, since it is the quickest way to learn what each device allows.

- Keyboard: `GCKeyboard`, translated to the Mac key codes the engine already expects.
- Mouse: `GCMouse` movement, buttons and wheel, plus a request to lock the pointer while playing. Show on screen whether the lock was granted and whether raw movement arrives.
- Play with them: WASD, jump, crouch, prone, reload, use, weapon keys, mouse-look, fire and alternate fire. The pointer works in the spawn menu.
- The controller keeps working.

Done when the iPad can be played with keyboard and mouse, and we know whether the iPhone can. If the iPhone does not give games raw mouse movement, the iPhone stays controller-first and the iPad is the keyboard-and-mouse device.

## Left to whoever builds it

How Mac-style input events are represented on iOS, the exact key table, mouse sensitivity defaults, and how pop-ups are presented.

## Known open points

- Keyboard and mouse on iPad: playable with version 0.3 (10.5-inch iPad Pro, iPadOS 17.7). iPadOS locked the pointer and delivered raw movement.
- Keyboard and mouse on iPhone: works with version 0.3 (iPhone 15 Pro Max, iOS 27.0.1), reported by the tester; no log yet, and whether AssistiveTouch was needed is not recorded.
- Slow memory creep of about 4 MB a minute in the iPad test. Not looked into yet.
- Frame rate with 63 bots on the iPad, and on larger maps.
