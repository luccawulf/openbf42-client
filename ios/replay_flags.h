// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the game's own Conquest flags, built on the headset from the level's files with the soldiers'
// and vehicles' models (openbf42ReplayLoadModels); nothing from the game ships with the app. Design:
// docs/superpowers/specs/2026-12-08-replay-table-0229-design.md, section 2.
//
// Each control point template the level declares is a look: its pole (the ControlPoint's own geometry, flagbase_m1 in
// the retail levels, with any other child it carries) and, for each team its setTeamGeometry names, the flag mesh
// that team shows (flagge_m1, flagus_m1...) at the AnimatedFlag's place (0, 8.2, 0), skinned on the GPU to its
// skeleton (animations/flag.ske). A team with no mesh (neutral) shows the pole alone. The parts are in the table's
// frame (BF x, y, -z) at true size; the textures (flags_o) come from the level's files with the Original/HD choice.
// The flag waves by the game's own state (FlagBlow: a random start, 0.8 of a wave a second, an idle every 4 to 7 s),
// laid on its skeleton here (openbf42ReplayFlagPose) in real time, each flag on its own clock.
#pragma once
#include "replay_models.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct OBRFlagModels OBRFlagModels;
// The level's flags, or NULL when it has none that could be built (a [replay] flags: line says why); they belong to
// the models and go with openbf42ReplayFreeModels.
OBRFlagModels* openbf42ReplayModelsFlags(OBRModels* models);

int openbf42ReplayFlagLookCount(const OBRFlagModels* flags);
// The look of a recorded flag (BF metres): the template the level places there, else the level's first; -1 none.
int openbf42ReplayFlagLookAt(const OBRFlagModels* flags,float x,float y,float z);
const char* openbf42ReplayFlagLookName(const OBRFlagModels* flags,int look); // the template, lower case
int openbf42ReplayFlagLookPole(const OBRFlagModels* flags,int look);         // its pole's part, -1 none
// The flag a team shows on the look: its part, and where it hangs on the pole (place: table frame, its rotation, its
// mesh's scale); -1 when the team shows none.
typedef struct {float x,y,z,qx,qy,qz,qw,sx,sy,sz;} OBRFlagPlace;
int openbf42ReplayFlagLookCloth(const OBRFlagModels* flags,int look,int team,OBRFlagPlace* place);

// The parts: a pole (rigid, in the control point's frame) or a flag (skinned, in its own frame). One batch per
// texture and material state, as the models' (OBRBatchInfo: texture is an index into the flags' own textures).
int openbf42ReplayFlagPartCount(const OBRFlagModels* flags);
int openbf42ReplayFlagPartBatchCount(const OBRFlagModels* flags,int part);
void openbf42ReplayFlagPartBatchInfo(const OBRFlagModels* flags,int part,int batch,OBRBatchInfo* info);
void openbf42ReplayFlagPartBatchLight(const OBRFlagModels* flags,int part,int batch,OBRBatchLight* light);
const float* openbf42ReplayFlagPartBatchPositions(const OBRFlagModels* flags,int part,int batch); // 3 per vertex
const float* openbf42ReplayFlagPartBatchNormals(const OBRFlagModels* flags,int part,int batch);   // 3 per vertex
const float* openbf42ReplayFlagPartBatchUVs(const OBRFlagModels* flags,int part,int batch);       // 2 per vertex
const uint32_t* openbf42ReplayFlagPartBatchIndices(const OBRFlagModels* flags,int part,int batch);
// A flag's skin, as a soldier's (replay_models.h): its joints are its skeleton's bones, then a still joint (vertices
// its skin does not reach); none has a parent. 0 joints and NULL for a pole.
int openbf42ReplayFlagPartJointCount(const OBRFlagModels* flags,int part);
const char* openbf42ReplayFlagPartJointName(const OBRFlagModels* flags,int part,int joint); // "j<index>"
void openbf42ReplayFlagPartJointInfo(const OBRFlagModels* flags,int part,int joint,OBRJointPose* bind,OBRJointPose* rest);
const uint16_t* openbf42ReplayFlagPartBatchJoints(const OBRFlagModels* flags,int part,int batch); // 4 per vertex
const float* openbf42ReplayFlagPartBatchWeights(const OBRFlagModels* flags,int part,int batch);   // 4 per vertex

int openbf42ReplayFlagTextureCount(const OBRFlagModels* flags);
const uint8_t* openbf42ReplayFlagTexture(const OBRFlagModels* flags,int texture,uint32_t* width,uint32_t* height); // RGBA
const uint8_t* openbf42ReplayFlagTextureMask(const OBRFlagModels* flags,int texture,uint32_t* width,uint32_t* height); // NULL: opaque
// Frees the parts' geometry and textures once RealityKit has its own (the looks and the waves stay).
void openbf42ReplayFlagsReleaseGeometry(OBRFlagModels* flags);

// The flag `id` (the recording's control point) on `look`: its joints after `seconds` more of its wave, in the joints'
// order above. Call it each frame the flag is shown, with the real time since the last (the wind does not pause with
// the replay); a hidden flag's clock stands still, as the game's. Returns how many joints were written (at most max).
int openbf42ReplayFlagPose(OBRFlagModels* flags,uint32_t id,int look,float seconds,OBRJointPose* out,int max);
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
// For replay_models.mm, while the level's files are mounted.
#include <functional>
#include <string>
namespace bf {class Vfs;struct VehicleModels;struct AnimationStates;}
namespace obr {
// The flags, when the recording has any: the control point templates from the level's vehicle catalogue
// (controlPoints gives it, and the mode folder it was read from), their places in that folder's ControlPoints.con,
// and the flag's states from `states` (the soldiers', when read) or the game's script. NULL, the reason logged,
// when none can be built: the table then keeps 0.22.8's pole and cloth.
OBRFlagModels* buildFlags(bf::Vfs& files,const OBRReplay* replay,const std::function<const bf::VehicleModels*(std::string&)>& controlPoints,
                          const bf::AnimationStates* states);
void freeFlags(OBRFlagModels* flags);
}
#endif
