// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.0): what the Swift volume (vision_replay.swift) calls in the app.
// The terrain comes from the game files imported into Documents/Data; the recording is a
// BattleView file (Skandia's bfstats, MIT) read by src/replay_recording.hpp.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct OBRMap OBRMap;
typedef struct OBRReplay OBRReplay;
typedef struct {uint32_t side;float worldSize,waterLevel,minHeight,maxHeight;uint32_t atlasSide;} OBRMapInfo;
// kind: 0 soldier, 1 ground vehicle, 2 aircraft, 3 ship. team 0 with occupied 0: an empty vehicle.
typedef struct {float x,y,z,qx,qy,qz,qw;int32_t team,kind,pid,occupied;uint32_t object;} OBRMarker;
typedef struct {float x,y,z;int32_t team;} OBRFlag;
typedef struct {float x,y,z,dx,dy,dz;double t;} OBRShot;

// 1 when the mod is installed and holds the level's archive.
int openbf42ReplayMapAvailable(const char* mod,const char* level);
// Heights resampled to gridSide x gridSide; NULL with a message in error when it cannot be built.
OBRMap* openbf42ReplayLoadMap(const char* mod,const char* level,uint32_t gridSide,char* error,int errorSize);
void openbf42ReplayMapInfo(const OBRMap* map,OBRMapInfo* info);
const float* openbf42ReplayMapHeights(const OBRMap* map);  // gridSide², row-major by z, metres
const uint8_t* openbf42ReplayMapAtlas(const OBRMap* map);  // atlasSide² RGBA, row 0 at z 0
void openbf42ReplayFreeMap(OBRMap* map);

OBRReplay* openbf42ReplayOpen(const char* path,char* error,int errorSize);
double openbf42ReplayDuration(const OBRReplay* replay);
const char* openbf42ReplayLevel(const OBRReplay* replay);
const char* openbf42ReplayMod(const OBRReplay* replay);
int openbf42ReplayMarkers(const OBRReplay* replay,double t,OBRMarker* out,int max);
int openbf42ReplayFlags(const OBRReplay* replay,double t,OBRFlag* out,int max);
void openbf42ReplayTickets(const OBRReplay* replay,double t,int32_t* team1,int32_t* team2);
int openbf42ReplayShots(const OBRReplay* replay,double t0,double t1,OBRShot* out,int max);
void openbf42ReplayFree(OBRReplay* replay);
#ifdef __cplusplus
}
#endif
