# Third-party materials

The RFA layout and segment interpretation were studied from c0d3m4nc3r/librfa:
https://github.com/c0d3m4nc3r/librfa
Commit: f35fd8e289869b9a4b1780d10f7955d7344d1cfc (GPL-3.0).
The bounds-checked C++ reader in src/ is newly written.

vendor/minilzo contains unmodified minilzo.c, minilzo.h, lzoconf.h,
and lzodefs.h from that revision. miniLZO is copyright 1996–2015
Markus Franz Xaver Johannes Oberhumer, GPL-2.0-or-later.
Original notices are retained in each file. The combined project is
distributed under GPL-3.0-or-later; see LICENSE.

No Battlefield executable, game archive, or extracted game asset is bundled.

The Replay Table on Vision Pro (ios/vision_replay.swift, ios/replay_bridge.mm, src/replay_*.hpp)
plays recordings from BattleView by Skandia (https://play.bfstats.io), used with his permission.
Its reader follows the recording format documented in sila-skandia/bfstats
(features/server-replay-recorder/README.md, MIT) and his viewer's handling of reused object ids
and change-only samples; the code here is newly written. Recordings are downloaded on the device
when chosen; none is bundled. The map is built on the device from the player's own game files.

The weather (src/weather.hpp, src/weather_draw.inc, src/weather_shaders.inc) follows
ThatZaliaSGuy's (ZaliaS's) weather for Battlefield 1943 Reborn, used with his permission:
https://github.com/TekRantGaming/Battlefield-1943-Reborn
Its lightning timed by the clock alone, its bolts and its rain were studied from
NativeXRenderer's sky.cpp there (MIT, Gustavo Garcia and contributors) and newly written
for Metal. The weather's sounds in ios/weather are ZaliaS's recordings, released there
under CC0 1.0 (ios/weather/LICENSE.txt). The full credit, his permission and the licences are in
licenses/ZaliaS-BF1943-Reborn.txt, which the app also shows (Credits and licences…).

From 0.24.0 the changing weather, the snow, the roofs and the rough air (src/weather.hpp, src/shelter_map.hpp,
src/rough_air.hpp, src/atmosphere.inc) follow WeatherSphere by Bryan J. Amrein (ZALIAS) as published on
8 December 2026 under the MIT License (https://github.com/ThatZaliaSGuy/WeatherSphere, 023dc55a); its notice and
licence are in the same file. The rising sea (src/sea_state.hpp, src/sea_swell.inc) is this client's own.

The community server browser in `src/server_discovery.cpp` adapts the GSMSALG
challenge and encshare stream algorithms by Luigi Auriemma, copyright
2004–2008, under GPL-2.0-or-later. The native implementation uses bounded C++
containers and explicit little-endian reads and writes. The reference revision
is OpenSpy Core `221c6a7931914362a04ffe6f374957eff2fe1bac`.
[GSMSALG](https://github.com/openspy/openspy-core/blob/221c6a7931914362a04ffe6f374957eff2fe1bac/code/core/OS/gamespy/gsmsalg.cpp)
and [encshare](https://github.com/openspy/openspy-core/blob/221c6a7931914362a04ffe6f374957eff2fe1bac/code/serverbrowsing/server/enctype_shared.cpp).

StandardMesh/TreeMesh structures and rotation conventions were studied from:
https://github.com/Ahrkylien/BF1942-Blender-add-on
Commit: 77bf30f385b9a0e8bb4b6ded2e3bb8ea0876420c (MIT).
Its license is retained in vendor/blender_reference/LICENSE. No Blender
runtime or Python importer is required by this project. The native loaders are
new implementations.

Optional development-only instruction inspection uses Capstone 5.0.6 from PyPI
(https://pypi.org/project/capstone/5.0.6/). It is not bundled with this source
or linked into the runtime. Static analysis reads the user's own PowerPC game
executable; no game code is executed, translated or bundled.

The menu movie library uses the Bink video decoder from FFmpeg 7.1.5 under
LGPL-2.1-or-later. See vendor/front_movie/NOTICE.txt and COPYING.LGPLv2.1.
The application package includes its complete upstream source, adapter, and
build recipe in Contents/Resources/FFmpeg.

The native menu music reader uses Apple's Accelerate framework. Its format
references are FFmpeg's Bink demuxer and audio decoder, by Peter Ross and
Daniel Verkamp under LGPL-2.1-or-later.
[Bink demuxer](https://github.com/FFmpeg/FFmpeg/blob/n7.1.5/libavformat/bink.c)
and [Bink audio decoder](https://github.com/FFmpeg/FFmpeg/blob/n7.1.5/libavcodec/binkaudio.c).

The volumetric cloud field, lighting, Metal shaders and temporal resolve are adapted from LuccaWulf’s [OpenBF42 client](https://github.com/luccawulf/openbf42-client/tree/8294b7634d999432c7323072273dfa484df29ad1), under GPL-3.0-or-later.

## Local game import runtime

OpenBF42Import embeds CPython 3.14.11 (Python Software Foundation License
Version 2). It is built from https://www.python.org/ftp/python/3.14.11/Python-3.14.11.tar.xz
with a reduced set of statically linked modules, isolated startup and a subset
of the standard library. OpenBF42 supplies the entry point and conversion
scripts. CPython and associated notices including HACL* are included in
Contents/Resources/Python/LICENSE.txt. The build recipe is tools/build_import_runtime.sh.
No user Python installation or developer tools are required to run the importer.
