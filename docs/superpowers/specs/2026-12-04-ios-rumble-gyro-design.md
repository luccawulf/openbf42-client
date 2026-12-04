# Rumble, gyro aiming and smooth vehicle parts on iOS: design

Date: 2026-12-04. Status: approved by the user ("I think this is fine"). Branch: `ios-rumble-gyro`, from `ios-port` 0.9.0.
Version: 0.10.0.

## Why

These are the next items on the user's list after HD textures: rumble and gyro aiming. The 0.9.0
test also found one problem. A tank turret, a mounted gun, and looking around in a jeep or a plane
all still move at the game's 30 steps a second, while everything else is smooth.

## Approaches

For gyro aiming, three sources were considered: the controller's motion sensor, the device's own
(tilting the iPhone or iPad), or both. **The user chose both, switchable.**

For rumble, two ways of finding what to rumble on were considered:
- Tuning our own list of events.
- **Chosen: following the game's own signals.** Rumble uses:
  - the camera shake the game's files set for each weapon,
  - the player's health dropping,
  - explosions, weaker with distance,
  - the player's vehicle.

  This way the strength comes from the original tuning and mods get it for free.

## Goals

### Smooth vehicle parts (bug fix)

In games with bots, the player's own vehicle is drawn as one smoothed piece:
- Every part that turns on it, such as a turret, gun or camera mount, is blended between the last two
  steps, as the vehicle body already is.
- In first person, the view and the cockpit are both placed from those blended parts. Today the
  cockpit follows the view's own smoothing, so when the player looks around it swings and snaps
  back at every step.
- Outside views spread the camera's jump at each step over the step, so swinging around the vehicle
  is smooth. They still aim at the vehicle as drawn, as 0.8.1 made them.

### Rumble

A **Rumble: Off / On** choice on the first screen, On by default. It uses:
- the controller's motors when it has them (Xbox: grips and triggers; DualSense and DualShock 4:
  grips),
- otherwise the iPhone's own vibration (an iPad has none).

It rumbles for:
- **Shots:**
  - each shot of the player's weapon or vehicle gun, as strong as the camera shake the game gives
    that weapon (rifles light, cannons heavy),
  - a short pulse in the right trigger on Xbox controllers.
- **Hits taken:** the player's health dropping, stronger for more damage.
- **Explosions near the player:** fading with distance, nothing beyond about 60 m. The engine counts
  explosions today; it will also record where each one happened.
- **The player's vehicle:**
  - damage to it (crashes, hard landings, hits),
  - a light engine rumble on land and water that follows throttle and speed.

Rumble stops in menus, when paused, when dead, and when the app goes to the background.

### Gyro aiming

- **Gyro aiming: Off / Controller / Device** on the first screen, Off by default.
  - Controller uses the motion sensor of a DualSense, DualShock 4 or Switch Pro controller.
  - Device uses the iPhone's or iPad's own gyroscope.
  - A choice is greyed out when nothing connected has that sensor.
- **Gyro speed: Slow / Normal / Fast.** Normal turns the view as far as the controller or device
  turns (1:1, from the game's own mouse-to-angle maths). Slow is half that, Fast is double.
- **Gyro: Always / While aiming.** While aiming means while the left trigger is held.
- Gyro adds to the right stick: it works wherever the stick aims, in menus never.
- Turning left or right turns the view, and tilting forward or back looks up or down, measured
  against gravity. Holding the device upright or flat feels the same, in either landscape direction.

## Not part of this

- Touch controls.
- Online vehicle smoothing: online vehicles still aren't smoothed between steps, and this batch
  doesn't change that. The user wants it later.
- DualSense adaptive triggers.
- Rumble for the Mac build. The Mac keeps everything as it is.

## How it is split

- Plain C++, tested on any machine:
  - the part blending (`src/view_smoothing.hpp`),
  - the mix that turns events into motor strengths over time (`ios/rumble_mix.hpp`),
  - the gyro maths, from rotation rates and gravity to a look movement (`ios/gyro_look.hpp`).
- The engine records explosion positions next to its existing counter.
- The renderer exposes, once per frame:
  - the player's shake strength,
  - their health,
  - their vehicle's health, throttle and speed,
  - new explosions.
- The app reads those values and drives Core Haptics through the controller's haptics or the
  phone's, and reads `GCMotion` or Core Motion for gyro.

## Left to the builder

- Exact strengths, pulse lengths and the engine-rumble level, to be tuned after the device test.
- The gravity filter for controllers that report only raw acceleration.
- Names.

## Testing

Unit tests:
- Part blending: halfway between two poses, no flips across 180°, translation blended.
- Rumble mix: a shot pulse decays, damage scales, explosions fade with distance and stop at about
  60 m, and silence in menus.
- Gyro: 1:1 at Normal, upright and flat give the same yaw, both landscape directions, and nothing
  while not aiming when set to While aiming.

Device test (the user):
- A tank turret, a mounted MG, and looking around in a jeep and a plane, in first person and from
  outside.
- Rumble with the Xbox controller.
- Gyro with whatever has a sensor: the iPhone itself, or a PlayStation or Switch controller if
  there is one.
