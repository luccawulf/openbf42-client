# HD Remaster Textures on iOS Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let iOS players keep the HD Remaster texture archives next to the originals, switch between them, and load them shrunk to what the device can hold, compressed on GPUs with BC support.

**Architecture:** Plain C++ pieces that run in tests on any machine:
- a size limit and BC extraction in the DDS decoder (`src/dds.*`),
- a per-level safety budget (`src/texture_budget.hpp`),
- the Original/HD archive choice (`src/texture_archives.hpp`, used by `GameModActivation::mountShared`),
- the allowed-size table (`ios/device_graphics.hpp`),
- the import rules (`ios/game_import.hpp`).

The renderer (`src/viewer.mm`) and the app (`ios/*.mm`) only wire these together, behind `TARGET_OS_IPHONE`, so the Mac build behaves as before.

**Tech Stack:** C++17, Objective-C++, Metal (BC1/BC2/BC3 pixel formats, iOS 17 minimum), UIKit.

**Spec:** `docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md`

## Global Constraints

- The Mac build behaves exactly as before. It never sets a limit, a budget or the HD choice.
- Never put game files, HD files or anything from EA or Epic in the repo or the IPA.
- Commits use `285139540+luccawulf@users.noreply.github.com` and end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Settings keys:
  - `iosTextureSize`: 0 = 1K, 1 = 2K, 2 = Full. Part of Automatic.
  - `iosTextureSet`: 0 = Original, 1 = HD. Outside Automatic.
- Limits in pixels: 1K = 1024, 2K = 2048, Full = 4096. The safety net never goes below 512. The memory reserve is 600 MB.
- HD detection: a texture archive whose largest textures are over 1024 px on either side.
- Texture archives: `texture.rfa` and `texture_001.rfa`, in any letter case, in `Mods/bf1942`, `Mods/XPack1` and `Mods/XPack2`.
- HD folder: `<Documents>/HD Textures`, laid out like `Data`, for example `HD Textures/Mods/bf1942/Archives/texture.rfa`.
- Allowed sizes:
  - Without BC: 1K, or 2K from 6 GB (`sixGigabytes`).
  - With BC: 2K, or Full from 6 GB.
- Local tests run in WSL with `g++ -std=c++17 -Wall -Wextra`. CI runs the same files with clang++ in `.github/workflows/ios-spike.yml`, "Input tests" step.

## Review Focus

1. **A DDS whose base level isn't a multiple of 4 on the BC path.** Metal rejects such BC textures, so they must take the RGBA path. Test in Task 2.
2. **The switch on HD when only some HD archives exist** (for example XPack2 has none). Every texture archive without an HD copy must still mount from `Data`. Test in Task 4.
3. **Importing the same HD folder twice.** The second import copies nothing and needs no free space. Test in Task 5.
4. **A player whose only game import came from an HD install.** `Data` has no `texture.rfa`, so Original must still give textures, via the HD fallback. Test in Task 4.
5. **The safety net on a level that starts already below the reserve.** It steps down without dropping under 512 and without looping. Test in Task 3.

---

### Task 1: Size limit in the DDS decoder

**Files:**
- Modify: `src/dds.hpp`, `src/dds.cpp`
- Create: `tests/dds_limit.cpp`
- Modify: `.github/workflows/ios-spike.yml` (Input tests step: build `tests/dds_limit.cpp src/dds.cpp` with `-Isrc` and run it)

**Interfaces:**
- Produces:
  - `std::vector<Image> decodeDDSMipmaps(const Bytes& bytes, uint32_t largestSide)`. `largestSide==0` means no limit, same as the existing overload.
  - `Image decodeDDS(const Bytes& bytes, uint32_t largestSide)`: the first image of the above.
  - The existing one-argument overloads stay and behave as today.

- [ ] **Step 1: Write the failing tests** in `tests/dds_limit.cpp`, in the style of `tests/device_graphics.cpp` (CHECK macro, RUN list). The test file has a helper `Bytes dds(uint32_t w,uint32_t h,uint32_t mips,uint32_t fourcc)` that writes a 128-byte header (mip flag 0x20000 when mips>1) and solid-colour DXT1/DXT5 blocks per level, with a different colour per level so the tests can tell which level was decoded. The tests:
  - `aLargeTextureStartsAtTheFirstLevelWithinTheLimit`: a 4096 DXT1 with 13 levels and limit 1024 gives a first image of 1024×1024, the colour of level 2, and 11 images.
  - `aSmallTextureIsUntouched`: a 512 file with limit 1024 is identical to `decodeDDSMipmaps(bytes)`.
  - `noLimitMeansFullSize`: limit 0 gives 4096.
  - `aTextureWithoutMipmapsIsHalvedUntilItFits`: a 2048×1024 DXT1 with 1 level and limit 512 gives one 512×256 image whose pixels equal the solid colour.
  - `nonSquareUsesTheLongerSide`: 2048×512 with mips and limit 1024 gives 1024×256.
  - `decodeDDSMatchesTheFirstLevel`: `decodeDDS(b,1024)` has the same pixels as `decodeDDSMipmaps(b,1024)[0]`.
  - `uncompressedFilesFollowTheSameRule`: a 32-bit RGBA file, 1024 with mips, limit 256, gives 256.

- [ ] **Step 2: Run the tests and watch them fail**
  Run: `g++ -std=c++17 -Wall -Wextra -Isrc tests/dds_limit.cpp src/dds.cpp -o /tmp/dds_limit && /tmp/dds_limit`
  Expected: compile error, no matching `decodeDDSMipmaps(const Bytes&, uint32_t)`.

- [ ] **Step 3: Implement.** Walk the level offsets as `decodeDDSMipmaps` does today, start decoding at the first level whose longer side is ≤ the limit (or the last level), and decode only from there. A file without mipmaps that is over the limit is decoded whole, then halved with a 2×2 box filter until it fits. Odd sizes keep the last row or column, and a side never goes below 1.

- [ ] **Step 4: Run the tests and watch them pass.** Same command. Expected: `dds limit tests passed`.

- [ ] **Step 5: Commit** with the message `Textures: decode DDS files within a size limit`.

### Task 2: Compressed DDS levels for BC GPUs

**Files:**
- Modify: `src/dds.hpp`, `src/dds.cpp`, `tests/dds_limit.cpp`

**Interfaces:**
- Produces:
  ```cpp
  enum class BlockFormat {BC1,BC2,BC3};               // DXT1, DXT3, DXT5
  struct CompressedImage {BlockFormat format;uint32_t width=0,height=0;std::vector<Bytes> levels;}; // block data, largest first
  std::optional<CompressedImage> compressedDDS(const Bytes& bytes,uint32_t largestSide);
  ```
  It returns `nullopt` when the file is uncompressed, has fewer than 2 mip levels, or its chosen base level isn't a multiple of 4 on both sides. The base level is chosen by the same rule as Task 1.

- [ ] **Step 1: Write the failing tests:**
  - `keepsTheBlocksOfTheLevelsWithinTheLimit`: a 4096 DXT5 with 13 levels and limit 1024 gives BC3, 1024×1024, 11 levels, and `levels[0]` equal to the file's level-2 bytes.
  - `dxt1AndDxt3MapToBc1AndBc2`.
  - `uncompressedFilesStayUncompressed`: `nullopt`.
  - `filesWithoutMipmapsAreDecodedInstead`: `nullopt`.
  - `aBaseThatIsNotAMultipleOfFourIsDecodedInstead`: a 6×6 file with mips gives `nullopt`. A 1024×512 file gives a value.
  - `smallestLevelsKeepOneBlock`: in the above 4096 case, the last level holds 16 bytes for BC3.

- [ ] **Step 2: Run them and watch them fail.** Same command as Task 1. Expected: no `compressedDDS`.

- [ ] **Step 3: Implement** `compressedDDS` by slicing the level bytes. Validate truncation with `demand`, as `decodeDDSMipmaps` does.

- [ ] **Step 4: Run them and watch them pass.** Expected: `dds limit tests passed`.

- [ ] **Step 5: Commit** with the message `Textures: hand DXT levels to the GPU as BC blocks`.

### Task 3: Allowed sizes and the safety budget

**Files:**
- Modify: `ios/device_graphics.hpp`, `tests/device_graphics.cpp`
- Create: `src/texture_budget.hpp`, `tests/texture_budget.cpp`
- Modify: the CI list, adding `texture_budget` to the `for test in …` loop

**Interfaces:**
- Produces in `device_graphics.hpp`:
  - `DeviceFacts` gains `bool bcTextures=false` as its last member.
  - `TextureSize largestAllowedTextures(const DeviceFacts&)` replaces the memory-only overload and follows the table in Global Constraints.
  - `automaticGraphics` sets `largestTextures` to the largest allowed size, with no `enhancedWater` stand-in.
  - `uint32_t textureLimit(TextureSize)` returns 1024, 2048 or 4096.
- Produces in `texture_budget.hpp` (namespace `bf`):
  ```cpp
  class TextureBudget { public:
      TextureBudget(uint32_t limit,uint64_t reserve=600ull<<20);
      uint32_t limitFor(uint64_t memoryLeft); // call before each texture
      uint32_t limit()const; int steps()const; };
  ```
  Below the current threshold, the limit halves (never under 512), `steps` goes up by one, and the threshold halves. A limit of 0 never changes.

- [ ] **Step 1: Write the failing tests.**
  Update the existing device tests:
  - The iPad, `{4GiB,3,true,false}`, gives K1.
  - The iPhone 15 Pro Max, `{8GiB,9,true,true}`, gives Full.
  - The 6 GB A12X without BC is allowed 2K, and Automatic gives 2K.
  - The A14 with 4 GB and BC is allowed 2K.

  Add:
  - `fullNeedsBcAndSixGigabytes`
  - `limitsInPixels`: 1024, 2048, 4096.

  Budget tests:
  - `plentyOfMemoryKeepsTheLimit`
  - `lowMemoryHalvesOnceThenWaitsForHalfTheReserve`: 4096 at 500 MB gives 2048, then 2048 at 400 MB, then 1024 at 250 MB.
  - `neverBelow512`
  - `noLimitStaysNoLimit`
  - `aLevelThatStartsLowStepsWithoutLooping`: 1024 at 10 MB gives 512 and steps 1, then 512 again and steps 1.

- [ ] **Step 2: Run them and watch them fail:**
  - `g++ -std=c++17 -Wall -Wextra -Iios tests/device_graphics.cpp -o /tmp/dg && /tmp/dg`
  - `g++ -std=c++17 -Wall -Wextra -Isrc tests/texture_budget.cpp -o /tmp/tb && /tmp/tb`

  Expected: compile errors for the new members.

- [ ] **Step 3: Implement both headers.**

- [ ] **Step 4: Run both and watch them pass.** Expected: `device graphics tests passed` and `texture budget tests passed`.

- [ ] **Step 5: Commit** with the message `Textures: allowed sizes per device and a safety budget per level`.

### Task 4: The Original/HD archive choice

**Files:**
- Create: `src/texture_archives.hpp`, `tests/texture_archives.cpp`
- Modify: `src/game_mods.cpp` (`mountShared`), the CI loop (add `texture_archives`)

**Interfaces:**
- Produces (namespace `bf`):
  ```cpp
  bool isTextureArchive(const std::string& name);                       // texture.rfa, texture_001.rfa, any case
  std::filesystem::path chosenTextureArchive(const std::filesystem::path& original,const std::filesystem::path& hd,bool useHd);
  struct TextureArchiveChoice {std::filesystem::path hdRoot;bool useHd=false;};
  void setTextureArchiveChoice(TextureArchiveChoice); const TextureArchiveChoice& textureArchiveChoice(); // inline static storage
  ```
  `chosenTextureArchive` picks HD when `useHd` and it exists (non-empty). Otherwise it picks the original, or HD when the original is empty. Both empty gives empty.

- [ ] **Step 1: Write the failing tests:**
  - `hdWinsWhenOnAndPresent`
  - `originalWinsWhenOff`
  - `aMissingHdCopyKeepsTheOriginal`
  - `aMissingOriginalFallsBackToHd`
  - `bothMissingMountsNothing`
  - `onlyTextureArchivesAreSwapped`: `Texture_001.RFA` is true, and `texture_002.rfa`, `standardMesh.rfa` and `menu_001.rfa` are false.

- [ ] **Step 2: Run them and watch them fail:** `g++ -std=c++17 -Wall -Wextra -Isrc tests/texture_archives.cpp -o /tmp/ta && /tmp/ta`

- [ ] **Step 3: Implement the header.** Then, in `mountShared`, for each archive name where `isTextureArchive(archive)`, compute `hd=choice.hdRoot.empty()?path{}:gameModFile(choice.hdRoot,modPath+"Archives/"+archive)` and mount `chosenTextureArchive(path,hd,choice.useHd)` when it is non-empty.

- [ ] **Step 4: Run the tests and watch them pass.** Also syntax-check the engine file: `g++ -std=c++17 -fsyntax-only -w -I<scratchpad/menu> -Isrc src/game_mods.cpp`. Expected: `texture archive tests passed`, and no errors.

- [ ] **Step 5: Commit** with the message `Textures: mount HD texture archives when the player chose HD`.

### Task 5: Import changes

**Files:**
- Modify: `ios/game_import.hpp`, `tests/ios_game_import.cpp`, `ios/game_importer.mm`, `ios/game_importer.h`

**Interfaces:**
- Produces in `game_import.hpp`:
  - `ImportKind::HdTextures`.
  - `ImportPlan` gains `std::vector<std::pair<fs::path,fs::path>> hdFiles` (targets relative to the HD folder) and `size_t unchanged=0`.
  - `ImportPlan planImport(const fs::path& picked,const fs::path& data,const fs::path& hdRoot,const std::function<bool(const fs::path&)>& isHdArchive)`.
  - `bool sameFile(const fs::path& a,const fs::path& b)`: equal size, and equal first and last 1 MiB.
  - `uint64_t hdTextureBytes(const fs::path& hdRoot)` and `bool removeHdTextures(const fs::path& hdRoot,std::string& problem)`.
  - The one-argument `planImport(picked)` stays as `planImport(picked,{},{},nullptr)`, so the existing tests keep compiling.
- Produces in `game_importer`:
  - `bool openbf42LooksLikeHdArchive(const std::filesystem::path&)`: opens the RFA, reads its 3 largest `.dds` entries, and is true if any header is over 1024 px on either side.
  - `openbf42ImportFolder` takes the HD folder and reports `hdAdded` to its `done` block: `void (^done)(BOOL ok,BOOL hdAdded,NSString* message)`.

- [ ] **Step 1: Write the failing tests** in `tests/ios_game_import.cpp`. The `isHdArchive` stub says yes for files of size 999.
  - `skipsFilesAlreadyOnTheDevice`: a game is already in `Data`, and a second import copies nothing, with `bytes==0` and `unchanged` equal to the file count.
  - `copiesAFileThatChangedInTheMiddleOfItsLastMegabyte`.
  - `hdTextureArchivesGoToTheHdFolder`: `Mods/bf1942/Archives/texture.rfa` of size 999 lands in `hdFiles` as `Mods/BF1942/Archives/texture.rfa` and not in `files`.
  - `originalTextureArchivesStayInData`.
  - `importingTheSameHdFilesTwiceCopiesNothing`.
  - `aFolderWithOnlyHdArchivesIsAccepted`: `Mods/XPack1/Archives/Texture.rfa` (999) with no exe gives `HdTextures` and one `hdFile`.
  - `aFolderWithOnlyOriginalArchivesSaysNoHdWasFound`: the problem text is `No HD textures were found there.`
  - `onlyTextureArchivesAreCheckedForHd`: `objects.rfa` of size 999 stays in `files`.
  - `removesTheHdFolderAndReportsItsSize`.

- [ ] **Step 2: Run them and watch them fail:** `g++ -std=c++17 -Wall -Wextra -Iios tests/ios_game_import.cpp -o /tmp/gi && /tmp/gi`

- [ ] **Step 3: Implement** the planning in the header. In `game_importer.mm`:
  - Stage HD files under `stage/"hd"` and rename them into the HD folder with `resolveTarget(hdRoot,relative)`.
  - Count only the copied bytes in the progress and in the free-space check.
  - Finish with `Battlefield 1942 is ready to play.` plus ` HD textures added.` when there were HD files, or `Added HD textures. Choose them under Textures.` for `HdTextures`, or `Nothing new to copy: everything is already on this device.` when nothing was copied.

- [ ] **Step 4: Run the tests and watch them pass.** Expected: `import tests passed`, with the count up by 9. The known Linux-only failure `takesTheExpansionsButLeavesModsForLater` may still show in WSL, and passes on Mac CI. Ledger it, don't fix it.

- [ ] **Step 5: Commit** with the message `Import: skip files already on the device and keep HD textures beside the originals`.

### Task 6: Renderer: world textures with limit, BC and budget

**Files:**
- Modify: `src/viewer.mm`

**Interfaces:**
- Consumes:
  - `decodeDDS`/`decodeDDSMipmaps(bytes,limit)` and `compressedDDS` (Tasks 1–2).
  - `TextureBudget` (Task 3).
  - The iOS functions from Task 7: `uint32_t openbf42TextureLimit()`, `bool openbf42CompressedTextures()` and `uint64_t openbf42MemoryLeft()`, declared in `ios/platform.h`. They are read when a map loads.
- Produces:
  - A Renderer method `- (id<MTLTexture>)worldTexture:(const bf::Bytes&)bytes name:(const std::string&)name`, used by the static scenery, moving scenery and `loadMeshBatches` DDS paths. TGA keeps today's path.
  - The ivars `textureLimit`, `compressedTextures`, `std::optional<bf::TextureBudget> textureBudget` and `uint64_t textureBytes`. On iOS they are set at the start of `initWithTerrain`. Outside iOS: limit 0, no BC, no budget.

- [ ] **Step 1:** Write `worldTexture`:
  - The limit is `textureBudget ? textureBudget->limitFor(openbf42MemoryLeft()) : textureLimit`.
  - When compressed textures are on and `compressedDDS` gives a value, upload a BC texture: `MTLPixelFormatBC1_RGBA`, `BC2_RGBA` or `BC3_RGBA`, shared storage. Use `mipmapLevelCount = levels.size()` and `bytesPerRow = max(1,(w+3)/4) * blockBytes` for each level.
  - Otherwise decode with the limit. A file with mipmaps uploads its levels, as `loadMeshBatches` does today. A single image uses the existing GPU mip generation.
  - Add `allocatedSize` to `textureBytes`.

- [ ] **Step 2:** Replace the three DDS sites: `texture(bf::decodeDDS(assets.read(name)))` twice in `initWithTerrain`, and the `decodeDDSMipmaps(bytes)` branch in `loadMeshBatches`.

- [ ] **Step 3:** After the level's textures load, log `[textures] <n> loaded, <MB> MB, limit <px|none>, compressed <yes|no>, safety steps <k>`, on iOS only. Keep the existing `Static triangles=` line.

- [ ] **Step 4: Verify.** Run `bash scratchpad/merge215/strict073.sh`, or the equivalent strict syntax check of `viewer.mm` used for 0.8.1. Expected: no errors. The full check is the CI build in Task 8.

- [ ] **Step 5: Commit** with the message `Renderer: load world textures within the device's limit, compressed where the GPU allows`.

### Task 7: The app: facts, settings rows, switch, removal

**Files:**
- Modify: `ios/app.mm`, `ios/platform.h`, `ios/setup_view.mm`, `ios/setup_view.h`

**Interfaces:**
- Consumes: Tasks 3, 4 and 5.
- Produces in `platform.h`:
  - `openbf42TextureLimit`, `openbf42CompressedTextures` and `openbf42MemoryLeft` (for Task 6).
  - `int openbf42LargestTextureSize()`: an index from 0 to 2.
  - `void openbf42TextureSets(bool* original,bool* hd)`.
  - `void openbf42ApplyTextureSet()`.

- [ ] **Step 1: The device facts.** `currentDeviceFacts()` fills `bcTextures` from `MTLCreateSystemDefaultDevice().supportsBCTextureCompression`. `applyAutomaticGraphics()` also writes `iosTextureSize`. The `[graphics] automatic` log line adds `BC yes/no`.

- [ ] **Step 2: The texture functions.**
  - `openbf42TextureLimit()` returns `textureLimit` of the saved size, clamped to the largest allowed.
  - `openbf42CompressedTextures()` returns the BC fact.
  - `openbf42MemoryLeft()` returns `os_proc_available_memory()`.
  - `openbf42ApplyTextureSet()` calls `bf::setTextureArchiveChoice({documents/"HD Textures", iosTextureSet==1})`. It runs at launch, after each import or removal, and when the switch changes.

- [ ] **Step 3: The first screen** gets two new rows after Water:
  - **Textures (from the next map)**: `[Original, HD]`, key `iosTextureSet`, outside Automatic. A segment is disabled when its set is missing. With only one set present, that set is selected.
  - **Texture size**: `[1K, 2K, Full]`, key `iosTextureSize`, part of Automatic, so a manual change marks Custom. Segments above the largest allowed size are disabled.

  Add `- (void)refreshTextureChoices` to `SetupView`, called after an import or removal.

- [ ] **Step 4: Import and removal.**
  - The import passes the HD folder. On `hdAdded`, it saves `iosTextureSet=1` and calls `openbf42ApplyTextureSet()`.
  - The remove-a-mod dialog adds `HD textures (<MB> MB)` when the folder exists. It uses `removeHdTextures`, then sets `iosTextureSet=0`.

- [ ] **Step 5: Verify.** Run the strict syntax checks used before for `ios/*.mm`, or leave it to the CI build in Task 8. Rerun all local tests. Expected: everything compiles, and all tests pass.

- [ ] **Step 6: Commit** with the message `App: Textures and Texture size on the first screen, HD import and removal`.

### Task 8: Version, docs, build

**Files:**
- Modify: `ios/Info.plist` (0.9.0), `docs/superpowers/specs/2026-12-03-ios-port-design.md` (a 0.9 line), `INSTALL-IOS-TEST.md` outside the repo (an HD textures section: re-import the game folder, about 6.4 GB free on the iPad, the switch, removal)

- [ ] **Step 1:** Bump the version and update the docs. Commit with the message `0.9.0: HD Remaster textures`.

- [ ] **Step 2:** Push `ios-hd-textures` with a workflow trigger, as the side branches before did, and watch the build. Expected: all test steps pass, and the IPA is built.

- [ ] **Step 3:** Fetch the IPA as `ios-build/OpenBF42Test-0.9.0.ipa`, plus the private-icon copy as for 0.8.3.
