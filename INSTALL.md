# Install OpenBF42 on a Mac

You need an Apple Silicon Mac (M-series) and your own copy of Battlefield 1942. Setup accepts the Mac game disc image or a game folder from an existing Mac or Windows installation. The app targets macOS 14 or later. Gameplay has been tested on an M3 Max running macOS 27.2.1. Compatibility with macOS 14 is unverified.

## Game files

1. Download **OpenBF42-Client-248-macOS-arm64.zip**, double-click it in Finder and move **OpenBF42 Client.app** to a permanent, writable folder, such as **Applications → OpenBF42**. [Download build 248](https://github.com/Toresu45/openbf42-client/releases/download/v0.50.100/OpenBF42-Client-248-macOS-arm64.zip)
2. Open the app. When setup asks where to find Battlefield 1942, choose the option that matches your copy.
   - **Mac Disc Image…** — select the Mac game disc’s ISO or DMG file. Setup can open the image itself or use it if it is already mounted.
   - **Installed Game Folder…** — select the folder where Battlefield 1942 is installed on Mac or Windows. For a Windows copy, choose the folder containing `BF1942.exe` and `Mods`.
3. Wait for **Battlefield 1942 is installed**, then choose **Play** or **Install Mods…**. Setup copies and verifies your game files in `~/Library/Application Support/OpenBF42/Data`. You can eject the disc after installation.
4. Select or create your player profile. OpenBF42 remembers your profiles in your Mac user account between installations.

### Existing portable installations

If you already keep a working **Data** folder beside the app, replace the app in that same location. OpenBF42 will use those files and skip the import.

With the Mac game, your folder should look as shown below.

```text
OpenBF42/
├── OpenBF42 Client.app
├── Battlefield 1942.app
└── Data/
    ├── Mods/
    │   └── BF1942/
    │       └── Archives/
    └── Movies/
```

With a Windows installation, use its original game executable in place of **Battlefield 1942.app** beside **Data**. Verified inputs include the original PowerPC Mac release, the four-disc Windows release and the official Windows 1.61b patch. The game executable can also live directly inside your personal **Data** folder. For community multiplayer, use game data matching the server's patch and mod.

## Optional mods

Open **OpenBF42 Client → Install Mods**. **Import Folders** accepts one or more unpacked mod folders. Select the directory that directly contains each mod's `init.con`. **Browse Mod Library** accepts a local catalog folder or an HTTPS catalog supplied by the library owner. Choose the mods you want. Setup shows their dependencies and total size, verifies each file, and installs complete folders under the active **Data/Mods**. An interrupted install can be retried. Already installed mods are preserved. Restart and select **Custom Game → Activate**.

A library contains `catalog.json` and the unpacked `Mods/<id>/...` trees. Original RFA archives stay intact. To prepare a library from unpacked folders, use the included source tool, for example:

```sh
python3 tools/prepare_mod_library.py "$HOME/OpenBF42 Mod Library" /path/to/Mods/DesertCombat /path/to/Mods/DC_Final
```

For private use, select that folder directly in the installer. To serve a curated collection, publish the same directory layout on storage you control, with the catalog uploaded last. Include only files you have permission to distribute. Keep the commercial game, expansion data and locally generated custom games out of public catalogs.

## Local game imports

Use **OpenBF42 Client → Import Games…** in the macOS menu bar. You can also choose **Import Games…** immediately after installing Battlefield 1942. The app includes the conversion tools. No Terminal commands, Python installation or developer tools are needed.

1. Choose **Battlefield Vietnam** or **Codename Eagle** and click **Choose Folder…**.
2. In Finder, select the installed PC game folder. Use the game folder itself, even if the installation is on an external drive.
3. Wait for the shared files and maps to finish. Click **Done** or **Import Another…**.
4. Open **Custom Game**, select the new title and choose **Activate**. If the list was already open, leave it and open it again.

| Game | Folder to select | Space for a new copy | Try first |
| --- | --- | --- | --- |
| Battlefield Vietnam | The PC installation containing `Mods/BfVietnam/Archives` (tested with 1.2) | About 2.8 GB | Multiplay → Create Game → Hue → Start Local |
| Codename Eagle | The PC 1.43 installation containing `CE.EXE`, `LEVELS.NFO` and the level folders | About 700 MB | Single player → Explore → Fortress |

Use your own installed games. The conversion runs locally and leaves the originals in place. The app reads the original game files as data. It never launches the Windows games. Keep `Mods/BFVietnam` and `Mods/Codename_Eagle` together with your base installation. Vietnam links to shared BF1942 files. Its co-op list includes only maps with bot navigation. Eagle’s multiplayer list is a subset of the imported levels.

Client updates leave imported games in place. To refresh a previous conversion, repeat these steps. **Back Up and Import** keeps the old folder beside Mods inside Data, so allow room for a second copy. Cancelling leaves your previous game installed. An unrelated folder with the same name is never overwritten.

Use **Install Mods…** for ordinary BF1942 mods that already contain `init.con`.

## Client updates

If you are upgrading from build 193 or earlier, download the current ZIP manually once and replace the old app. From build 195 onward, the client checks the OpenBF42 GitHub release feed in the background each time you launch it. You can also use **OpenBF42 Client → Check for Updates**. When a newer build is available, choose **Download Update**, then **Restart and Update**. Setup checks the published SHA-256 digest, application identity, build number and macOS code signature before replacing the app. Data and settings are stored separately. The update requires a writable app location. After an upgrade, the change log appears once. You can reopen it from **Game → Change Log**. Download the macOS ZIP for a manual install. Any legacy filename for the same build is an identical copy for earlier updaters.

## Optional Desert Combat Neo overlay

For local Neo games, install Desert Combat and DC Final first, then extract the separately supplied **Desert Combat Neo** overlay into **Data/Mods**. The folder layout is `Data/Mods/DC_Neo/init.con`. Open **Custom Game → Desert Combat Neo → Activate**. The overlay includes its scripts and optional importers for owners of Battlefield Vietnam. Maps, models and recordings come from your installed games and mods.

For the Huey map and the vehicle radio, follow the two import commands in the included Neo README. If you generated the map with Neo 0.5, rerun the Desert Shield importer to update its rotor mounts. A map imported with Neo 0.6 is ready for the rotor-speed update as soon as you install build 199 or later and the 0.7 overlay. Existing radio recordings work with the new selector. Choose **Singleplay → Instant Battle → DC Neo DesertShield Huey** and spawn at the Coalition base. Press **0** in a vehicle to pick a song.

## First launch

Double-click **OpenBF42 Client.app**. This preview uses an ad-hoc signature. Apple has not notarized it. If macOS says it cannot verify the developer, verify the ZIP and then follow Apple's app-specific **Privacy & Security → Open Anyway** instructions if you trust the download. [Apple's guide to opening downloaded apps](https://support.apple.com/en-us/102445)

To verify the download, put the ZIP and **SHA256SUMS.txt** from the release in the same directory, then run the following command.

```sh
shasum -a 256 -c --ignore-missing SHA256SUMS.txt
```

## Your first round

- **Co-op:** Choose a profile, then **Singleplay → Instant Battle**. Choose a map, press **Start**, and press **Ready** at the briefing. Choose a kit and spawn point.
- **Online:** Open **Multiplayer → Internet**, select a server and join. Enter your own CD key in the client. Keys are stored locally in an owner-readable file under `~/Library/Application Support/OpenBF42/`.
- **Mods:** Copy the actual mod folder under `Data/Mods`. Restart the client, select **Custom Game → Activate**, then choose a map for that mod. Some mod maps and behaviors are still incomplete.

If setup rejects the source, select the installation containing the original supported executable and `Mods/BF1942/Archives`, or select the Mac disc image itself. The game does not need to stay mounted after a successful import.
