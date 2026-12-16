// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <memory>
namespace bf {
struct AiPlayerInput;
struct ObjectNode;
struct Terrain;
class RemoteActorWorld143;
class RemoteGroundVehiclePrediction175 {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    RemoteGroundVehiclePrediction175();
    ~RemoteGroundVehiclePrediction175();
    void clear();
    void beforeInput(RemoteActorWorld143&,ObjectNode&,uint32_t sequence);
    ObjectNode* retainedRoot()const;
    bool restore(RemoteActorWorld143&,ObjectNode&,uint32_t confirmed);
    void retainConfirmation(RemoteActorWorld143&,ObjectNode&,uint32_t confirmed);
    bool advance(RemoteActorWorld143&,ObjectNode&,const Terrain&,const AiPlayerInput&,float seconds,uint32_t sequence,bool deferCollision=false);
    ObjectNode* pendingRoot()const;
    bool finish(RemoteActorWorld143&,const Terrain&,bool replay=false);
};
}
