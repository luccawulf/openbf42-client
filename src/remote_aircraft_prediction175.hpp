// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <simd/simd.h>
#include <vector>
namespace bf {
struct AiPlayerInput;
struct ObjectNode;
struct Terrain;
class RemoteActorWorld143;
// A dismount can arrive after the pilot has simulated several further
// inputs. Only the overlapping ticks are available for collision replay.
struct RemoteFlightPose175 {
    ObjectNode* root;
    uint32_t frame;
    simd::float4x4 pose;
    simd::float3 velocity,spin;
};
// One client's controlled aircraft. Only numbered physics states are retained;
// the network registration and world-object owners remain with the level.
class RemoteAircraftPrediction175 {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    RemoteAircraftPrediction175();
    ~RemoteAircraftPrediction175();
    void clear();
    void beforeInput(RemoteActorWorld143&,ObjectNode&,uint32_t sequence);
    bool restore(RemoteActorWorld143&,ObjectNode&,uint32_t confirmed);
    void retainConfirmation(RemoteActorWorld143&,ObjectNode&,uint32_t confirmed);
    bool advance(RemoteActorWorld143&,ObjectNode&,const Terrain&,const AiPlayerInput&,float seconds,uint32_t sequence,bool normalFrame);
    ObjectNode* retainedRoot()const;
    void finishCorrection(uint32_t serverFrame,uint32_t replayTicks,float fps,uint32_t interpolationMs);
    simd::float3 displayOffset()const;
    void resetPresentation();
    std::vector<RemoteFlightPose175> exitPath(const ObjectNode&,uint32_t frame)const;
    ObjectNode* pendingRoot()const;
    bool finishDeferredContacts(RemoteActorWorld143&,const Terrain&,bool replay=false);
};
}
