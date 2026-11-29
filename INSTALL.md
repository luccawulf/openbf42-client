# Install OpenBF42 on a Mac

You need an Apple Silicon Mac (M-series) and an installed copy of Battlefield 1942. The app targets macOS 14 or later. Gameplay has been tested on an M3 Max running macOS 27.2.1. Compatibility with macOS 14 is unverified. The download contains the native app. Your installation supplies the game content.

## Game files

1. Download **OpenBF42-Client-193-arm64.zip** from the [release page](https://github.com/Toresu45/openbf42-client/releases/tag/v0.50.45). Double-click it in Finder to extract **OpenBF42 Client.app**.
2. Create a permanent folder such as **Applications → OpenBF42**. Move the extracted app there before opening it.
3. Copy the original game's whole **Data** folder alongside the app. If your installation has **Mods** directly in its top-level folder, create **Data** and copy the installed content into it so the original **Mods**, menu and movie directories retain their relative paths.
4. Put your original **Battlefield 1942.app** or **BF1942.exe** next to **Data**. OpenBF42 reads a small set of numeric settings for AI and weapon recoil from the file on your Mac. Only the native OpenBF42 app runs.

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

## Optional Desert Combat Neo overlay

For local Neo games, install Desert Combat and DC Final first, then extract **Desert-Combat-Neo-0.4.zip** from the same release into **Data/Mods**. The folder layout is `Data/Mods/DC_Neo/init.con`. Open **Custom Game → Desert Combat Neo → Activate**. The overlay includes its scripts and an optional importer for owners of Battlefield Vietnam. Maps, models and recordings come from your installed games and mods.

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

If startup reports missing game data, check that **Data** is beside the app and that **Data/Mods/BF1942/Archives** contains the original archives. A second nested **Data** or **Mods** folder prevents discovery. To update, quit the game and replace **OpenBF42 Client.app** in the same folder.
