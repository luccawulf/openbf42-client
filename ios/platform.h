// SPDX-License-Identifier: GPL-3.0-or-later
// Stand-ins for the few AppKit names the shared renderer uses.
#pragma once
#import <UIKit/UIKit.h>
#import "appkit_shim.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "more_video_rows.hpp"

// Landscape pixel size of the screen, filled in on the main thread at launch.
extern std::array<uint32_t,2> openbf42DisplayPixels;

// Called on a Metal thread with the GPU time of each finished frame, in seconds.
void openbf42GpuFrame(double start,double end); // each pass's times on the GPU's clock: they overlap, and are counted once
void openbf42CloudGpu(double start,double end,int steps); // the volumetric clouds' pass and its steps (0.19.1), in the [frame] line
void openbf42ReflectionGpu(double start,double end); // the ray-traced water reflections' pass (0.19.0), in the [frame] line
// Each picture's soldiers drawn, skins bent, trees and ground triangles drawn (0.28.1), on the main thread, in the [frame] line.
void openbf42SceneCounts(unsigned soldiers,unsigned bent,unsigned trees,unsigned ground);

// The original menu's Video page. A display mode is a resolution and a frame rate.
std::vector<std::string> openbf42DisplayModes();
size_t openbf42DisplayMode();
void openbf42SetDisplayMode(size_t mode);
int openbf42GraphicsQuality();               // 1 to 3
void openbf42SetGraphicsQuality(int quality); // from the next launch on
bool openbf42ObjectLightmaps();              // read when a map loads
bool openbf42Shadows();                      // read every frame
bool openbf42LongShadows();                  // long shadows (planes overhead too), read every frame
// The weather (weather.hpp): the Weather choice (0 Clear, 1 Rain, 2 Storm, 3 Random; 0.24.0: 4 Changing, 5 Snow); its rain, storm
// and wind loops at these strengths (0 to 1; all 0 falls silent); and a thunder of kind 0 close, 1
// distant, 2 in the clouds, heard after `delay` seconds, at `volume`, panned -1 left to 1 right.
int openbf42WeatherChoice();
bool openbf42SteadyByDefault();              // Hold 60 fps is on until chosen otherwise: the older GPUs (0.24.1)
void openbf42StartProfile();                  // openbf42.profile: what each effect costs the GPU here (0.24.1)
bool openbf42RisingSea();                    // storms raise the sea and its swell (0.24.0, sea_state.hpp), read every frame
// 0.15.0: the time of day (0 Day, the map's own; 1 Dawn; 2 Random; 3 Dusk, 0.18.0), read when a map loads; the lens
// flare and the sun rays, read every frame.
int openbf42TimeOfDayChoice();
bool openbf42LensFlare();
bool openbf42SunRays();
bool openbf42WetLook();
float openbf42SafeEdgeShare();              // the screen's unsafe edge as a share of its width (0.18.0)                     // the wet look in rain (0.16.0), read every frame
void openbf42WeatherAudio(float rain,float storm,float wind,float covered); // covered: 1 in a cockpit or a tank
void openbf42Thunder(int kind,double delay,float volume,float pan);
// The in-game Video page's More page: the iPad's own settings as rows, and a change made there.
std::vector<bf::MoreVideoRow> openbf42MoreVideoRows();
void openbf42SetMoreVideo(const std::string& binding,float value);
void openbf42SetLight(bool lightmaps,bool shadows);
bool openbf42AutomaticGraphics();               // the device chooses the graphics settings
void openbf42UseAutomaticGraphics(bool automatic); // true writes the device's settings now; false marks Custom
bool openbf42EnhancedWater();               // read when a map loads
// Ray-traced water reflections (0.19.0): only where the GPU traces in hardware (device_graphics.hpp).
bool openbf42RayTracedReflectionsAvailable();
int openbf42ReflectionChoice();             // 0 Sky, 1 Ray-traced; 0 where unavailable; read when a map loads
bool openbf42VolumetricClouds();            // read when a map loads
bool openbf42CloudsOff();                   // Clouds: Off (0.15.0), none at all; read when a map loads
bool openbf42CleanCloudSky();               // Volumetric sky: Clean (else Painted), read when a map loads
bool openbf42CloudsOnEveryMap();            // Volumetric clouds on: Every map (else Cloud maps)
// World textures (docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md), read when a map loads:
uint32_t openbf42TextureLimit();             // the longest side allowed: 1024, 2048 or 4096
bool openbf42CompressedTextures();           // the GPU samples DXT textures directly (BC1 to BC3)
uint64_t openbf42MemoryLeft();               // bytes left before the iOS limit, for the safety net
int openbf42LargestTextureSize();            // the largest Texture size choice allowed: 0 to 2 (1K, 2K, Full)
void openbf42TextureSets(bool* original,bool* hd); // which texture sets are on the device
void openbf42ShowMatchReplays();              // the list of recorded matches (0.23.0)
std::string openbf42ReplayFolder();          // where they are kept: Documents/Replays
void openbf42ApplyTextureSet();              // hands the saved Original/HD choice to the archive mounting

// Vehicle radio playback, backed by AVAudioPlayer.
@interface OpenBF42Sound : NSObject
- (instancetype)initWithContentsOfURL:(NSURL*)url byReference:(BOOL)byReference;
- (BOOL)play;
- (void)stop;
- (BOOL)pause;
- (BOOL)resume;
@property(nonatomic) float volume;
@property(nonatomic,readonly) BOOL playing;
@property(nonatomic,readonly) NSTimeInterval currentTime;
@end
#define NSSound OpenBF42Sound
