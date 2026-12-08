// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the followed player's weapon in first person. The game's first-person arms (his nation's
// sleeves and hands, skinned to the soldier's skeleton) and the weapon in his hands, built on the headset from the
// game files imported into Documents/Data (nothing from the game ships with the app), posed each frame from the
// recording as the engine poses its own first-person soldier. vision_replay_viewmodel.swift draws them under the
// first-person window's eye. The parts free of the engine: src/replay_viewmodel.hpp. Design:
// docs/superpowers/specs/2026-12-08-replay-table-0229-design.md, part 4.
#pragma once
#include <stdint.h>
#include "replay_bridge.h"
#include "replay_models.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct OBRViewModels OBRViewModels;
// Builds a rig for each soldier template and each kit item the recording's model keys name ("soldier:<template>:
// <kit>"), from the level's files (its own mount, with the HD archives when hd != 0). NULL with a message in error only
// when the level cannot be mounted; what could not be built is left out and the log says why. Runs on a loading task.
OBRViewModels* openbf42ReplayLoadViewModels(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,int hd,char* error,int errorSize);
void openbf42ReplayFreeViewModels(OBRViewModels* models);

// The rigs. kind 0: a soldier template's first-person arms, skinned to his skeleton's bones (each its own joint, then a
// still joint). kind 1: a weapon (a kit item), each of its parts on a joint of its own (a bolt, a magazine, a trigger
// move with the weapon's own skeleton). Joints have no parent: each transform is the joint's place in the eye's frame
// (RealityKit's camera: x right, y up, -z ahead; metres), as OBRJointPose. Batches as the models' (replay_models.h).
typedef struct {int32_t kind,jointCount,batchCount;} OBRViewRigInfo;
int openbf42ReplayViewRigCount(const OBRViewModels* models);
void openbf42ReplayViewRigInfo(const OBRViewModels* models,int rig,OBRViewRigInfo* info);
const char* openbf42ReplayViewRigName(const OBRViewModels* models,int rig); // the template or item, lower case
const char* openbf42ReplayViewJointName(const OBRViewModels* models,int rig,int joint); // "j<index>"
void openbf42ReplayViewJointInfo(const OBRViewModels* models,int rig,int joint,OBRJointPose* bind,OBRJointPose* rest);
void openbf42ReplayViewBatchInfo(const OBRViewModels* models,int rig,int batch,OBRBatchInfo* info); // texture: index below
void openbf42ReplayViewBatchLight(const OBRViewModels* models,int rig,int batch,OBRBatchLight* light);
const float* openbf42ReplayViewBatchPositions(const OBRViewModels* models,int rig,int batch); // 3 per vertex
const float* openbf42ReplayViewBatchNormals(const OBRViewModels* models,int rig,int batch);   // 3 per vertex
const float* openbf42ReplayViewBatchUVs(const OBRViewModels* models,int rig,int batch);       // 2 per vertex
const uint32_t* openbf42ReplayViewBatchIndices(const OBRViewModels* models,int rig,int batch);
const uint16_t* openbf42ReplayViewBatchJoints(const OBRViewModels* models,int rig,int batch); // 4 per vertex
const float* openbf42ReplayViewBatchWeights(const OBRViewModels* models,int rig,int batch);   // 4 per vertex, summing to 1
int openbf42ReplayViewTextureCount(const OBRViewModels* models);
const uint8_t* openbf42ReplayViewTexture(const OBRViewModels* models,int texture,uint32_t* width,uint32_t* height); // RGBA
const uint8_t* openbf42ReplayViewTextureMask(const OBRViewModels* models,int texture,uint32_t* width,uint32_t* height); // NULL: opaque
// Frees the batches and textures once RealityKit has its own copies; posing needs none of them.
void openbf42ReplayViewReleaseGeometry(OBRViewModels* models);

// One frame for the followed player (pid) at the recording's time t; now: the real clock (seconds), which the hip/zoom
// ease runs on; worldFov: the window's vertical field of view (degrees); visible: the window shows first person on
// foot; nearPlane: the window's near plane (metres). Fills frame and the shown rigs' joints (arms: at most maxArms;
// weapon: at most maxWeapon). Returns 1 when something is to be drawn, 0 when nothing is (frame.hidden says why).
// frame: arms and weapon are the rigs to show (-1 none: a weapon with no first-person rig shows without arms, at Skandia's
// place); scaleAcross and scaleAlong are the scale of the whole rig about the eye (x and y, and z), which makes up for
// the game's first-person lens in the window's and keeps it clear of the near plane; fov1p is the game's first-person
// FOV in use (radians); zoomFov the weapon's zoomed world FOV (degrees, -1 when not zoomed); zoomed the recording's bit.
typedef struct {int32_t shown,hidden,arms,weapon,zoomed;float scaleAcross,scaleAlong,fov1p,zoomFov,nearest;} OBRViewFrame;
int openbf42ReplayViewModelPose(OBRViewModels* models,const OBRReplay* replay,int32_t pid,double t,double now,float worldFov,int visible,
                                float nearPlane,OBRViewFrame* frame,OBRJointPose* arms,int maxArms,OBRJointPose* weapon,int maxWeapon);
// What frame.hidden means, for the log.
const char* openbf42ReplayViewHiddenName(int hidden);
// Forgets the followed soldier's animation (a new recording, a seek far away): the next frame starts afresh.
void openbf42ReplayViewModelForget(OBRViewModels* models);
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
// The third-person soldiers' skinning (replay_models.mm), shared with the first-person arms: C++ only, Swift never sees
// it. Batches and their vertices' joints as replay_models.mm keeps them (by batch key, in the table's handedness).
#include "replay_statics.hpp"
#include "skeletal_animation.hpp"
#include "vehicle_model.hpp"
namespace obr {
using SharedBatches=std::map<bf::replay::BatchKey,bf::replay::StaticBatch>;
using SharedJoints=std::map<bf::replay::BatchKey,std::vector<bf::replay::VertexJoints>>;
// A rigid mesh into the batches, placed by `world` with each axis stretched by `scale` (replay_models.mm addMesh).
void sharedAddMesh(SharedBatches& batches,const bf::Mesh& mesh,const bf::M4& world,bf::V3 scale);
// A skinned mesh at the skeleton's pose `bind` (bones by name, vertices the skin misses on `still`), with its vertices'
// joints (the bones' indices) beside the batches (replay_models.mm skinJoints and addPosedMesh, as a soldier's body).
void sharedAddSkinnedMesh(SharedBatches& batches,SharedJoints& joints,const bf::Mesh& loaded,const bf::TrackSkin& skin,
                          const bf::SkeletalPose& bind,bf::V3 scale,int still);
// The skin's bind frames fitted for the skeleton's bones and one still joint after them (replay_models.mm fitSoldierSkin,
// with no items): every vertex is put where its bones agree and the joints' bind poses (table frame) are returned.
std::vector<OBRJointPose> sharedFitSkin(SharedBatches& batches,SharedJoints& joints,const bf::SkeletalPose& bind,const std::string& key);
}
#endif
