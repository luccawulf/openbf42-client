// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.7, 0.22.8): the game's own effects (the mod's own in a mod's round) and its projectiles in flight,
// read on the headset from the game files imported into Documents/Data (nothing from the game ships with the app).
// replay_effects.mm loads the round's effects, weapons and projectiles and simulates every recorded shot up front;
// vision_replay_effects.swift plays them with RealityKit's particle emitters.
// Design: docs/superpowers/specs/2026-12-07-replay-table-0227-design.md ("The game's effects and projectiles").
#pragma once
#include <stdint.h>
#include "replay_bridge.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct OBREffects OBREffects;
// Loads the round's mod effects, weapons and projectiles, and simulates every recorded shot's projectile (flight
// samples, impacts and detonations) up front. Never throws; NULL (with a message in error) only if the level
// cannot be mounted. hd: the HD texture archives while mounting. modeDirectory as openbf42ReplayLoadModels.
OBREffects* openbf42ReplayLoadEffects(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,int hd,char* error,int errorSize);
// 0.22.8: the same, given the recording's file (the path openbf42ReplayOpen read): the projectile paths it keeps
// (a player's file's networked grenades, mines and charges; every projectile in a server recording) are used in
// place of flying them, and end where and when the recording says. NULL or "": as openbf42ReplayLoadEffects.
OBREffects* openbf42ReplayLoadEffectsFrom(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,
                                          const char* recordingPath,int hd,char* error,int errorSize);
void openbf42ReplayFreeEffects(OBREffects* effects);

// ---- What each effect's emitters do, as RealityKit's ParticleEmitterComponent takes them ----
// In BF metres and seconds, in the effect's own frame (x right, y up, z forward, the game's left-handed axes);
// multiply lengths, speeds and accelerations by the table's metres.
typedef struct {
    float x,y,z;                 // where it emits from
    float dx,dy,dz;              // the way it emits (unit)
    float boxX,boxY,boxZ;        // half-extents of its birth box along the effect's axes (0: a point)
    float speed,speedVariation,spreadingAngle; // m/s; radians (pi: every way)
    float birthRate;             // particles a second while it emits
    float delay;                 // seconds after the effect starts
    float emitDuration;          // seconds one cycle emits
    float idle;                  // looping: seconds between cycles
    float stopAfter;             // the effect's bundle ends it after this many seconds; -1 never
    float probability;           // the chance it starts at all, 0..1
    float lifeSpan,lifeSpanVariation;
    float size,sizeVariation;    // full width at birth (m)
    float sizeEnd,sizePower;     // RealityKit's sizeMultiplierAtEndOfLifespan and its power
    float accelerationY,damping; // m/s² (gravity); dampingFactor (the game's drag)
    float angle,angleVariation,angularSpeed,angularSpeedVariation; // radians, radians a second
    float startR,startG,startB,endR,endG,endB; // 0..1
    float damagedR,damagedG,damagedB;          // damageColour: the colour at damage 1 (birth colour at damage 0)
    float alpha,colourVariation; // the alpha curve's peak; colorVariation either way, 0..1
    int32_t opacity;             // 0 constant, 1 linear fade out, 2 linear fade in, 3 gradual in-out, 4 quick in-out, 5 ease in, 6 ease out
    int32_t looping,additive,damageColour; // additive: RealityKit's additive mode (the game's One or DestAlpha, 0.22.8)
    int32_t texture;             // openbf42ReplayEffectTexture index, -1 none
    int32_t gridSide;            // animation frames: a gridSide x gridSide image sequence; 0 none
    float frameRate,frameRateVariation;
    int32_t initialFrame,initialFrameVariation;
    float intensityAtSpeed;      // 0.22.8: birthRate is for a carrier this fast (m/s), in proportion to its speed; 0 any speed
} OBREmitter;
int openbf42ReplayEffectCount(const OBREffects* effects);
const char* openbf42ReplayEffectName(const OBREffects* effects,int effect); // the game's template name
int openbf42ReplayEffectEmitterCount(const OBREffects* effects,int effect);
void openbf42ReplayEffectEmitter(const OBREffects* effects,int effect,int emitter,OBREmitter* out);
// The sprites' textures, RGBA, 256 at most on a side. 0.22.8: made ready for RealityKit's two blend modes
// (replay_effects_math.hpp, spriteBlend): premultiplied by their alpha (1, an alpha-blended emitter's), or with the
// alpha worked into the colour and opaque (0, an additive emitter's; a texture is made once for each way it is used).
int openbf42ReplayEffectTextureCount(const OBREffects* effects);
const uint8_t* openbf42ReplayEffectTexture(const OBREffects* effects,int texture,uint32_t* width,uint32_t* height);
int openbf42ReplayEffectTexturePremultiplied(const OBREffects* effects,int texture);

// ---- Effects that start in [t0, t1), in time order ----
// BF world metres: where, and the effect frame's right, up and forward axes. priority: 0 a muzzle,
// 1 an impact, 2 a detonation (the more important to show when there are too many at once).
// owner: a weapon's muzzle slot (0 none); as in the game, a new muzzle effect stops the slot's previous one.
typedef struct {double t;int32_t effect,priority;uint32_t owner;float x,y,z,rx,ry,rz,ux,uy,uz,fx,fy,fz;} OBREffectEvent;
int openbf42ReplayEffectEvents(const OBREffects* effects,double t0,double t1,OBREffectEvent* out,int max);

// ---- Projectiles in flight ----
// id: stable for the flight (pool by it); type: openbf42ReplayProjectileType*; BF world position and heading
// (unit); length: a tracer's stretch along its heading (the game scales its mesh 10, 10, length), else 1.
typedef struct {uint32_t id;int32_t type;float x,y,z,fx,fy,fz,length;} OBRProjectile;
int openbf42ReplayProjectilesAt(const OBREffects* effects,double t,OBRProjectile* out,int max);
// drawn: 0 when only its effects show (an invisible round with a trail); tracer: drawn stretched;
// radius: about how big it is (m), for a stand-in when it has no mesh (batches 0).
typedef struct {int32_t drawn,tracer;float radius;} OBRProjectileType;
int openbf42ReplayProjectileTypeCount(const OBREffects* effects);
void openbf42ReplayProjectileTypeInfo(const OBREffects* effects,int type,OBRProjectileType* info);
// An effect riding on something (a projectile's trail, a vehicle's damage smoke): effect index and its offset
// in the carrier's frame (x right, y up, z forward, BF metres).
typedef struct {int32_t effect;float x,y,z;} OBRAttachedEffect;
int openbf42ReplayProjectileTypeEffects(const OBREffects* effects,int type,OBRAttachedEffect* out,int max);
// Its mesh, as the models' (replay_models.h): true scale, origin at the projectile, in the table's handedness
// (BF x, y, -z), one batch per texture and material state; textures shared by every projectile type.
int openbf42ReplayProjectileBatchCount(const OBREffects* effects,int type);
void openbf42ReplayProjectileBatchInfo(const OBREffects* effects,int type,int batch,OBRBatchInfo* info);
const float* openbf42ReplayProjectileBatchPositions(const OBREffects* effects,int type,int batch); // 3 per vertex
const float* openbf42ReplayProjectileBatchNormals(const OBREffects* effects,int type,int batch);   // 3 per vertex
const float* openbf42ReplayProjectileBatchUVs(const OBREffects* effects,int type,int batch);       // 2 per vertex
const uint32_t* openbf42ReplayProjectileBatchIndices(const OBREffects* effects,int type,int batch);
int openbf42ReplayProjectileTextureCount(const OBREffects* effects);
const uint8_t* openbf42ReplayProjectileTexture(const OBREffects* effects,int texture,uint32_t* width,uint32_t* height);     // RGBA
const uint8_t* openbf42ReplayProjectileTextureMask(const OBREffects* effects,int texture,uint32_t* width,uint32_t* height); // NULL: opaque

// ---- Vehicles' own effects on their springs (0.22.8) ----
// What a vehicle's springs carry (wheel dust, a plane's wheels on the runway, its floats on the water:
// ParticleEffects::attached), as the game plays them: while the ground under the spring is one of the materials the
// effect works on (Spring's contact messages, originalSpringEffectMessage) and, through each emitter's
// intensityAtSpeed, as fast as the vehicle moves. model: the marker's model key index; offsets on its root, BF metres.
int openbf42ReplayWheelEffectCount(const OBREffects* effects,int32_t model);
void openbf42ReplayWheelEffect(const OBREffects* effects,int32_t model,int index,OBRAttachedEffect* out);
int openbf42ReplayWheelEffectWorksOn(const OBREffects* effects,int32_t model,int index,int32_t material); // 1: it plays there
// The ground at a BF place: its height and material (1, water, where the water is above it). 0 off the map.
int openbf42ReplayGroundAt(const OBREffects* effects,float x,float z,float* height,int32_t* material);

// ---- Vehicles' damage effects (addArmorEffect) ----
// The effects a vehicle shows with `hp` absolute hit points (OBRMarker.hp): model is the marker's model key
// index. stage: the stage chosen (restart its effects only when it changes; INT32_MIN: none); a vehicle at
// 0.001 hit points or less is destroyed (stage 0). Offsets are on its root (the marker's pose).
int openbf42ReplayArmorEffects(const OBREffects* effects,int32_t model,float hp,int32_t* stage,OBRAttachedEffect* out,int max);
#ifdef __cplusplus
}
#endif
