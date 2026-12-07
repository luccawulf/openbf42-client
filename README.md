<img src="resources/OpenBF42.png" width="88" height="88" alt="Olive green OpenBF42 icon">

# OpenBF42 Client

Play **Battlefield 1942** natively on an Apple Silicon Mac. OpenBF42 uses Metal and loads maps, vehicles, sounds and menus from your own copy of the game. You can play co-op with bots, join existing legacy servers and use legacy mods.

**[Download the Apple Silicon app](https://github.com/Toresu45/openbf42-client/releases/download/v0.50.67/OpenBF42-Client-215-arm64.zip)** · [Installation guide](INSTALL.md) · [Release notes](https://github.com/Toresu45/openbf42-client/releases/tag/v0.50.67)

## Install and play

1. Extract **OpenBF42 Client.app** from the ZIP and move it to a permanent, writable folder such as **Applications → OpenBF42**.
2. Open the app. Choose **Mac Disc Image…** for a Mac game ISO or DMG, or **Installed Game Folder…** for a Mac or Windows installation. Setup copies and verifies the files. Existing portable installations can keep their **Data** folder beside the app. [Installation guide](INSTALL.md#game-files)
3. Choose **Play**, then select or create a profile. To play locally, choose **Multiplay → Create Game**, select a map and click **Start Local**.

From build 195 onward, the client checks for updates on launch and asks before downloading and restarting. You can also choose **OpenBF42 Client → Check for Updates…**. Users on build 193 or earlier can upgrade by replacing the app with this download.

For online play, open **Multiplayer → Internet**. Input CD keys when prompted. To use a mod, put its folder under `Data/Mods`, restart and choose **Custom Game → Activate**.

## What to expect

This is a preview. Co-op and online (conquest only) play work, with differences in bot behavior and possibly network synchronization.

All gameplay functionality should be present. **Only conquest and co-op gameplay modes are currently implemented.**

## Known Problems

- Bots are working and matches can be completed, but not all bot functions/strategies are fully implemented.
- Visual glitches are present in some vehicle cockpits when played in widescreen, but this also happens in the original. I have fixed this on some vehicles and plan to fix it on the rest.

## Settings

Many settings and options are disabled because they are not needed or irrelevant. This may change.

## Mods

Compatibility varies by mod. So far **Desert Combat 0.7 and final appear to be 100% working**, Forgotten Hope, Eve of Destruction, and Interstate 82 run, but are only partially tested and may not work in co-op or online.

## Expansion Packs

Both are functioning but visual glitches remain with some vehicles.

## New Functions

The optional **Game → Use Radio Wheel** setting lets you hold **Q** to call for help or spot an enemy using the existing BF1942 radio commands.

When playing in widescreen, the minimap and health/ammo bars, etc., are shifted to the edges of the display.

Press "M" in the menus to mute menu music.

The optional Desert Combat Neo download adds a playable Desert Shield variant with an armed Huey, plus an in-vehicle music selector. Import the helicopter and recordings from your own Battlefield Vietnam installation. [Neo setup](INSTALL.md#optional-desert-combat-neo-overlay)

On Apple Vision Pro, **Replays…** on the first screen opens a recorded round as a model battlefield on your table: the real terrain from your game files, players and vehicles in team colours, flags and tracers. Drag to turn and tilt it, pinch to zoom, tap to centre, and scrub through the round. Recordings come from [BattleView](https://play.bfstats.io) by Skandia, used with his permission.

## Reporting Problems

When reporting a problem, include your build number, macOS version, map, mod, game mode and what you were doing. [Report an issue](https://github.com/Toresu45/openbf42-client/issues)

The app targets macOS 14 or later. Gameplay has been tested on an M3 Max running macOS 27.2.1. Compatibility with macOS 14 is unverified.

## Missing Features

Please report these, too. Particularly small things I may not have noticed.

## Build from source

Install the Apple Command Line Tools (`xcode-select --install`) on an Apple Silicon Mac. From the repository root, run the following command.

```sh
make -j4 app
```

The app is written to the parent directory. The first build downloads FFmpeg 7.1.5 and verifies its SHA-256. For an offline build, set `OPENBF42_FFMPEG_SOURCE` to a copy of that source tarball. With your game executable beside your installed data, set `OPENBF42_DATA_DIR` to that `Data` folder and run `make test` for the core checks. Automated client checks mute the audio output while keeping the mixer active. To build the downloadable ZIP, run `make release-zip`. [Set up the game files](INSTALL.md) before play.

OpenBF42 is an independent project licensed under GPL-3.0-or-later. Players supply Battlefield 1942 and any expansion or mod content separately. [License](LICENSE) · [Third-party notices](THIRD_PARTY.md)
