# HD Remaster textures on iOS: design

Date: 2026-12-03. Status: approved by the user, with the Original/HD switch they asked for. Branch: `ios-hd-textures`, from `ios-port` 0.8.3.

## Why

Players who own the HD Remaster mod (moddb "High Definition Remaster") want its sharper textures on
iPhone and iPad. On PC it replaces `texture.rfa` and `texture_001.rfa` in `Mods/bf1942`, `XPack1` and
`XPack2`: about 6.2 GB, with many textures at 2048 and 4096 px. The original textures are at most
1024 px and about 100 MB. No iOS device can hold the full HD set in memory, so the app shrinks the
textures as it loads them.

## Approaches

1. Import in the app and shrink during the copy, storing only the result: least storage (about 1 GB
   on the iPad), but a slow import, and the size is fixed when importing.
2. A PC tool that shrinks before copying: simple, but needs a PC.
3. **Chosen by the user: copy the HD files as they are and shrink while loading.** Needs about
   6.2 GB of storage, but the size can be changed at any time on the first screen, a newer device or
   app update can use more of the detail, and nothing else is needed.

## Goals

- The HD archives are kept next to the original ones, and a **Textures: Original / HD** switch on
  the first screen picks which set the game reads. With HD on, the game sees the same archives it
  would see on a PC with HD installed.
- A **Texture size** choice on the first screen: 1K, 2K, Full. Sizes the device can't hold are greyed
  out. Automatic picks the largest allowed size.
- Texture memory never gets the app closed by iOS: a safety net shrinks the rest of a level's
  textures when memory runs low.
- The original textures and mods look the same as today (they are at most 1024 px, so 1K and up
  leave them alone).

Not part of this: changes to the Mac build (it keeps full size and has no switch); redistributing
any HD file (players bring their own).

## How it works

### Getting the files onto the device

The player imports the game folder again with **Add game files or a mod…**. Two changes to the
import:

- A file already on the device is skipped when its size and its first and last megabyte match.
  Today every file is copied again, which would need about 8 GB of free space instead of about
  6.4 GB. The free-space check stays.
- A texture archive (`texture.rfa` or `texture_001.rfa` in `Mods/bf1942`, `XPack1` or `XPack2`) is
  **HD** when the largest textures inside it are over 1024 px; the importer reads the headers of
  its few largest entries to find out. An HD archive goes to an **HD Textures** folder next to
  `Data`, at the same path it has under `Data`. The original archives stay where they are.

So a player like you, whose PC has HD installed over the originals, gets both sets: the originals
already on the device stay, and the HD archives land beside them. The import also accepts a folder
that holds only the HD archives in the usual `Mods/…/Archives` layout, with no `BF1942.exe`. After an
HD import the switch turns to HD. The **remove a mod** list gains an **HD textures** entry with its
size, which deletes the HD Textures folder.

### The Original/HD switch

- When the game mounts a mod's archives (`GameModActivation::mountShared` in `src/game_mods.cpp`),
  each `texture.rfa` and `texture_001.rfa` is swapped for the HD Textures copy when HD is on and that
  copy exists. File by file, as on PC: an HD set that only replaces `texture.rfa` still keeps the
  original `texture_001.rfa`.
- With Original on, a texture archive missing from `Data` is taken from HD Textures, so a player who
  only ever imported an HD install still has textures.
- Either choice is greyed out when its set isn't on the device. The switch is about content, not
  speed, so it stays outside Automatic: changing it doesn't turn the settings to Custom. It applies
  from the next map.
- Online, the textures never leave the device, but the content checksum the client sends when it
  joins covers the loaded textures, so with HD on it sends what a PC with HD installed sends. If a
  server refuses that, switching to Original fixes it. To be checked in the device test.

### Shrinking while loading

- One limit for every DDS read (`decodeDDS` and `decodeDDSMipmaps` in `src/dds.cpp`): the largest
  side allowed. For a file with mipmaps, decoding starts at the first level within the limit and the
  larger levels are skipped, so a 4096 px texture costs no more than a 1024 px one. Files without
  mipmaps (104 in the HD archives) are decoded whole and halved on the CPU until they fit.
- iOS sets the limit from the Textures choice before each level. The Mac never sets it.

### Keeping textures compressed where the GPU allows it

- When Metal reports `supportsBCTextureCompression` (the iPhone 15 Pro Max does, the iPad Pro 10.5
  doesn't), DXT1, DXT3 and DXT5 textures go to the GPU as BC1, BC2 and BC3 with their own mip
  levels: 4 to 8 times less memory than today's RGBA. This covers the world textures: static objects,
  scenery, vehicles and soldiers, and the growth atlas. Terrain, menus, sky and effects keep RGBA,
  because they need the pixels on the CPU or are small.
- DDS files without mipmaps and uncompressed DDS files keep the RGBA path.
- The original textures also take less memory on those devices.

### Which sizes are allowed (`ios/device_graphics.hpp`)

|                        | under 6 GB | 6 GB and up |
|------------------------|------------|-------------|
| No BC support (RGBA)   | 1K         | 2K          |
| BC support             | 2K         | Full        |

This replaces today's memory-only rule, which would allow 2K on the 4 GB iPad, and removes the
`enhancedWater` stand-in for the strong class.

Estimates behind it:
- All HD base-game textures at 1K in RGBA come to about 4.3 GB, against about 1 GB for the
  originals. A level uses only part of them. The iPad peaks at 0.9 to 1.1 GB today, against a
  3.07 GB limit.
- In full size as BC, all HD base-game textures come to about 4.7 GB. Again, a level uses only part
  of them. The iPhone 15 Pro Max peaks at 1 GB today, against a 6.65 GB limit.

### Safety net

Before each texture loads, the app checks how much memory is left before the iOS limit. If less
than 600 MB is left, the limit for the rest of that level drops one step, down to 512 px at the
lowest, and the log says so.

### Log lines

For each level the log records the number of textures, their memory, the limit, and any safety-net
steps, so the test shows how close each device runs.

## Left to the builder

- Function and file names.
- Where the limit is kept between the settings and the loaders.
- The downsampling filter: a 2×2 box filter is fine.
- The 600 MB reserve, which can be tuned after the test.

## Testing

Unit tests:
- Mip selection: a 4096 px file with mipmaps gives its 1024 px level; a file without mipmaps is
  halved; small textures pass unchanged; non-square sizes and DXT block sizes are handled.
- The import's skip rule, HD detection, where an HD archive goes, and an HD-only folder.
- Which texture archive is mounted for Original and HD, including a set missing on either side.
- The allowed-size table.

Device test:
- iPad: 1K in RGBA, on a few maps.
- iPhone: Full in BC, on the same maps.
- Compare the memory lines in the logs.
