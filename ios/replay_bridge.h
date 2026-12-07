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
typedef struct {float x,y,z;int32_t team;uint32_t id;} OBRFlag;
typedef struct {float x,y,z,dx,dy,dz;double t;} OBRShot;
// A player drawn at t: the object (a marker) they are shown on and their place among its crew, 0 first.
typedef struct {int32_t pid;uint32_t object;int32_t order;} OBRRider;

// 1 when the mod is installed and holds the level's archive.
int openbf42ReplayMapAvailable(const char* mod,const char* level);
// Heights resampled to gridSide x gridSide; NULL with a message in error when it cannot be built.
OBRMap* openbf42ReplayLoadMap(const char* mod,const char* level,uint32_t gridSide,char* error,int errorSize);
void openbf42ReplayMapInfo(const OBRMap* map,OBRMapInfo* info);
const float* openbf42ReplayMapHeights(const OBRMap* map);  // gridSide², row-major by z, metres
const uint8_t* openbf42ReplayMapAtlas(const OBRMap* map);  // atlasSide² RGBA, row 0 at z 0
void openbf42ReplayFreeMap(OBRMap* map);

// The level's buildings, walls and trees (0.22.3): one batch per texture and material state, in table
// metres (x - half the world, y above the lowest ground, -(z - half the world)), front faces outward.
typedef struct {uint32_t vertexCount,indexCount;int32_t texture,alphaTest,twoSided,transparent;float alphaRef;} OBRBatchInfo;
int openbf42ReplayMapBatchCount(const OBRMap* map);
void openbf42ReplayMapBatchInfo(const OBRMap* map,int batch,OBRBatchInfo* info);
const float* openbf42ReplayMapBatchPositions(const OBRMap* map,int batch); // 3 per vertex
const float* openbf42ReplayMapBatchNormals(const OBRMap* map,int batch);   // 3 per vertex
const float* openbf42ReplayMapBatchUVs(const OBRMap* map,int batch);       // 2 per vertex
const uint32_t* openbf42ReplayMapBatchIndices(const OBRMap* map,int batch);
int openbf42ReplayMapTextureCount(const OBRMap* map);
const uint8_t* openbf42ReplayMapTexture(const OBRMap* map,int texture,uint32_t* width,uint32_t* height); // RGBA
// Its cut-out mask (colour = alpha), or NULL when the texture is opaque throughout.
const uint8_t* openbf42ReplayMapTextureMask(const OBRMap* map,int texture,uint32_t* width,uint32_t* height);
// The level's water: its first texture (NULL when it has none), how many metres one copy covers, and its deep colour.
const uint8_t* openbf42ReplayMapWaterTexture(const OBRMap* map,uint32_t* width,uint32_t* height);
void openbf42ReplayMapWaterLook(const OBRMap* map,float* tile,float* red,float* green,float* blue);

OBRReplay* openbf42ReplayOpen(const char* path,char* error,int errorSize);
double openbf42ReplayDuration(const OBRReplay* replay);
const char* openbf42ReplayLevel(const OBRReplay* replay);
const char* openbf42ReplayMod(const OBRReplay* replay);
int openbf42ReplayMarkers(const OBRReplay* replay,double t,OBRMarker* out,int max);
int openbf42ReplayFlags(const OBRReplay* replay,double t,OBRFlag* out,int max);
const char* openbf42ReplayFlagName(const OBRReplay* replay,uint32_t id); // "" when unknown
int openbf42ReplayRiders(const OBRReplay* replay,double t,OBRRider* out,int max);
// Every player the round names (0.22.3), for the labels above soldiers and vehicles.
int openbf42ReplayPlayerCount(const OBRReplay* replay);
int32_t openbf42ReplayPlayerAt(const OBRReplay* replay,int index);     // pid
const char* openbf42ReplayPlayerName(const OBRReplay* replay,int32_t pid); // "" when unknown
void openbf42ReplayTickets(const OBRReplay* replay,double t,int32_t* team1,int32_t* team2);
int openbf42ReplayShots(const OBRReplay* replay,double t0,double t1,OBRShot* out,int max);
void openbf42ReplayFree(OBRReplay* replay);
#ifdef __cplusplus
}
#endif
