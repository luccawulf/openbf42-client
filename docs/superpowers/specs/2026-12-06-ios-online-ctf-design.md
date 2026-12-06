# Online Capture the Flag (0.20.0) — design

Approved in chat on 2026-12-06 ("Go ahead with this design").

## Intent

The user wants to join existing online Battlefield 1942 servers that run Capture the Flag (game mode 1),
on an iPhone or iPad. The server runs the rules; the client must load the CTF version of the map,
survive the CTF-specific network traffic, and show what is happening.

Non-goals: hosting CTF, bots in CTF, Team Deathmatch.
Anti-goal: anything that changes how Conquest or Co-op behave online or offline.

## What blocks it today

1. The server ghosts each flag (`Flag` template, class 0x949a, network info `FlagBodyInfo`).
   The client has no constructor and no network class for it, so it disconnects.
2. Server event 0x1e (a flag was taken or dropped) is not parsed, so the client disconnects
   with "Multiplayer startup event 30 is not implemented yet".
3. The remote level always uses the `Conquest` folder for vehicles, spawns and the combat area.

## Findings from the original program (BF1942.exe 1.61, Windows)

- Network class 0x985d is `dice.ref2.world.Networkable.Item` (factory 0x4f2f20, receive 0x55da80).
  `Flag` (constructor 0x552ff0) keeps Item's `initNetworkableComp` (0x54ddc0), so flags use it.
  Its read: a 5-bit mask; bit 0 position as three raw 32-bit floats; bit 1 a raw 32-bit owner id
  (Item interface +0x14, the carrier, -1 when free); bit 2 a raw 32-bit value (interface +0x1c,
  stored only); bit 3 a bool (enable/disable); bit 4 a raw 32-bit team (object +0xe0).
- Event 0x1e reads a bool then an 8-bit player id (read 0x4a4770). The client handler
  (0x493ef7) announces "stole the flag" when the bool is set and "dropped the flag" when not.
- Score messages: reason 0 announces "captured the flag", reason 2 "returned the flag"
  (0x4ad8b2..0x4ad918).
- Announcement index (CTF.ssc patch order and the switch at 0x6e4393): stole 0/1, captured 2/3,
  returned 4/5, dropped 6/7. The first of each pair is used when the player is on team 1 for
  stole, captured and returned; for dropped the original passes 6 for a team-2 player and 7 for team 1.
- Item pickup (0x54dc00) adds the item to the soldier's inventory, as for kits.
- Text: lexicon `STOLE_THE_FLAG`, `DROPPED_THE_FLAG`, `CAPTURED_THE_FLAG`, `RETURNED_THE_FLAG`, `CTF`.

## Design

1. **Load CTF properly.** Remote levels use the mode folder named by the server's startup script
   (`Ctf.con` → `Ctf`) for vehicles, soldier spawns and the combat area. The loading screen says
   CAPTURE THE FLAG. (The radio menu already uses mode 1; the review showed that feeding it the
   real mode would change Conquest's radio, so it is left alone.)
2. **Flags.** The client builds `Flag` objects and decodes their Item network state. A free flag sits
   where the server puts it (on its pole or where it was dropped). A carried flag follows its carrier.
3. **HUD.** `AxisFlagIcon` / `AlliedFlagIcon` show while the local player carries that team's flag
   (my call; the original HUD logic was not traced).
4. **Events.** Event 0x1e and score reasons 0 and 2 (CTF only) show the original messages and play
   the CTF.ssc voice lines.
5. **Safety.** A held flag never reaches code that expects a firearm. The log records flag events.

## Calls I made

- Flag templates' `team`, `radius` and `TimeToReSpawn` are kept (`ItemFlagTemplate`); the
  flag's `AnimatedBundle` child (its cloth) is built like other bundle children.
- Score reasons 0 and 2 announce only when the server's mode is CTF.
- The carried-flag icons mean "you carry it".
- The Item class registration records the Windows factory address 0x4f2f20, since the Mac address
  the rest of the project cites is not known.

## Testing

Unit tests for the pure parts (mode folder, event parse, Item decode, announcement index, HUD icons).
The real check is a device test on a live CTF server (several are listed, often empty; a flag can be
taken and captured alone).
