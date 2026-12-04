# Controller button remapping and analog movement on iOS: design

Date: 2026-12-04. Status: approved by the user ("Approve, build it"), with the calls below made while building. Goes into the same test version as rumble and gyro
(0.10.0), on branch `ios-rumble-gyro`.

## Why

The user, while testing 0.9.0:
- "I also want there to be a way to remap the controller buttons too, I dont like that the right
  trigger is the fire button"
- "make sure the controller inputs are analogue, the game supports it (what I mean is any value
  from 0-100 basically, not just 0 or 100 like on a keyboard)"

Today the layout is fixed in code (`ios/app.mm` `pollController`). The left stick presses W, A, S
or D only once it is pushed past 35% (`ios/play_input.hpp` `padKeys`). The game itself takes partial
values: a soldier's forward and strafe, and a vehicle's throttle and steering, are amounts, not
on/off.

## What it does

### Remapping

- A **Controller buttons…** button on the first screen opens a list of the game's actions, each with
  the button it is on: fire, alternate fire (zoom), jump, crouch, prone, reload, use or enter, next
  and previous weapon, map, camera, parachute, kit, scoreboard, and spawn menu (tap) or main menu
  (hold).
- To change one, the player taps the action, then presses the button they want. If that button
  already had an action, the two swap, so nothing is ever left without a button.
- Every button on the controller can take any action: A, B, X and Y, both shoulders, both
  triggers, both stick presses, the four d-pad directions, Menu and Options.
- **Reset to default** brings back today's layout. The default stays as it is now.
- The layout is saved on the device and used in the game and in the game's menus.

### Analog movement

- The left stick sets movement as a share of full, from 0 to 100%, wherever W, A, S and D act:
  - a soldier's walking speed and strafing,
  - a jeep's, tank's or boat's throttle and steering,
  - a plane's throttle and rudder.
- A small dead zone in the centre (about 10%) stops a resting stick from creeping.
- The right stick already turns the view by how far it is pushed, and gyro adds to it; neither
  changes.
- Keyboards still press full strength. Whichever input moves further wins.

## Calls made while building

- **On foot, a light push walks and a full push runs.** The original soldier only uses the direction
  of its movement input: it ramps up to full speed the same way whichever amount it gets
  (`SoldierMotion::advance`), and the client accepts only whole values for a soldier. A light push
  (under 60%) uses the game's own walk, as Shift does.
- **Vehicles get the real amount.** Throttle and steering are amounts in the engine, so jeeps, tanks,
  boats and planes get 0 to 100%.
- **Online keeps today's stick for now.** Online input runs through a separate path, so there the
  stick still presses W, A, S and D. Remapping works online too.
- **Menu navigation stays fixed.** In menus the left stick moves the pointer, A clicks, B goes back
  and the shoulders scroll. Remapping covers the actions in the game, and the Menu button's spawn
  menu and main menu.

## Not part of this

- Rebinding analog axes (moving the stick's job to the other stick). Only buttons are remapped.
- Trigger pressure as analog throttle.
- Remapping keyboards: the game's own Controls page already does that.

## Left to the builder

- Where in the engine the stick's share enters (the same place W, A, S and D are turned into
  controls, so every vehicle and the soldier get it).
- The dead zone's exact size.
- How the list looks, within the first screen's style.

## Testing

Unit tests:
- The layout table: default equals today's, a swap keeps every action on one button, and reset.
- The stick's share: the dead zone, full push gives 100%, half push gives 50%.

Device test: put Fire on another button and play; walk slowly with a light push; drive a jeep and
a tank gently; fly a plane on partial throttle.
